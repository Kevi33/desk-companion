"""Zentraler Zustand der Bridge: Idle-Entscheidung, Frame-Aufbau, Geräte, Befehle.

Ein "Frame" ist genau das JSON, das das Handy unter ``GET /stats`` abholt bzw.
im adb-forward-Modus alle 300 ms per Push bekommt. Die Gerätekonfiguration
(``cfg``) wird nur mitgeschickt, wenn das Handy eine ältere Revision kennt.
"""
from __future__ import annotations

import logging
import threading
import time
from datetime import datetime

from . import PROTOCOL_VERSION, __version__, focus, keys
from .config import night_active
from .device_settings import filter_settable
from .hooks import window_target

log = logging.getLogger("companion.state")

COMMANDS = ("wake", "sleep", "open_settings", "reload", "led_test", "identify")
CMD_TTL_S = 30
CHIME_TTL_S = 20
DEVICE_STALE_S = 15


class IdleDecider:
    """Aktiv/Idle mit Hysterese: Last muss ``active_after_s`` anliegen, Ruhe ``idle_after_s``."""

    IMMEDIATE = ("alert", "task", "claude")

    def __init__(self):
        self.idle = True
        self.reason = ""
        self._busy_since: float | None = None
        self._calm_since: float | None = time.time()
        self.override_until = 0.0
        self.override_idle: bool | None = None

    def set_override(self, idle: bool | None, seconds: float) -> None:
        self.override_idle = idle
        self.override_until = time.time() + max(0.0, seconds) if idle is not None else 0.0

    def update(self, now: float, cfg: dict, m: dict, tasks_running: bool, claude_working: bool,
               alert: bool) -> tuple[bool, str]:
        idle_cfg, met = cfg["idle"], cfg["metrics"]
        if alert:
            self.idle, self.reason = False, "alert"
            self._calm_since = None
            return self.idle, self.reason
        mode = idle_cfg.get("mode", "auto")
        if mode in ("active", "idle"):
            self.idle, self.reason = mode == "idle", "manual"
            return self.idle, self.reason
        if self.override_idle is not None and now < self.override_until:
            self.idle, self.reason = self.override_idle, "manual"
            self._calm_since = now if not self.override_idle else self._calm_since
            return self.idle, self.reason
        reasons = []
        if tasks_running and met.get("tasks", True):
            reasons.append("task")
        if claude_working and met.get("claude", True):
            reasons.append("claude")
        if (m.get("cpu") or 0) >= idle_cfg["cpu_threshold"]:
            reasons.append("cpu")
        if m.get("gpu") is not None and m["gpu"] >= idle_cfg["gpu_threshold"]:
            reasons.append("gpu")
        if (m.get("down") or 0) >= idle_cfg["net_threshold_mbs"] * 1024 * 1024:
            reasons.append("net")
        if reasons:
            self._calm_since = None
            if self._busy_since is None:
                self._busy_since = now
            immediate = reasons[0] in self.IMMEDIATE
            if self.idle and (immediate or now - self._busy_since >= idle_cfg["active_after_s"]):
                self.idle = False
            if not self.idle:
                self.reason = reasons[0]
        else:
            self._busy_since = None
            if self._calm_since is None:
                self._calm_since = now
            if not self.idle and now - self._calm_since >= idle_cfg["idle_after_s"]:
                self.idle = True
                self.reason = ""
        return self.idle, self.reason


class BridgeState:
    def __init__(self, config, metrics, claude, hooks, tasks, apps=None, weather=None):
        self.config = config
        self.metrics = metrics
        self.claude = claude
        self.hooks = hooks
        self.tasks = tasks
        self.apps = apps          # Mitteilungen anderer Apps (notifications.AppAlerts)
        self.weather = weather    # Wetter-Seite (weather.Weather)
        self.approvals = None     # Pop-up-Genehmigungen (approvals.Approvals), von server.py gesetzt
        self.clips = None         # Sound-Clips (clips.ClipManager), von server.py gesetzt
        self.idle = IdleDecider()
        self.started = time.time()
        self._lock = threading.Lock()
        self._seq = 0
        self.cmd = {"seq": 0, "name": None, "at": 0.0}
        self.chime = {"seq": 0, "kind": None, "at": 0.0}
        self.devices: dict[str, dict] = {}
        self.adb = None  # wird von server.py gesetzt
        self._frame_cache: tuple[float, dict] | None = None

    # ------------------------------------------------------------ Ereignisse
    def ring(self, kind: str) -> None:
        with self._lock:
            self.chime = {"seq": self.chime["seq"] + 1, "kind": kind, "at": time.time()}

    def ring_ask(self, session: str) -> None:
        """Ton zum Genehmigungs-Pop-up. Eigener Schalter und eigene Art („ask“), damit er auch bei ausgeschalteter
        Alarmglocke kommt; hat die Glocke zur selben Rückfrage eben schon geläutet, bleibt er weg."""
        if not self.config.section("alerts").get("approve_chime", True):
            return
        if self.config.section("claude").get("alert_chime", True) and self.hooks.just_raised(session):
            return
        self.ring("ask")

    def command(self, name: str) -> dict:
        if name not in COMMANDS:
            raise ValueError(f"unbekannter Befehl {name!r}")
        with self._lock:
            self.cmd = {"seq": self.cmd["seq"] + 1, "name": name, "at": time.time()}
        if name in ("wake", "sleep") and self.adb is not None:
            self.adb.broadcast_all(name)
        log.info("Befehl an das Display: %s", name)
        return dict(self.cmd)

    # ---------------------------------------------------------------- Frame
    def _core(self) -> dict:
        """Der teure Teil eines Frames, max. alle 100 ms neu berechnet."""
        now = time.time()
        cache = self._frame_cache
        if cache and now - cache[0] < 0.1:
            return cache[1]
        cfg = self.config.get()
        met = cfg["metrics"]
        m = self.metrics.snapshot()
        hv = self.hooks.view()
        alert = self._merged_alert(cfg, hv["alert"])
        task_list = self.tasks.view()
        running = any(t["state"] == "running" for t in task_list)
        idle, why = self.idle.update(now, cfg, m, running, hv["working"], alert is not None)
        local = datetime.now()
        utc_off = local.astimezone().utcoffset()
        off_s = utc_off.total_seconds() if utc_off else 0.0
        core = {
            "v": PROTOCOL_VERSION,
            "t": int(now * 1000),
            "lt": int((now + off_s) * 1000),
            "idle": idle,
            "why": why,
            "night": night_active(cfg, local.hour * 60 + local.minute),
            "m": {
                "cpu": m.get("cpu") if met["cpu"] else None,
                "cores": m.get("cores"),
                "ram": m.get("ram") if met["ram"] else None,
                "ram_used": m.get("ram_used_gb"),
                "ram_total": m.get("ram_total_gb"),
                "gpu": m.get("gpu") if met["gpu"] else None,
                "gpu_name": m.get("gpu_name") if met["gpu"] else None,
                "vram": m.get("vram_gb") if met["gpu"] else None,
                "down": m.get("down") if met["net"] else None,
                "up": m.get("up") if met["net"] else None,
                "cpu_temp": m.get("cpu_temp"),
            },
            "tasks": task_list[:3] if met["tasks"] else [],
            "tasks_total": len(task_list) if met["tasks"] else 0,
            "claude": self.claude.view() if met["claude"] else None,
            "act": {k: hv[k] for k in ("a", "n", "working", "e", "es", "project", "hooks")},
            "alert": alert,
        }
        self._frame_cache = (now, core)
        return core

    def _merged_alert(self, cfg: dict, claude_alert: dict | None) -> dict | None:
        """Claude-Alert hat Vorrang, sonst die neueste App-Mitteilung; dazu Hinweistext und Anzahl."""
        av = self.apps.view() if self.apps is not None else {"alert": None, "count": 0}
        alert = claude_alert or av["alert"]
        if not alert:
            return None
        alert = dict(alert)
        alert["more"] = av["count"] - (0 if claude_alert else 1)
        if cfg["alerts"]["tap"] == "dismiss":
            alert["hint"] = "Tippen = erledigt"
        else:
            alert["hint"] = "geöffnet" if alert.get("opened") else "Tippen = öffnen"
        return alert

    def alert_tap(self, seq=None) -> dict:
        """Tippen auf den Alert: Programm nach vorn holen (oder, je nach Einstellung, wegtippen)."""
        if self.config.section("alerts").get("tap", "focus") == "dismiss":
            return {"ok": self.dismiss_alert(seq), "action": "dismiss"}
        target = self.hooks.open(seq)
        if target is None and self.apps is not None:
            target = self.apps.open(seq)
        if target is None:
            return {"ok": False, "error": "kein Alert"}
        ok = focus.focus_target(target)
        self._frame_cache = None
        return {"ok": ok, "action": "focus"}

    def dismiss_alert(self, seq=None) -> bool:
        ok = self.hooks.dismiss(seq)
        if not ok and self.apps is not None:
            ok = self.apps.dismiss(seq)
        self._frame_cache = None
        return ok

    def build_frame(self, known_rev: int | None, known_wx: int | None = None,
                    known_cl: int | None = None, known_sg: int | None = None) -> tuple[dict, int]:
        """Frame fürs Handy. ``cfg`` bzw. ``wx`` (Wetter) nur, wenn das Handy eine ältere Revision kennt;
        die aktuelle Wetter-Revision steht immer in ``wxr``."""
        core = self._core()
        now = time.time()
        with self._lock:
            self._seq += 1
            frame = dict(core)
            frame["seq"] = self._seq
            if self.cmd["name"] and now - self.cmd["at"] < CMD_TTL_S:
                frame["cmd"] = {"seq": self.cmd["seq"], "name": self.cmd["name"]}
            if self.chime["kind"] and now - self.chime["at"] < CHIME_TTL_S:
                frame["chime"] = {"seq": self.chime["seq"], "kind": self.chime["kind"]}
        rev = self.config.rev
        frame["cfg_rev"] = rev
        if known_rev != rev:
            frame["cfg"] = self.config.device_config()
        if self.weather is not None:
            wrev = self.weather.rev
            frame["wxr"] = wrev
            if known_wx != wrev:
                frame["wx"] = self.weather.view()
        if self.clips is not None:
            # Schnitt-Editor: Wellenform nur bei neuer Clip-Revision, Wiedergabe-Position bei jedem Frame
            crev = self.clips.rev
            frame["clr"] = crev
            if known_cl != crev:
                frame["cl"] = self.clips.view()
            live = self.clips.live()
            if live is not None:
                frame["clp"] = live
            # Titel-/Bildauswahl nach dem Speichern (eigene Revision, enthält kleine PNGs)
            srev = self.clips.sg_rev
            frame["sgr"] = srev
            if known_sg != srev:
                frame["sg"] = self.clips.suggest_view()
        return frame, rev

    # --------------------------------------------------------------- Geräte
    def handle_device(self, msg: dict, transport: str, device_id: str) -> dict:
        """Status-/Aktionsnachrichten vom Handy (Query-Parameter oder Push-Zeile)."""
        if not isinstance(msg, dict):
            return {"ok": False}
        typ = msg.get("type", "status")
        now = time.time()
        if typ == "action" and not msg.get("id") and self.devices:
            device_id = None  # Aktion ohne Kennung: keinem Gerät zuordnen
        elif msg.get("id"):
            device_id = "dev:" + str(msg["id"])[:40]   # Poll und Push desselben Handys zusammenführen
        if device_id is None:
            return self._action(str(msg.get("action", "")), msg.get("seq")) if typ == "action" else {"ok": False}
        with self._lock:
            dev = self.devices.setdefault(device_id, {"id": device_id, "first_seen": now})
            dev["last_seen"] = now
            dev["transport"] = transport
            if typ in ("status", "hello"):
                for k, v in list(msg.items())[:40]:
                    if k == "type" or not isinstance(k, str) or len(k) > 24:
                        continue
                    if isinstance(v, str):
                        dev[k] = v[:120]
                    elif v is None or isinstance(v, (int, float, bool)):
                        dev[k] = v
        if typ == "action":
            return self._action(str(msg.get("action", "")), msg.get("seq"))
        if typ == "set":
            return self._device_set(msg.get("cfg"))
        if typ == "ask":
            return self._decide(msg, transport)
        if typ == "clip" and self.clips is not None:
            return self.clips.handle(msg)
        return {"ok": True}

    def _decide(self, msg: dict, transport: str) -> dict:
        """Antwort auf ein Genehmigungs-Pop-up – nur über den adb-Push-Kanal, nie über HTTP (siehe approvals.py)."""
        if transport != "push" or self.approvals is None:
            return {"ok": False, "error": "nur über USB"}
        item = self.approvals.decide(msg.get("ask"), msg.get("do"), msg.get("n"))
        if item and msg.get("do") == "later":
            target = window_target(item.get("win"))
            if target:
                focus.focus_target(target)
        return {"ok": item is not None}

    def _device_set(self, partial) -> dict:
        """Teilupdate vom Handy: nur Pfade aus device_settings.SETTABLE, Prüfung wie beim Web-UI."""
        if not isinstance(partial, dict):
            return {"ok": False, "error": "kein Objekt"}
        clean = filter_settable(partial)
        if not clean:
            return {"ok": False, "error": "nichts Erlaubtes"}
        changed, errors = self.config.update(clean)
        log.info("Einstellung vom Handy: %s%s", clean, f" – Fehler: {errors}" if errors else "")
        return {"ok": not errors, "changed": changed, "errors": errors}

    def _action(self, action: str, seq=None) -> dict:
        try:
            seq = int(seq) if seq is not None else None
        except (TypeError, ValueError):
            seq = None
        if action == "dismiss":
            return {"ok": self.dismiss_alert(seq)}
        if action == "focus":
            return self.alert_tap(seq)
        if action == "long_press":
            what = self.config.section("touch").get("long_press", "none")
            if what == "idle_toggle":
                cur = self.idle.idle
                self.idle.set_override(not cur, 600)
                log.info("Long-Press: Ansicht für 10 min auf %s", "Idle" if not cur else "Aktiv")
                return {"ok": True, "action": what}
            if what != "none":
                return {"ok": keys.press_throttled(what), "action": what}
            return {"ok": False, "action": "none"}
        return {"ok": False, "error": "unbekannte Aktion"}

    def device_list(self) -> list[dict]:
        now = time.time()
        with self._lock:
            out = []
            for dev in self.devices.values():
                d = dict(dev)
                d["age_s"] = round(now - dev.get("last_seen", 0), 1)
                d["online"] = d["age_s"] < DEVICE_STALE_S
                out.append(d)
            return sorted(out, key=lambda d: d["age_s"])

    # ---------------------------------------------------------------- Web-UI
    def api_state(self) -> dict:
        frame, _ = self.build_frame(known_rev=self.config.rev)
        frame.pop("cfg", None)
        frame.pop("sg", None)     # Titel-/Bildvorschläge (Transkript) gehören nicht ins Web-UI
        cfg = self.config.get()
        return {
            "version": __version__,
            "uptime_s": int(time.time() - self.started),
            "frame": frame,
            "metrics_full": self.metrics.snapshot(),
            "history": self.metrics.history_lists(),
            "gpu_source": self.metrics.gpu.kind,
            "devices": self.device_list(),
            "adb": self.adb.status() if self.adb is not None else {"enabled": False},
            "claude_accounts": self.claude.accounts_view(),
            "notifications": self.apps.status_view() if self.apps is not None else {"status": "aus"},
            "weather": self.weather.status() if self.weather is not None else {"enabled": False},
            "clips": self.clips.status() if self.clips is not None else {"available": False},
            "sounds": self.clips.board.list() if self.clips is not None else [],
            "config": cfg,
            "config_rev": self.config.rev,
            "palette": self.config.palette(),
            "override": {
                "idle": self.idle.override_idle,
                "remaining_s": max(0, int(self.idle.override_until - time.time())),
            },
        }
