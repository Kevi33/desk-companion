"""Claude-Code-Hooks: Aktivität ("fast clock") und Attention-Alerts – wie Clawdmeter.

Der Hook ``claude_hook.py`` schickt bei jedem Hook-Ereignis ein kleines JSON an
``POST /hook``: Ereignisname, Sitzungs-ID, Notification-Typ, Toolname und den
Projektordnernamen. Prompt-Texte und Tool-Eingaben werden nie übertragen.

Abgeleitet werden:

* ``a``  Aktivität 0–3 aus PostToolUse der letzten Minute (0 / 1–3 / 4–9 / 10+)
* ``n``  Sitzungen mit Ereignissen in den letzten 5 Minuten
* ``working``  Prompt offen (kein Stop danach, < 10 min) oder Tool < 60 s
* ``e``/``es``  letztes Ereignis (p = Prompt, s = Stop, b = zurück nach Pause) + Zähler
* Alerts: Notification / AskUserQuestion -> Hinweis (mit der Prozesskette des Hooks als
  Fensterziel); Prompt/Tool/Stop derselben Sitzung -> erledigt; Tippen am Display -> das
  wartende Programm kommt nach vorn (der Alert bleibt, bis Claude weitermacht); lange
  drücken -> verworfen; nach ``alerts.max_age_min`` -> verfällt.
"""
from __future__ import annotations

import logging
import threading
import time
from collections import deque

from . import focus

log = logging.getLogger("companion.hooks")

ACTIVITY_WINDOW_S = 60
SESSION_ACTIVE_S = 300
BACK_AFTER_S = 600
ALERT_TTL_S = 120             # Doppelmeldungen derselben Sitzung innerhalb dieser Zeit ignorieren
TEST_ALERT_TTL_S = 30
TEST_SESSION = "desk-companion-test"

ALERT_TEXT = {
    "question": "Frage an dich",
    "permission": "Erlaubnis nötig!",
    "other": "Erlaubnis nötig!",
    "idle": "Wartet auf dich!",
    "elicitation": "MCP-Anfrage!",
    "test": "Test-Alarm",
}


def activity_level(tool_calls_last_minute: int) -> int:
    if tool_calls_last_minute <= 0:
        return 0
    if tool_calls_last_minute <= 3:
        return 1
    if tool_calls_last_minute <= 9:
        return 2
    return 3


def alert_kind(event: str, notification_type: str | None) -> str:
    if event == "PreToolUse":
        return "question"
    if notification_type in (None, "", "permission_prompt"):
        return "permission"
    return {"idle_prompt": "idle", "elicitation_dialog": "elicitation"}.get(notification_type, "other")


def _safe(s, limit: int = 64) -> str:
    """Nur druckbares ASCII/Latin, gekürzt – für Display und Log."""
    if not isinstance(s, str):
        return ""
    s = "".join(ch for ch in s if ch.isprintable())
    return s[:limit]


def window_target(win) -> dict | None:
    """Fensterziel aus dem Hook (Prozesskette + Konsolenfenster), geprüft und gekürzt."""
    if not isinstance(win, dict):
        return None
    chain = []
    for item in (win.get("chain") or [])[:20]:
        if isinstance(item, (list, tuple)) and len(item) >= 2:
            try:
                chain.append([int(item[0]), _safe(item[1], 64)])
            except (TypeError, ValueError):
                continue
    try:
        console = int(win.get("console") or 0)
    except (TypeError, ValueError):
        console = 0
    return {"chain": chain, "console": console} if chain or console else None


class HookTracker:
    def __init__(self, config, on_alert=None, on_event=None):
        self.config = config
        self.on_alert = on_alert      # (alert_dict) -> None, z. B. Glocke
        self.approvals = None         # Pop-up-Genehmigungen (approvals.Approvals), von server.py gesetzt
        self.on_event = on_event      # (event_name) -> None, z. B. Claude-Abfrage planen
        self._lock = threading.Lock()
        self.tool_ts: deque[float] = deque()
        self.sessions: dict[str, float] = {}
        self.last_event_ts: float | None = None
        self.last_prompt_ts: float | None = None
        self.last_stop_ts: float | None = None
        self.last_tool_ts: float | None = None
        self.latest: str | None = None
        self.seq = 0
        self.hooks_seen = False
        self.last_project = ""
        self.alert: dict | None = None
        self.alert_seq = 0
        self.events_total = 0

    # ------------------------------------------------------------ Eingang
    def ingest(self, data: dict) -> None:
        event = _safe(data.get("event"), 40)
        if not event:
            return
        session = _safe(data.get("session"), 80)
        now = time.time()
        with self._lock:
            quiet_before = (now - self.last_event_ts) if self.last_event_ts else None
            self.hooks_seen = True
            self.events_total += 1
            self.last_event_ts = now
            project = _safe(data.get("project"), 40)
            if project:
                self.last_project = project
            if session:
                self.sessions[session] = now
            if event == "PostToolUse":
                self.tool_ts.append(now)
                self.last_tool_ts = now
            elif event == "UserPromptSubmit":
                self.last_prompt_ts = now
                back = quiet_before is not None and quiet_before >= BACK_AFTER_S
                self._bump("b" if back else "p")
            elif event == "Stop":
                self.last_stop_ts = now
                self._bump("s")

            raised = None
            if event == "Notification" or (event == "PreToolUse" and data.get("tool") == "AskUserQuestion"):
                raised = self._raise_alert(event, data.get("ntype"), session, project, now, window_target(data.get("win")))
            elif event in ("UserPromptSubmit", "PostToolUse", "Stop", "SessionEnd") and session:
                self._clear_for(session, now)
        if raised and self.on_alert:
            self.on_alert(raised)
        if self.on_event:
            self.on_event(event)

    def _bump(self, code: str) -> None:
        self.latest = code
        self.seq = max(1, (self.seq + 1) % 1_000_000)

    def _ttl(self) -> int:
        return int(self.config.section("alerts").get("max_age_min", 10)) * 60

    def _raise_alert(self, event: str, ntype, session: str, project: str, now: float,
                     target: dict | None = None) -> dict | None:
        kind = alert_kind(event, ntype if isinstance(ntype, str) else None)
        allowed = self.config.section("claude").get("alert_on", [])
        check = "permission" if kind == "other" else kind
        if check not in allowed:
            return None
        if event == "Notification" and session and self.approvals is not None and self.approvals.pending(session):
            return None  # steht schon als Pop-up am Handy
        cur = self.alert
        if cur and cur["session"] == session and session and now - cur["at"] < ALERT_TTL_S:
            return None  # AskUserQuestion meldet sich doppelt
        self.alert_seq += 1
        self.alert = {
            "seq": self.alert_seq,
            "kind": kind,
            "text": ALERT_TEXT.get(kind, "Claude braucht dich"),
            "project": project,
            "session": session,
            "at": now,
            "ttl": self._ttl(),
            "target": target,
            "opened": False,
        }
        log.info("Alert: %s (%s)", self.alert["text"], project or "-")
        return dict(self.alert)

    def _clear_for(self, session: str, now: float) -> None:
        cur = self.alert
        if cur and cur["session"] == session and now >= cur["at"]:
            log.info("Alert erledigt (Sitzung hat weitergemacht)")
            self.alert = None

    def just_raised(self, session: str, within_s: float = 3.0) -> bool:
        """Hat dieselbe Sitzung eben erst einen Alert ausgelöst? (dann nicht noch einmal läuten)"""
        with self._lock:
            cur = self.alert
            return bool(cur and session and cur["session"] == session and time.time() - cur["at"] < within_s)

    # ---------------------------------------------------------- Aktionen
    def _match(self, seq):
        cur = self.alert
        if not cur or (seq is not None and cur["seq"] != seq):
            return None
        return cur

    def owns(self, seq) -> bool:
        with self._lock:
            return seq is not None and self._match(seq) is not None

    def dismiss(self, seq=None) -> bool:
        with self._lock:
            if self._match(seq) is None:
                return False
            self.alert = None
        log.info("Alert verworfen")
        return True

    def open(self, seq=None) -> dict | None:
        """Für „Tippen = öffnen“: markiert den Alert und liefert sein Fensterziel ({} = keins)."""
        with self._lock:
            cur = self._match(seq)
            if cur is None:
                return None
            cur["opened"] = True
            return dict(cur.get("target") or {})

    def test_alert(self) -> dict:
        # Ziel des Test-Alarms: das Fenster, das gerade vorn ist (meist das Web-UI) –
        # so lässt sich „Tippen = öffnen“ ausprobieren.
        fg = focus.foreground_app()[0] if focus.IS_WIN else 0
        with self._lock:
            self.alert_seq += 1
            self.alert = {
                "seq": self.alert_seq, "kind": "test", "text": ALERT_TEXT["test"],
                "project": "Desk Companion", "session": TEST_SESSION, "at": time.time(), "ttl": TEST_ALERT_TTL_S,
                "target": {"hwnd": fg} if fg else None, "opened": False,
            }
            raised = dict(self.alert)
        if self.on_alert:
            self.on_alert(raised)
        return raised

    # ------------------------------------------------------------ Sichten
    def _prune(self, now: float) -> None:
        while self.tool_ts and now - self.tool_ts[0] >= ACTIVITY_WINDOW_S:
            self.tool_ts.popleft()
        for sid in [s for s, t in self.sessions.items() if now - t >= SESSION_ACTIVE_S]:
            del self.sessions[sid]
        if self.alert and now - self.alert["at"] >= self.alert["ttl"]:
            self.alert = None

    def working(self, now: float | None = None) -> bool:
        now = now or time.time()
        with self._lock:
            return self._working(now)

    def _working(self, now: float) -> bool:
        prompt_open = self.last_prompt_ts is not None and (
            self.last_stop_ts is None or self.last_prompt_ts > self.last_stop_ts)
        recent = self.last_event_ts is not None and now - self.last_event_ts < BACK_AFTER_S
        tool_open = self.last_tool_ts is not None and now - self.last_tool_ts < ACTIVITY_WINDOW_S and (
            self.last_stop_ts is None or self.last_tool_ts > self.last_stop_ts)
        return (prompt_open and recent) or tool_open

    def view(self) -> dict:
        now = time.time()
        with self._lock:
            self._prune(now)
            alert = None
            if self.alert:
                alert = {k: self.alert[k] for k in ("seq", "kind", "text", "project")}
                alert["opened"] = bool(self.alert.get("opened"))
                alert["age_s"] = int(now - self.alert["at"])
            return {
                "a": activity_level(len(self.tool_ts)),
                "n": len(self.sessions),
                "working": self._working(now),
                "e": self.latest,
                "es": self.seq,
                "project": self.last_project,
                "hooks": self.hooks_seen,
                "quiet_s": int(now - self.last_event_ts) if self.last_event_ts else None,
                "alert": alert,
            }
