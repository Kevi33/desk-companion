"""Genehmigungen am Handy: Claude fragt um Erlaubnis, das Handy zeigt ein Pop-up, ein Tipp antwortet.

Ablauf: Claude Code ruft beim Ereignis ``PermissionRequest`` den Hook ``claude_hook.py`` auf. Der schickt die Anfrage
an ``POST /hook/permission`` und wartet auf die Antwort. Der normale Dialog am PC steht gleichzeitig offen – wer
zuerst antwortet, entscheidet. Wird am PC geantwortet, beendet Claude Code den Hook; die Verbindung reißt ab und das
Pop-up verschwindet.

Sicherheit: Die Anfrage (mit dem Befehl) geht nur über den adb-Push-Kanal ans Handy, und nur von dort zählt eine
Antwort. Über HTTP ginge beides nicht: Dort könnte jedes Programm am PC (oder im LAN-Modus jedes Gerät im Netz) sich
selbst etwas genehmigen. Der Inhalt bleibt im Speicher und steht nie im Log.
"""
from __future__ import annotations

import logging
import secrets
import threading
import time
import unicodedata

log = logging.getLogger("companion.approvals")

MAX_PENDING = 8
MAX_DETAIL = 4000
MAX_OPTIONS = 4
KINDS = ("permission", "plan", "choice")


def clean(s, limit: int) -> str:
    """Text fürs Display: Steuer- und unsichtbare Zeichen (auch Richtungswechsel) werden sichtbar ersetzt,
    damit ein Befehl am Handy nicht anders aussieht, als er ist."""
    if not isinstance(s, str):
        return ""
    s = s[:limit].replace("\r\n", "\n").replace("\t", "    ")
    return "".join(ch if ch == "\n" or unicodedata.category(ch) not in ("Cc", "Cf", "Cs", "Co", "Zl", "Zp") else "\ufffd"
                   for ch in s)


class Approvals:
    def __init__(self, config, on_new=None):
        self.config = config
        self.on_new = on_new          # (session) -> None, z. B. Glocke
        self.rev = 1
        self._cond = threading.Condition()
        self._items: list[dict] = []

    def enabled(self) -> bool:
        return bool(self.config.section("alerts").get("approve", True))

    def ask(self, data: dict, gone=lambda: False, poll_s: float = 0.25) -> dict:
        """Anfrage anzeigen und auf die Antwort warten. ``gone()`` = der Hook lebt nicht mehr.
        Rückgabe: {"do": "allow"|"deny"|None, "n": Index der gewählten Option (bei choice)}."""
        none = {"do": None}
        if not self.enabled() or not isinstance(data, dict) or data.get("kind") not in KINDS:
            return none
        detail = data.get("detail") if isinstance(data.get("detail"), str) else ""
        options = [clean(o, 80) for o in (data.get("options") or [])[:MAX_OPTIONS] if isinstance(o, str)]
        if data["kind"] == "choice" and len(options) < 2:
            return none
        item = {
            "id": secrets.token_hex(6),
            "kind": data["kind"],
            "title": clean(data.get("title"), 80).replace("\n", " "),
            "note": clean(data.get("note"), 200).replace("\n", " "),
            "detail": clean(detail, MAX_DETAIL),
            "cut": len(detail) > MAX_DETAIL or bool(data.get("cut")),
            "project": clean(data.get("project"), 40).replace("\n", " "),
            "options": options,
            "session": clean(data.get("session"), 80),
            "win": data.get("win"),
            "answer": None,
        }
        until = time.monotonic() + int(self.config.section("alerts").get("max_age_min", 10)) * 60
        with self._cond:
            if len(self._items) >= MAX_PENDING:
                return none
            self._items.append(item)
            self.rev += 1
        log.info("Genehmigung angefragt: %s (%s)", item["title"], item["project"] or "-")
        why = "abgelaufen"
        try:
            if self.on_new:
                self.on_new(item["session"])
            while time.monotonic() < until:
                with self._cond:
                    if item["answer"] is None:
                        self._cond.wait(poll_s)
                    if item["answer"] is not None:
                        why = "am Handy: " + item["answer"]["do"]
                        break
                if gone():
                    why = "am PC beantwortet"
                    break
        finally:
            with self._cond:
                self._items.remove(item)
                self.rev += 1
        log.info("Genehmigung erledigt, %s (%s)", why, item["title"])
        ans = item["answer"]
        return ans if ans and ans["do"] in ("allow", "deny") else none

    def pending(self, session: str) -> bool:
        with self._cond:
            return any(i["session"] == session and i["answer"] is None for i in self._items)

    def view(self) -> dict | None:
        """Älteste offene Anfrage fürs Handy (None = nichts offen)."""
        with self._cond:
            waiting = [i for i in self._items if i["answer"] is None]
            if not waiting:
                return None
            out = {k: waiting[0][k] for k in ("id", "kind", "title", "note", "detail", "cut", "project", "options")}
            out["more"] = len(waiting) - 1
            return out

    def decide(self, ask_id, do, n=None) -> dict | None:
        """Antwort vom Handy. ``later`` = Pop-up schließen, am PC entscheiden. Rückgabe: die Anfrage oder None."""
        with self._cond:
            item = next((i for i in self._items if i["id"] == ask_id and i["answer"] is None), None)
            if item is None or do not in ("allow", "deny", "later"):
                return None
            answer = {"do": do}
            if item["kind"] == "choice" and do == "allow":
                if isinstance(n, bool) or not isinstance(n, int) or not 0 <= n < len(item["options"]):
                    return None
                answer["n"] = n
            item["answer"] = answer
            self.rev += 1
            self._cond.notify_all()
            return dict(item)
