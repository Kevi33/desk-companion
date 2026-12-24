"""Genehmigungen am Handy: Claude fragt um Erlaubnis, das Handy zeigt ein Pop-up, ein Tipp antwortet.

Ablauf: Claude Code ruft beim Ereignis ``PermissionRequest`` den Hook ``claude_hook.py`` auf. Der schickt die Anfrage
an ``POST /hook/permission`` und wartet auf die Antwort. Der normale Dialog am PC steht gleichzeitig offen – wer
zuerst antwortet, entscheidet.

Antwort am PC erkennen: Claude Code beendet den wartenden Hook dann nicht (geprüft mit 2.1.317). Deshalb

* liest der Hook das Sitzungsprotokoll mit und endet, sobald dort das Ergebnis der Anfrage steht (abgelehnt, fertig
  oder abgebrochen) – die Verbindung reißt ab, ``gone()`` wird wahr;
* schaut die Bridge, ob Claude den angefragten Befehl gerade gestartet hat (erlaubt, läuft noch) oder beendet ist.

Sicherheit: Die Anfrage (mit dem Befehl) geht nur über den adb-Push-Kanal ans Handy, und nur von dort zählt eine
Antwort. Über HTTP ginge beides nicht: Dort könnte jedes Programm am PC (oder im LAN-Modus jedes Gerät im Netz) sich
selbst etwas genehmigen. Der Inhalt bleibt im Speicher und steht nie im Log. Die Antwort an den Hook ist mit
``approval_secret.txt`` signiert, damit sie wirklich von dieser Bridge stammt. Grenze: Programme, die ohnehin mit
vollen Rechten des Nutzers laufen, könnten die Datei lesen oder per adb selbst aufs Handy tippen.
"""
from __future__ import annotations

import hashlib
import hmac
import json
import logging
import os
import secrets
import threading
import time
import unicodedata

import psutil

log = logging.getLogger("companion.approvals")

MAX_PENDING = 8
MAX_WAIT_S = 30 * 60            # danach verschwindet das Pop-up; der Dialog am PC bleibt offen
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


def load_secret(path: str) -> bytes:
    """Gemeinsamer Schlüssel von Bridge und Hook (einmal erzeugt, liegt neben claude_hook.py)."""
    try:
        with open(path, encoding="ascii") as fh:
            key = fh.read().strip()
        if len(key) >= 32:
            return key.encode("ascii")
    except (OSError, UnicodeDecodeError):
        pass
    key = secrets.token_hex(32)
    try:
        with open(path, "w", encoding="ascii") as fh:
            fh.write(key)
        os.chmod(path, 0o600)
    except OSError as exc:
        log.warning("approval_secret.txt nicht schreibbar: %s", exc)
    return key.encode("ascii")


SHOWN = ("kind", "title", "note", "detail", "cut", "project", "options")


def sign(key: bytes, data: dict, do, n) -> str:
    """Signatur über Zufallswert, angezeigten Inhalt und Entscheidung: Eine Genehmigung gilt nur für das, was wirklich
    am Handy stand – ein zwischengeschaltetes Programm kann keinen anderen Text vorzeigen lassen."""
    shown = json.dumps([data.get(k) for k in SHOWN]).encode("utf-8")
    msg = json.dumps([data.get("nonce"), hashlib.sha256(shown).hexdigest(), do, n])   # JSON: Feldgrenzen eindeutig
    return hmac.new(key, msg.encode("utf-8"), hashlib.sha256).hexdigest()


def _squash(s: str) -> str:
    """Nur Buchstaben und Ziffern – so stört die Quotierung der Shell beim Vergleich nicht."""
    return "".join(ch for ch in s if ch.isalnum())


class ClaudeWatch:
    """Beobachtet den Claude-Prozess hinter einer Anfrage: beendet, oder läuft der angefragte Befehl schon?"""

    def __init__(self, win, command: str):
        self.proc, self.since = None, time.time()
        self.command = _squash(command)[:300]
        for entry in (win.get("chain") if isinstance(win, dict) else None) or []:
            try:
                pid, name = int(entry[0]), str(entry[1]).lower()
            except (TypeError, ValueError, IndexError):
                continue
            if name.startswith(("claude", "node")):
                try:
                    self.proc = psutil.Process(pid)
                except psutil.Error:
                    pass
                break

    def done(self) -> bool:
        if self.proc is None:
            return False
        try:
            if not self.proc.is_running():
                return True
            if len(self.command) < 3:
                return False
            for child in self.proc.children():
                try:
                    if child.create_time() >= self.since and self.command in _squash(" ".join(child.cmdline())):
                        return True
                except psutil.Error:
                    continue
        except psutil.Error:
            pass
        return False


class Approvals:
    def __init__(self, config, on_new=None, secret: bytes = b""):
        self.secret = secret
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
        watch = ClaudeWatch(data.get("win"), data["command"] if isinstance(data.get("command"), str) else "")
        until, next_look = time.monotonic() + MAX_WAIT_S, time.monotonic() + 1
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
                look = time.monotonic() >= next_look
                if gone() or (look and watch.done()):
                    why = "am PC beantwortet"
                    break
                if look:
                    next_look = time.monotonic() + 1
        finally:
            with self._cond:
                self._items.remove(item)
                self.rev += 1
        log.info("Genehmigung erledigt, %s (%s)", why, item["title"])
        ans = item["answer"]
        if not ans or ans["do"] not in ("allow", "deny"):
            return none
        return dict(ans, sig=sign(self.secret, data, ans["do"], ans.get("n")))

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
