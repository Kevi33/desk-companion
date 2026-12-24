"""HTTP-Server: ``/stats`` fürs Handy, Web-Konfigurator unter ``/`` und eine kleine REST-API.

Nur Standardbibliothek (``http.server``). Keep-Alive (HTTP/1.1), damit das
Handy bei 300-ms-Polling nicht jedes Mal neu verbinden muss.

Schutz: Der Server lauscht standardmäßig nur auf 127.0.0.1. Schreibende
Anfragen mit fremdem ``Origin`` (z. B. eine bösartige Webseite im Browser)
und unbekannte ``Host``-Header (DNS-Rebinding) werden abgewiesen.
"""
from __future__ import annotations

import json
import logging
import os
import select
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

from . import keys
from .config import PALETTES

log = logging.getLogger("companion.http")

WEB_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "web")
MAX_BODY = 256 * 1024
LOCAL_HOSTS = ("127.0.0.1", "localhost", "[::1]")

FAVICON = (b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><rect width="32" height="32" rx="6" '
           b'fill="#000"/><circle cx="10" cy="11" r="5" fill="#D95B26"/><circle cx="22" cy="11" r="5" '
           b'fill="#A8D5F2"/><circle cx="10" cy="22" r="5" fill="#4A6B82"/><circle cx="22" cy="22" r="5" '
           b'fill="#D95B26"/><rect x="10" y="17" width="12" height="10" fill="#D95B26" opacity="0"/></svg>')


class DemoTask(threading.Thread):
    """Simuliert einen Task mit Fortschritt (Web-UI: "Demo-Task starten")."""

    def __init__(self, tasks, seconds: float = 24.0):
        super().__init__(daemon=True, name="demo-task")
        self.tasks, self.seconds = tasks, seconds

    def run(self) -> None:
        start = time.time()
        while True:
            p = min(100.0, (time.time() - start) / self.seconds * 100.0)
            if p >= 100:
                self.tasks.update({"id": "demo", "label": "Demo-Build", "state": "done"})
                return
            self.tasks.update({"id": "demo", "label": "Demo-Build", "progress": p,
                               "detail": f"Schritt {int(p // 10) + 1}/10"})
            time.sleep(0.4)


LOOPBACK_BIND = ("127.0.0.1", "localhost", "::1")
# Alles rund um Sound-Clips (Wellenform, Abspielposition, Vorschläge) – im LAN-Modus nicht über HTTP
CLIP_FRAME_KEYS = ("sg", "sgr", "cl", "clr", "clp")


def strip_clip_keys(frame: dict) -> dict:
    for k in CLIP_FRAME_KEYS:
        frame.pop(k, None)
    return frame


def make_handler(app):
    """Erzeugt die Handler-Klasse mit Zugriff auf die Bridge-Komponenten (``app``)."""

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        server_version = "DeskCompanionBridge"

        # -------------------------------------------------------- Hilfen
        def log_message(self, fmt, *args):  # Anfragen nicht einzeln loggen (Handy pollt 3x/s)
            pass

        def _send(self, code: int, body: bytes, ctype: str = "application/json; charset=utf-8",
                  extra: dict | None = None) -> None:
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            for k, v in (extra or {}).items():
                self.send_header(k, v)
            self.end_headers()
            if self.command != "HEAD":
                self.wfile.write(body)

        def _json(self, obj, code: int = 200) -> None:
            self._send(code, json.dumps(obj, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))

        def _error(self, code: int, msg: str) -> None:
            self._json({"ok": False, "error": msg}, code)

        def _lan(self) -> bool:
            """LAN-Modus? Maßgeblich ist die Adresse, an die beim Start wirklich gebunden wurde (app.bound_host) –
            nicht die Konfiguration, die sich zur Laufzeit ändern kann."""
            if hasattr(app, "bound_host"):        # vom Server beim Binden gesetzt; leer/unbekannt = LAN (fail-closed)
                return app.bound_host not in LOOPBACK_BIND
            return app.config.section("server").get("host", "127.0.0.1") not in LOOPBACK_BIND   # nur ohne Server (Tests)

        # Sound-Clips im LAN-Modus: Die Einstellungen (Ordner, Geräte, Mikrofon …) sind über offenes HTTP weder
        # lesbar noch änderbar – sonst ließe sich z. B. der Sound-Ordner auf eine fremde Freigabe umbiegen.
        def _cfg_view(self) -> dict:
            cfg = app.config.get()
            if self._lan():      # ohne Clips, Programm-/Ordnerpfade und Server-Einstellungen
                cfg = {k: v for k, v in cfg.items() if k not in ("clips", "adb", "server")}
                if isinstance(cfg.get("claude"), dict):
                    cfg["claude"] = {k: v for k, v in cfg["claude"].items() if k not in ("cli_path", "config_dirs")}
            return cfg

        def _cfg_update_allowed(self, partial):
            """Teilupdate für die Konfiguration. Im LAN-Modus gilt eine Positivliste: nur die harmlosen
            Einstellungen, die auch das Handy ändern darf (device_settings.SETTABLE), ohne „clips“ – also keine
            Programm- oder Ordnerpfade (claude.cli_path, adb.path …), kein Server, keine Clip-Einstellungen."""
            if not self._lan():
                return partial
            from .device_settings import filter_settable
            clean = filter_settable(partial)
            clean.pop("clips", None)
            return clean

        def _host_ok(self) -> bool:
            if self._lan():
                return True  # LAN-Modus bewusst aktiviert
            host = (self.headers.get("Host") or "").strip().lower()
            if not host:
                return True
            name = host.rsplit(":", 1)[0] if not host.endswith("]") else host
            return name in LOCAL_HOSTS

        def _origin_ok(self) -> bool:
            origin = self.headers.get("Origin")
            if not origin:
                return True
            try:
                o = urlparse(origin)
            except ValueError:
                return False
            port = app.config.section("server").get("port", 8080)
            return (o.hostname in ("127.0.0.1", "localhost", "::1")) and (o.port or 80) == port

        def _body(self):
            length = int(self.headers.get("Content-Length") or 0)
            if length > MAX_BODY:
                raise ValueError("Body zu groß")
            raw = self.rfile.read(length) if length else b""
            if not raw:
                return {}
            ctype = (self.headers.get("Content-Type") or "").split(";")[0].strip().lower()
            if ctype not in ("application/json", "text/json"):
                raise PermissionError("Content-Type application/json erforderlich")
            return json.loads(raw.decode("utf-8"))

        # --------------------------------------------------------- GET
        def do_HEAD(self):
            self.do_GET()

        def do_GET(self):
            if not self._host_ok():
                return self._error(403, "Host nicht erlaubt")
            url = urlparse(self.path)
            path = url.path.rstrip("/") or "/"
            if path.startswith("/api/plugin/"):
                return self._plugin_route("GET", path, None)
            try:
                if path == "/stats":
                    return self._stats(parse_qs(url.query))
                if path in ("/", "/index.html"):
                    return self._file("index.html", "text/html; charset=utf-8")
                if path == "/api/state":
                    st = app.state.api_state()
                    if self._lan():      # Clip-Daten und Sound-Liste (Titel = Gesagtes) nicht ins Netz
                        if isinstance(st.get("frame"), dict):
                            strip_clip_keys(st["frame"])
                        st["sounds"] = []
                        st["clips"] = {"available": bool((st.get("clips") or {}).get("available"))}
                        st["config"] = self._cfg_view()
                    return self._json(st)
                if path == "/api/config":
                    return self._json({"config": self._cfg_view(), "rev": app.config.rev,
                                       "palette": app.config.palette()})
                if path == "/api/palettes":
                    return self._json(PALETTES)
                if path == "/progress":
                    return self._json({"tasks": app.tasks.view()})
                if path == "/health":
                    return self._json({"ok": True})
                if path == "/favicon.ico" or path == "/favicon.svg":
                    return self._send(200, FAVICON, "image/svg+xml")
                return self._error(404, "nicht gefunden")
            except (BrokenPipeError, ConnectionResetError):
                return None
            except Exception as exc:  # noqa: BLE001
                log.exception("GET %s fehlgeschlagen", path)
                return self._error(500, str(exc))

        def _stats(self, q: dict) -> None:
            known = None
            if q.get("cfg"):
                try:
                    known = int(q["cfg"][0])
                except ValueError:
                    known = None
            if q.get("dev"):
                try:
                    dev = json.loads(q["dev"][0])
                    # Über GET nur Statusmeldungen: Aktionen, Einstellungen und Clip-Befehle ändern etwas und
                    # kommen nur per POST (Herkunft geprüft) oder über den adb-Push-Kanal – sonst könnte jede
                    # Webseite sie mit einem <img src="http://localhost:8080/stats?dev=…"> auslösen.
                    if isinstance(dev, dict) and dev.get("type", "status") in ("status", "hello"):
                        app.state.handle_device(dev, "poll", "poll:" + str(dev.get("id", "phone"))[:40])
                except ValueError:
                    pass
            known_wx = None
            if q.get("wx"):
                try:
                    known_wx = int(q["wx"][0])
                except ValueError:
                    known_wx = None
            known_cl = None
            if q.get("cl"):
                try:
                    known_cl = int(q["cl"][0])
                except ValueError:
                    known_cl = None
            known_sg = None
            if q.get("sg"):
                try:
                    known_sg = int(q["sg"][0])
                except ValueError:
                    known_sg = None
            frame, _ = app.state.build_frame(known, known_wx, known_cl, known_sg)
            if self._lan():
                # Im LAN-Modus ist /stats für das ganze Netz lesbar: alles zu Sound-Clips (Wellenform,
                # Vorschläge mit dem Gesagten) geht dann nur über den adb-Push-Kanal ans Handy.
                strip_clip_keys(frame)
                ui = (frame.get("cfg") or {}).get("ui")
                if isinstance(ui, dict):     # auch die Clip-Einstellungen (Gerätenamen, Ordner) der Einstellungsseite
                    ui["items"] = [i for i in ui.get("items", [])
                                   if not str(i.get("p", "")).startswith("clips.") and i.get("g") != "Sound-Clips"]
                    ui["v"] = {k: v for k, v in (ui.get("v") or {}).items() if not k.startswith("clips.")}
            self._json(frame)

        def _file(self, name: str, ctype: str) -> None:
            try:
                with open(os.path.join(WEB_DIR, name), "rb") as fh:
                    body = fh.read()
            except OSError:
                return self._error(404, f"{name} fehlt")
            self._send(200, body, ctype)

        # -------------------------------------------------------- POST
        # ------------------------------------------- Stream-Dock-Plugin
        # Das Plugin läuft als lokale Seite in der Stream-Dock-Software (Herkunft „null“/file://). Es darf nur
        # /api/plugin/* und muss den Schlüssel aus plugin_token.txt mitschicken – fremde Webseiten kennen ihn nicht.
        def _plugin_ok(self) -> bool:
            tok = getattr(app, "plugin_token", "")
            return bool(tok) and self.headers.get("X-DC-Token", "") == tok

        def _cors(self) -> dict:
            return {"Access-Control-Allow-Origin": self.headers.get("Origin") or "*",
                    "Access-Control-Allow-Headers": "Content-Type, X-DC-Token",
                    "Access-Control-Allow-Methods": "GET, POST, OPTIONS"}

        def _plugin_json(self, obj, code: int = 200) -> None:
            self._send(code, json.dumps(obj, ensure_ascii=False, separators=(",", ":")).encode("utf-8"),
                       extra=self._cors())

        def do_OPTIONS(self):
            # CORS nur für /api/plugin/* (die Aufrufe dort brauchen zusätzlich den Schlüssel). Alles andere bekommt
            # keine Freigabe: fremde Webseiten dürfen die übrige API nicht nutzen.
            path = urlparse(self.path).path
            if path.startswith("/api/plugin/") and self._host_ok():
                return self._send(204, b"", "text/plain", extra=self._cors())
            return self._send(204, b"", "text/plain")

        def _plugin_route(self, method: str, path: str, body) -> None:
            if not self._plugin_ok():
                return self._plugin_json({"ok": False, "error": "Schlüssel falsch"}, 403)
            if method == "POST" and path == "/api/plugin/text":
                # Taste „Text mit Datum“: tippt ins aktive Fenster – deshalb nur von diesem PC aus, auch im LAN-Modus
                if self.client_address[0] not in ("127.0.0.1", "::1"):
                    return self._plugin_json({"ok": False, "error": "nur von diesem PC"}, 403)
                text = body.get("text") if isinstance(body, dict) else None
                if not isinstance(text, str) or not text or len(text) > 5000:
                    return self._plugin_json({"ok": False, "error": "Text fehlt oder ist zu lang"}, 400)
                return self._plugin_json({"ok": keys.type_text(text)})
            board, clips = getattr(app, "soundboard", None), getattr(app, "clips", None)
            if board is None or clips is None:
                return self._plugin_json({"ok": False, "error": "Clips aus"}, 503)
            if method == "GET" and path == "/api/plugin/sounds":
                st = clips.status()
                music = getattr(app, "music", None)
                return self._plugin_json({"ok": True, "rev": board.rev, "sounds": board.list(),
                                          "recording": bool(st["sources"]), "clip_open": st["clip_open"],
                                          "music": music.status() if music else None})
            body = body if isinstance(body, dict) else {}
            if path == "/api/plugin/capture":
                return self._plugin_json(clips.capture())
            if path == "/api/plugin/claim":
                return self._plugin_json({"ok": True, "sound": board.claim(str(body.get("slot", "")))})
            if path == "/api/plugin/play":
                return self._plugin_json(board.play(str(body.get("id", ""))))
            if path == "/api/plugin/icon":
                # Emoji-Bild eines Sounds als PNG (Base64) – das Plugin lädt es einmal und merkt es sich
                from . import clip_ai
                s = board.get(str(body.get("id", "")))
                icon = (s or {}).get("icon")
                return self._plugin_json({"ok": bool(icon), "icon": icon,
                                          "png": clip_ai.emoji_b64(icon, 144) if icon else ""})
            if path == "/api/plugin/music":
                # „Musik ins Mikro“: toggle | on | off | open (YouTube-Music-Fenster öffnen)
                music = getattr(app, "music", None)
                if music is None:
                    return self._plugin_json({"ok": False, "error": "nicht verfügbar"}, 503)
                act = str(body.get("action", "toggle"))
                if act == "open":
                    return self._plugin_json(music.open_app())
                st = music.set(not music.on if act == "toggle" else act == "on")
                return self._plugin_json({"ok": not st["error"] or st["on"], **st})
            if path == "/api/plugin/remove":
                return self._plugin_json({"ok": board.delete(str(body.get("id", "")))})
            if path == "/api/plugin/release":
                return self._plugin_json({"ok": board.release(str(body.get("id", "")))})
            return self._plugin_json({"ok": False, "error": "unbekannt"}, 404)

        def do_POST(self):
            ppath = urlparse(self.path).path.rstrip("/")
            if ppath.startswith("/api/plugin/") and self._host_ok():
                try:
                    body = self._body()
                except (PermissionError, ValueError, UnicodeDecodeError):
                    body = {}
                return self._plugin_route("POST", ppath, body)
            if not self._host_ok() or not self._origin_ok():
                return self._error(403, "Herkunft nicht erlaubt")
            path = urlparse(self.path).path.rstrip("/")
            try:
                body = self._body()
            except PermissionError as exc:
                return self._error(415, str(exc))
            except (ValueError, UnicodeDecodeError) as exc:
                return self._error(400, f"ungültiges JSON: {exc}")
            try:
                return self._route_post(path, body)
            except ValueError as exc:
                return self._error(400, str(exc))
            except (BrokenPipeError, ConnectionResetError):
                return None
            except Exception as exc:  # noqa: BLE001
                log.exception("POST %s fehlgeschlagen", path)
                return self._error(500, str(exc))

        def _client_gone(self) -> bool:
            """Hat die Gegenstelle die Verbindung geschlossen? (während einer lang laufenden Antwort)"""
            try:
                if not select.select([self.connection], [], [], 0)[0]:
                    return False
                return self.connection.recv(1, socket.MSG_PEEK) == b""
            except (OSError, ValueError):
                return True

        def _route_post(self, path: str, body) -> None:
            if path == "/progress":
                items = body if isinstance(body, list) else [body]
                res = [app.tasks.update(it) for it in items]
                if isinstance(body, dict) and body.get("idle") is False:
                    app.state.idle.set_override(False, float(body.get("idle_seconds", 60)))
                return self._json({"ok": True, "tasks": res})
            if path == "/idle":
                if body.get("mode") in ("auto", "active", "idle"):
                    app.config.update({"idle": {"mode": body["mode"]}})
                    app.state.idle.set_override(None, 0)
                elif "idle" in body:
                    secs = float(body.get("seconds", 300))
                    val = body["idle"]
                    app.state.idle.set_override(None if val is None else bool(val), secs)
                else:
                    raise ValueError('erwartet {"idle": true|false, "seconds": 300} oder {"mode": "auto"}')
                return self._json({"ok": True})
            if path == "/hook/permission":
                # wartet, bis am Handy oder am PC geantwortet wurde (siehe approvals.py)
                if self.client_address[0] not in ("127.0.0.1", "::1"):
                    return self._error(403, "nur von diesem PC")
                approvals = getattr(app, "approvals", None)
                return self._json(approvals.ask(body, self._client_gone) if approvals else {"do": None})
            if path == "/hook":
                app.hooks.ingest(body if isinstance(body, dict) else {})
                return self._json({"ok": True})
            if path == "/api/config":
                changed, errors = app.config.update(self._cfg_update_allowed(body))
                return self._json({"ok": True, "changed": changed, "errors": errors, "rev": app.config.rev,
                                   "config": self._cfg_view(), "palette": app.config.palette()})
            if path == "/api/config/reset":
                keep = dict(app.config.section("clips")) if self._lan() else None
                app.config.reset()
                if keep:                 # im LAN-Modus bleiben die Clip-Einstellungen unangetastet
                    app.config.update({"clips": keep})
                return self._json({"ok": True, "config": self._cfg_view()})
            # Eine Stelle für alle Wege zum Clip-Manager/Soundboard über offenes HTTP: im LAN-Modus gesperrt
            # (/api/plugin/* ist nicht betroffen – das verlangt den Schlüssel aus plugin_token.txt).
            clip_route = path.startswith("/api/clips/") or path.startswith("/api/sounds/") or (
                path == "/api/device" and isinstance(body, dict) and body.get("type") == "clip")
            if clip_route and self._lan():
                return self._error(403, "Sound-Clips im LAN-Modus nur über USB bzw. das Stream-Deck-Plugin")
            if path == "/api/device":
                if isinstance(body, dict) and body.get("type") == "set":
                    body = dict(body, cfg=self._cfg_update_allowed(body.get("cfg")))
                dev_id = "poll:" + str(body.get("id", "phone"))[:40]
                return self._json(app.state.handle_device(body, "poll", dev_id))
            if path == "/api/command":
                return self._json({"ok": True, "cmd": app.state.command(str(body.get("name", "")))})
            if path == "/api/clips/capture" and getattr(app, "clips", None) is not None:
                return self._json(app.clips.capture())
            if path == "/api/clips/discard" and getattr(app, "clips", None) is not None:
                app.clips.discard()
                return self._json({"ok": True})
            if path == "/api/sounds/play" and getattr(app, "soundboard", None) is not None:
                return self._json(app.soundboard.play(str(body.get("id", ""))))
            if path == "/api/sounds/rename" and getattr(app, "soundboard", None) is not None:
                return self._json({"ok": app.soundboard.rename(str(body.get("id", "")), str(body.get("name", "")))})
            if path == "/api/sounds/delete" and getattr(app, "soundboard", None) is not None:
                return self._json({"ok": app.soundboard.delete(str(body.get("id", "")))})
            if path == "/api/weather/refresh":
                if getattr(app, "weather", None) is not None:
                    app.weather.refresh()
                return self._json({"ok": True})
            if path == "/api/test-alert":
                return self._json({"ok": True, "alert": app.hooks.test_alert()})
            if path == "/api/dismiss":
                return self._json({"ok": app.state.dismiss_alert(body.get("seq") if isinstance(body, dict) else None)})
            if path == "/api/focus":
                return self._json(app.state.alert_tap(body.get("seq") if isinstance(body, dict) else None))
            if path == "/api/claude/refresh":
                app.claude.refresh_now()
                return self._json({"ok": True})
            if path == "/api/demo-task":
                DemoTask(app.tasks, float(body.get("seconds", 24))).start()
                return self._json({"ok": True})
            if path == "/api/chime-test":
                app.state.ring(str(body.get("kind", "alert")) if body.get("kind") in ("alert", "reset") else "alert")
                return self._json({"ok": True})
            return self._error(404, "nicht gefunden")

        # ------------------------------------------------------ DELETE
        def do_DELETE(self):
            if not self._host_ok() or not self._origin_ok():
                return self._error(403, "Herkunft nicht erlaubt")
            path = urlparse(self.path).path.rstrip("/")
            if path.startswith("/progress/"):
                return self._json({"ok": app.tasks.remove(path.split("/", 2)[2])})
            return self._error(404, "nicht gefunden")

    return Handler


class BridgeHTTPServer(ThreadingHTTPServer):
    daemon_threads = True
    # Unter Windows würde SO_REUSEADDR einer zweiten Bridge erlauben, denselben Port zu belegen.
    allow_reuse_address = sys.platform != "win32"
    request_queue_size = 32

    def server_bind(self):
        if sys.platform == "win32" and hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
            self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        super().server_bind()
