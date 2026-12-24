#!/usr/bin/env python3
"""Desk Companion Bridge – liefert dem Xperia-U-Display alle Daten über USB.

Start:
    python server.py                 # http://localhost:8080/  (Web-Konfigurator)
    python server.py --port 8081     # anderer Port
    python server.py --no-adb        # ohne adb-Verwaltung (z. B. WLAN-Test)

Endpunkte (Auszug):
    GET  /stats          Frame fürs Handy (JSON)
    GET  /               Web-Dashboard / Konfigurator
    POST /progress       Task-Fortschritt melden, z. B. {"id":"build","progress":42}
    POST /idle           {"idle": false, "seconds": 300} – Display aktiv halten
    POST /hook           Claude-Code-Hook-Ereignisse (claude_hook.py)
"""
from __future__ import annotations

import argparse
import logging
import logging.handlers
import os
import signal
import sys
import threading
import time
from types import SimpleNamespace

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from companion import __version__  # noqa: E402
from companion.approvals import Approvals, load_secret  # noqa: E402
from companion.config import ConfigStore  # noqa: E402

log = logging.getLogger("bridge")


def setup_logging(verbose: bool) -> None:
    fmt = logging.Formatter("%(asctime)s %(levelname)-7s %(name)s: %(message)s", "%H:%M:%S")
    root = logging.getLogger()
    root.setLevel(logging.DEBUG if verbose else logging.INFO)
    if sys.stderr is not None:  # pythonw.exe hat keine Konsole
        console = logging.StreamHandler()
        console.setFormatter(fmt)
        root.addHandler(console)
    try:
        fileh = logging.handlers.RotatingFileHandler(os.path.join(HERE, "bridge.log"), maxBytes=1_000_000,
                                                     backupCount=2, encoding="utf-8")
        fileh.setFormatter(logging.Formatter("%(asctime)s %(levelname)-7s %(name)s: %(message)s"))
        root.addHandler(fileh)
    except OSError:
        pass


def _bind(host: str, port: int, handler, wait_s: float = 90.0):
    """HTTP-Server an host:port binden. Direkt nach der Anmeldung sperrt Windows den Port manchmal noch kurz
    (WinError 10013) bzw. eine alte Instanz gibt ihn gerade frei (10048) – dann eine Weile erneut versuchen,
    statt beim Autostart sofort aufzugeben."""
    from companion.http_api import BridgeHTTPServer

    from companion.portcheck import reserved_port_hint

    deadline = time.monotonic() + wait_s
    warned = False
    while True:
        try:
            return BridgeHTTPServer((host, port), handler)
        except OSError as exc:
            if time.monotonic() >= deadline:
                log.error("Port %s:%d ist belegt oder nicht nutzbar (%s). Läuft die Bridge schon?", host, port, exc)
                if getattr(exc, "winerror", None) == 10013:
                    hint = reserved_port_hint(port)
                    if hint:
                        log.error("%s", hint)
                return None
            if not warned:
                log.warning("Port %s:%d gerade nicht nutzbar (%s) – versuche es bis zu %d s weiter …",
                            host, port, exc, int(wait_s))
                if getattr(exc, "winerror", None) == 10013:
                    hint = reserved_port_hint(port)
                    if hint:
                        log.warning("%s", hint)
                warned = True
            time.sleep(2.0)


def _plugin_token() -> str:
    """Schlüssel für das Stream-Dock-Plugin (einmal erzeugt, liegt neben server.py)."""
    import secrets
    path = os.path.join(HERE, "plugin_token.txt")
    try:
        with open(path, encoding="ascii") as fh:
            tok = fh.read().strip()
        if len(tok) >= 16:
            return tok
    except OSError:
        pass
    tok = secrets.token_hex(16)
    try:
        with open(path, "w", encoding="ascii") as fh:
            fh.write(tok)
    except OSError as exc:
        log.warning("plugin_token.txt nicht schreibbar: %s", exc)
    return tok


def main() -> int:
    ap = argparse.ArgumentParser(description="Desk Companion Bridge")
    ap.add_argument("--config", default=os.path.join(HERE, "config.json"), help="Pfad zur config.json")
    ap.add_argument("--host", help="Bind-Adresse (Standard aus config.json: 127.0.0.1)")
    ap.add_argument("--port", type=int, help="Port (Standard aus config.json: 8080)")
    ap.add_argument("--no-adb", action="store_true", help="adb-Verwaltung abschalten")
    ap.add_argument("-v", "--verbose", action="store_true", help="Debug-Logausgabe")
    args = ap.parse_args()
    setup_logging(args.verbose)

    try:
        from companion.metrics import MetricsSampler
    except ImportError as exc:  # pragma: no cover
        log.error("Import fehlgeschlagen: %s", exc)
        return 2

    config = ConfigStore(args.config)
    overrides = {}
    if args.host:
        overrides["host"] = args.host
    if args.port:
        overrides["port"] = args.port
    if overrides:
        config.update({"server": overrides})
    if args.no_adb:
        config.update({"adb": {"enabled": False}})

    from companion.adb_link import AdbLink
    from companion.claude_usage import ClaudeUsage
    from companion.hooks import HookTracker
    from companion.http_api import BridgeHTTPServer, make_handler
    from companion.notifications import AppAlerts, ToastWatcher
    from companion.watchers import ResolveWatcher
    from companion.weather import Weather
    from companion.clips import ClipManager, Soundboard
    from companion.music_mic import MusicMic
    from companion.state import BridgeState
    from companion.tasks import TaskBoard

    try:
        metrics = MetricsSampler()
    except RuntimeError as exc:
        log.error("%s", exc)
        return 2

    app = SimpleNamespace(config=config, metrics=metrics, tasks=TaskBoard())
    app.hooks = HookTracker(config)
    app.claude = ClaudeUsage(config, app.hooks)
    app.apps = AppAlerts(config, app.hooks)
    app.weather = Weather(config)
    app.state = BridgeState(config, metrics, app.claude, app.hooks, app.tasks, app.apps, app.weather)
    # Querverbindungen: Alerts/Resets läuten am Handy, Hook-Ereignisse planen Claude-Abfragen
    app.hooks.on_alert = lambda alert: app.state.ring("alert")
    app.apps.on_alert = lambda alert: app.state.ring("alert")

    # Genehmigungs-Pop-up am Handy: läutet wie ein Alarm, aber nicht doppelt zur selben Rückfrage
    app.approvals = Approvals(config, lambda session: None if app.hooks.just_raised(session) else app.state.ring("alert"),
                              load_secret(os.path.join(HERE, "approval_secret.txt")))
    app.hooks.approvals = app.approvals
    app.state.approvals = app.approvals

    def task_finished(task: dict) -> None:   # Build/Render fertig -> Glocke am Handy
        if config.section("alerts").get("task_chime", True):
            app.state.ring("reset" if task.get("state") == "done" else "alert")
    app.tasks.on_finish = task_finished
    app.hooks.on_event = app.claude.on_hook_event
    app.claude.on_reset = lambda: app.state.ring("reset")
    app.adb = AdbLink(config, app.state)
    app.state.adb = app.adb
    # Sound-Clips fürs Stream-Deck-Soundboard (Plugin authentifiziert sich mit plugin_token.txt)
    app.soundboard = Soundboard(config)
    app.clips = ClipManager(config, app.soundboard)
    app.music = MusicMic(config, app.soundboard)
    app.state.clips = app.clips
    app.plugin_token = _plugin_token()

    host = config.section("server").get("host", "127.0.0.1")
    port = int(config.section("server").get("port", 8080))
    app.bound_host = host     # unveränderlich: Grundlage für LAN-Modus-Entscheidungen in http_api
    httpd = _bind(host, port, make_handler(app))
    if httpd is None:
        return 3

    pid_file = os.path.join(HERE, "bridge.pid")
    try:
        with open(pid_file, "w", encoding="ascii") as fh:
            fh.write(str(os.getpid()))
    except OSError:
        pid_file = ""

    metrics.start()
    app.claude.start()
    app.weather.start()
    app.clips.start()
    app.adb.start()
    toasts = ToastWatcher(config, app.apps)
    toasts.start()
    resolve_watch = ResolveWatcher(app.tasks)
    resolve_watch.start()

    stop = threading.Event()

    def housekeeping() -> None:
        while not stop.wait(2.0):
            config.reload_if_changed()

    threading.Thread(target=housekeeping, name="housekeeping", daemon=True).start()

    def shutdown(*_a) -> None:
        if not stop.is_set():
            stop.set()
            threading.Thread(target=httpd.shutdown, daemon=True).start()

    signal.signal(signal.SIGINT, shutdown)
    if hasattr(signal, "SIGTERM"):
        signal.signal(signal.SIGTERM, shutdown)
    if hasattr(signal, "SIGBREAK"):
        signal.signal(signal.SIGBREAK, shutdown)

    log.info("Desk Companion Bridge %s läuft: http://%s:%d/  (Strg+C beendet)",
             __version__, "localhost" if host in ("127.0.0.1", "0.0.0.0") else host, port)
    log.info("GPU-Quelle: %s · Konfiguration: %s", metrics.gpu.kind, config.path)
    try:
        httpd.serve_forever(poll_interval=0.5)
    finally:
        stop.set()
        toasts.stop()
        resolve_watch.stop()
        app.adb.stop()
        app.claude.stop()
        app.weather.stop()
        app.clips.stop()
        app.music.stop()
        metrics.stop()
        httpd.server_close()
        if pid_file:
            try:
                os.remove(pid_file)
            except OSError:
                pass
        time.sleep(0.2)
        log.info("Bridge beendet")
    return 0


if __name__ == "__main__":
    sys.exit(main())
