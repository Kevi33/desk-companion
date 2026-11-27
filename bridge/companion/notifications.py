"""Mitteilungen anderer Apps (Windows-Benachrichtigungen) als Alert am Display.

Windows legt alle Benachrichtigungen des Info-Centers in einer SQLite-Datenbank ab
(``%LOCALAPPDATA%\\Microsoft\\Windows\\Notifications\\wpndatabase.db``). Die Bridge liest
sie nur – schreibgeschützt, einmal pro Sekunde – und reagiert auf **neue** Toasts:

* neue Mitteilung → Alert „App · Titel“ (z. B. „Teams · Max“); der eigentliche Nachrichtentext
  wird nie übertragen, der Titel lässt sich abschalten
* Tippen am Display → die App kommt nach vorn (:mod:`companion.focus`)
* erledigt, sobald die App im Vordergrund ist, die Mitteilung aus dem Info-Center
  verschwindet oder ``alerts.max_age_min`` abgelaufen ist

Mitteilungen der Claude-App werden übersprungen, wenn die Claude-Code-Hooks laufen –
die liefern denselben Hinweis genauer (mit Sprung ins richtige Fenster).
"""
from __future__ import annotations

import logging
import os
import re
import sqlite3
import threading
import time
import xml.etree.ElementTree as ET
from pathlib import Path

from . import focus

log = logging.getLogger("companion.notifications")

SEQ_BASE = 1_000_000          # eigener Nummernkreis neben den Claude-Alerts
FOREGROUND_HITS = 2           # so viele Prüfungen in Folge im Vordergrund = erledigt

KNOWN_NAMES = {
    "yourphone": "Smartphone-Link", "yourphonemessages": "Smartphone-Link", "gamingapp": "Xbox",
    "msteams": "Teams", "teams": "Teams", "outlook": "Outlook", "olk": "Outlook", "whatsapp": "WhatsApp",
    "whatsappdesktop": "WhatsApp", "telegramdesktop": "Telegram", "telegram": "Telegram", "discord": "Discord",
    "slack": "Slack", "signal": "Signal", "spotify": "Spotify", "spotifymusic": "Spotify", "chrome": "Chrome",
    "msedge": "Edge", "308046b0af4a39cb": "Firefox", "thunderbird": "Thunderbird", "mattermost": "Mattermost",
    "claude": "Claude", "immersivecontrolpanel": "Einstellungen", "windowsterminal": "Terminal",
    "code": "VS Code", "zoom": "Zoom", "skype": "Skype", "steam": "Steam", "windowsstore": "Microsoft Store",
    "powershell": "PowerShell", "pwsh": "PowerShell",
}
_GENERIC = {"desktop", "exe", "app", "apps", "client", "microsoft", "windows", "com", "squirrel", "systemtoast"}


def default_db_path() -> str:
    base = os.environ.get("LOCALAPPDATA") or str(Path.home() / "AppData" / "Local")
    return os.path.join(base, "Microsoft", "Windows", "Notifications", "wpndatabase.db")


def app_name(aumid: str) -> str:
    """Lesbarer App-Name aus einer AppUserModelID."""
    aumid = (aumid or "").strip()
    if not aumid:
        return "App"
    low = aumid.lower()
    if low in KNOWN_NAMES:
        return KNOWN_NAMES[low]
    if "\\" in aumid or "/" in aumid:                       # Pfad-Kennung: …\Programm.exe
        stem = re.split(r"[\\/]", aumid)[-1]
        stem = stem[:-4] if stem.lower().endswith(".exe") else stem
        return KNOWN_NAMES.get(stem.lower()) or (stem[:1].upper() + stem[1:]) or "App"
    base = re.sub(r"_[a-z0-9]{13}$", "", aumid.split("!")[0], flags=re.I)
    segs = [s for s in base.split(".") if s]
    for seg in reversed(segs):
        key = seg.lower()
        if key in KNOWN_NAMES:
            return KNOWN_NAMES[key]
        if len(seg) >= 3 and key not in _GENERIC and not re.fullmatch(r"[0-9]+|[0-9a-f]{8,}", key):
            return seg.capitalize() if seg.isupper() else seg
    return segs[-1] if segs else "App"


def is_claude(aumid: str) -> bool:
    low = (aumid or "").lower()
    return low.startswith("claude_") or "anthropic" in low


def ignored(aumid: str, name: str, patterns) -> bool:
    low, nlow = (aumid or "").lower(), (name or "").lower()
    for p in patterns or []:
        p = str(p).strip().lower()
        if p and (p in low or p == nlow or p in nlow):
            return True
    return False


def _clean(s: str, limit: int) -> str:
    s = "".join(ch for ch in s if ch.isprintable()).strip()
    return s[:limit]


def toast_title(payload) -> str:
    """Erste Textzeile eines Toasts (meist Absender bzw. Überschrift)."""
    if isinstance(payload, (bytes, bytearray)):
        payload = bytes(payload).decode("utf-8", "replace")
    if not isinstance(payload, str) or not payload.strip():
        return ""
    try:
        root = ET.fromstring(payload)
    except ET.ParseError:
        return ""
    for el in root.iter():
        if el.tag.split("}")[-1] == "text" and (el.text or "").strip():
            return _clean(el.text, 60)
    return ""


# ====================================================================== Alerts
class AppAlerts:
    """Offene App-Mitteilungen (neueste zuletzt), höchstens eine pro App mit Zähler."""

    def __init__(self, config, hooks=None, on_alert=None):
        self.config = config
        self.hooks = hooks
        self.on_alert = on_alert
        self._lock = threading.Lock()
        self.items: list[dict] = []
        self._seq = SEQ_BASE
        self.seen: dict[str, float] = {}     # App-Name -> zuletzt gesehen (fürs Web-UI)
        self.status = "aus"

    def _cfg(self) -> dict:
        return self.config.section("alerts")

    def add(self, toast_id: int, aumid: str, title: str, now: float | None = None) -> dict | None:
        now = now or time.time()
        cfg = self._cfg()
        name = app_name(aumid)
        self.seen[name] = now
        if ignored(aumid, name, cfg.get("apps_ignore", [])):
            return None
        if self.hooks is not None and getattr(self.hooks, "hooks_seen", False) and is_claude(aumid):
            return None
        with self._lock:
            prev = next((it for it in self.items if it["aumid"].lower() == aumid.lower()), None)
            if prev:
                self.items.remove(prev)
            self._seq += 1
            item = {
                "seq": self._seq, "aumid": aumid, "name": name,
                "title": title if cfg.get("apps_title", True) else "",
                "toasts": ({toast_id} | (prev["toasts"] if prev else set())),
                "n": 1 + (prev["n"] if prev else 0), "at": now, "opened": False, "fg": 0,
            }
            self.items.append(item)
        log.info("Mitteilung: %s", name)
        if self.on_alert and cfg.get("apps_chime", False):
            self.on_alert(self._public(item, now))
        return self._public(item, now)

    def toast_gone(self, toast_id: int) -> None:
        with self._lock:
            for it in list(self.items):
                it["toasts"].discard(toast_id)
                if not it["toasts"]:
                    self.items.remove(it)
                    log.info("Mitteilung erledigt (aus dem Info-Center entfernt): %s", it["name"])

    def check_foreground(self, exe: str, win_aumid: str) -> None:
        """App im Vordergrund = Mitteilung gesehen/erledigt."""
        if not exe and not win_aumid:
            return
        with self._lock:
            for it in list(self.items):
                if focus.window_matches(exe, win_aumid, it["aumid"]):
                    it["fg"] += 1
                    if it["fg"] >= FOREGROUND_HITS:
                        self.items.remove(it)
                        log.info("Mitteilung erledigt (%s ist im Vordergrund)", it["name"])
                else:
                    it["fg"] = 0

    def _find(self, seq) -> dict | None:
        if seq is None:
            return self.items[-1] if self.items else None
        return next((it for it in self.items if it["seq"] == seq), None)

    def owns(self, seq) -> bool:
        with self._lock:
            return seq is not None and self._find(seq) is not None

    def open(self, seq=None) -> dict | None:
        """Für „Tippen = öffnen“: markiert die Mitteilung und liefert das Ziel."""
        with self._lock:
            it = self._find(seq)
            if not it:
                return None
            it["opened"] = True
            return {"aumid": it["aumid"]}

    def dismiss(self, seq=None) -> bool:
        with self._lock:
            it = self._find(seq)
            if not it:
                return False
            self.items.remove(it)
        log.info("Mitteilung verworfen: %s", it["name"])
        return True

    def clear(self) -> None:
        with self._lock:
            self.items.clear()

    def prune(self, now: float | None = None) -> None:
        now = now or time.time()
        ttl = int(self._cfg().get("max_age_min", 10)) * 60
        with self._lock:
            self.items = [it for it in self.items if now - it["at"] < ttl]

    @staticmethod
    def _public(it: dict, now: float) -> dict:
        text = it["name"] + (f" ({it['n']})" if it["n"] > 1 else "")
        return {"seq": it["seq"], "kind": "app", "text": text, "project": it["title"],
                "opened": it["opened"], "age_s": int(now - it["at"])}

    def view(self) -> dict:
        now = time.time()
        self.prune(now)
        with self._lock:
            if not self.items:
                return {"alert": None, "count": 0}
            return {"alert": self._public(self.items[-1], now), "count": len(self.items)}

    def status_view(self) -> dict:
        now = time.time()
        recent = sorted(self.seen.items(), key=lambda kv: -kv[1])[:8]
        return {"status": self.status, "open": len(self.items),
                "seen": [{"name": n, "ago_s": int(now - t)} for n, t in recent]}


# ====================================================================== Watcher
class ToastWatcher(threading.Thread):
    """Liest die Benachrichtigungs-Datenbank und prüft das Vordergrundfenster (1×/s)."""

    def __init__(self, config, alerts: AppAlerts, db_path: str | None = None, interval: float = 1.0):
        super().__init__(name="toasts", daemon=True)
        self.config = config
        self.alerts = alerts
        self.db_path = db_path or default_db_path()
        self.interval = interval
        self.known: set[int] | None = None
        self._stop = threading.Event()
        self._last_err = 0.0

    def stop(self) -> None:
        self._stop.set()

    def run(self) -> None:
        while not self._stop.wait(self.interval):
            try:
                self.step()
            except Exception as exc:  # noqa: BLE001
                now = time.time()
                if now - self._last_err > 300:
                    self._last_err = now
                    log.warning("Benachrichtigungen lesen fehlgeschlagen: %s", exc)
                self.alerts.status = "Fehler beim Lesen"

    def _connect(self) -> sqlite3.Connection:
        uri = Path(self.db_path).resolve().as_uri() + "?mode=ro"
        return sqlite3.connect(uri, uri=True, timeout=1.0)

    def step(self) -> None:
        cfg = self.config.section("alerts")
        if not cfg.get("apps", True):
            self.known = None
            self.alerts.clear()
            self.alerts.status = "aus"
            return
        if not os.path.exists(self.db_path):
            self.alerts.status = "nicht verfügbar (nur Windows 10/11)"
            return
        con = self._connect()
        try:
            rows = dict(con.execute(
                "SELECT n.Id, h.PrimaryId FROM Notification n JOIN NotificationHandler h "
                "ON h.RecordId = n.HandlerId WHERE n.Type = 'toast'").fetchall())
            if self.known is None:                      # Start: vorhandene Mitteilungen sind alt
                self.known = set(rows)
                self.alerts.status = "aktiv"
                return
            for tid in sorted(set(rows) - self.known):
                row = con.execute("SELECT Payload FROM Notification WHERE Id = ?", (tid,)).fetchone()
                self.alerts.add(tid, str(rows[tid] or ""), toast_title(row[0] if row else None))
        finally:
            con.close()
        for tid in self.known - set(rows):
            self.alerts.toast_gone(tid)
        self.known = set(rows)
        self.alerts.status = "aktiv"
        if focus.IS_WIN:
            _, exe, aumid = focus.foreground_app()
            self.alerts.check_foreground(exe, aumid)
        self.alerts.prune()
