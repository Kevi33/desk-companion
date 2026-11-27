"""Claude-Nutzungslimits (5-Stunden-Sitzung, Woche, Fable, Spend) wie bei Clawdmeter.

Quelle ist derselbe Endpunkt, den Claude Codes ``/usage`` nutzt::

    GET https://api.anthropic.com/api/oauth/usage
    Authorization: Bearer <accessToken>        (aus Claude Codes Anmeldung)
    anthropic-beta: oauth-2025-04-20

Das Token wird nur **gelesen** und nie erneuert (das macht Claude Code
selbst). Es liegt in ``<config dir>/.credentials.json`` bzw. auf macOS im
Schlüsselbund. Es wird nie geloggt. Ein 429 pausiert genau so lange, wie der
Server per ``retry-after`` verlangt; zwischen zwei Abfragen liegen immer
mindestens 120 s.
"""
from __future__ import annotations

import getpass
import hashlib
import json
import logging
import os
import re
import shutil
import subprocess
import sys
import threading
import time
import unicodedata
import urllib.error
import urllib.request
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone
from pathlib import Path

from . import __version__

log = logging.getLogger("companion.claude")

USAGE_URL = "https://api.anthropic.com/api/oauth/usage"
OAUTH_BETA = "oauth-2025-04-20"
SESSION_WINDOW_MIN = 5 * 60
WEEK_WINDOW_MIN = 7 * 24 * 60
MIN_GAP_S = 120          # nie öfter als alle 2 min pro Konto
STALE_AFTER_S = 20 * 60  # ältere Werte gelten als veraltet
HTTP_TIMEOUT_S = 20
MONTHS_DE = ("Jan", "Feb", "Mär", "Apr", "Mai", "Jun", "Jul", "Aug", "Sep", "Okt", "Nov", "Dez")


class UsageError(Exception):
    def __init__(self, state: str, msg: str, retry_after: float | None = None):
        super().__init__(msg)
        self.state = state
        self.msg = msg
        self.retry_after = retry_after


@dataclass
class Window:
    pct: int
    resets_at: datetime | None


@dataclass
class Reading:
    session: Window | None = None
    week: Window | None = None
    fable: Window | None = None
    spend_pct: int | None = None
    spend_resets_at: datetime | None = None
    overage: bool = False
    session_limit: str = "unknown"   # applies | absent | unknown
    at: float = field(default_factory=time.time)

    @property
    def kind(self) -> str:
        if self.spend_pct is not None and self.session is None and self.week is None:
            return "ent"
        if self.session_limit == "absent":
            return "week"
        return "pro"

    def main_window(self) -> Window | None:
        return self.week if self.kind == "week" else self.session


# --------------------------------------------------------------------------
# Token lesen
# --------------------------------------------------------------------------
@dataclass
class Token:
    access: str
    expires_at_ms: int | None

    def expired(self, now: float) -> bool:
        return self.expires_at_ms is not None and self.expires_at_ms / 1000.0 <= now + 60

    def __repr__(self) -> str:  # niemals das Token ausgeben
        return f"Token(<redacted>, expires_at_ms={self.expires_at_ms})"


def parse_credentials(text: str) -> Token | None:
    try:
        data = json.loads(text.strip())
    except ValueError:
        return None
    obj = data.get("claudeAiOauth", data) if isinstance(data, dict) else None
    if not isinstance(obj, dict):
        return None
    access = obj.get("accessToken")
    if not isinstance(access, str) or not access:
        return None
    exp = obj.get("expiresAt")
    return Token(access, int(exp) if isinstance(exp, (int, float)) else None)


def keychain_service(config_dir: Path, home: Path) -> str:
    """Claude Codes Schlüsselbund-Dienstname für ein Konfig-Verzeichnis (macOS)."""
    if config_dir == home / ".claude":
        return "Claude Code-credentials"
    norm = unicodedata.normalize("NFC", str(config_dir))
    return "Claude Code-credentials-" + hashlib.sha256(norm.encode()).hexdigest()[:8]


def _keychain_token(config_dir: Path, home: Path) -> Token | None:
    if sys.platform != "darwin":
        return None
    user = os.environ.get("USER") or getpass.getuser() or "claude-code-user"
    try:
        out = subprocess.run(
            ["security", "find-generic-password", "-a", user, "-w", "-s", keychain_service(config_dir, home)],
            capture_output=True, text=True, timeout=10, stdin=subprocess.DEVNULL,
        )
    except (OSError, subprocess.SubprocessError):
        return None
    if out.returncode != 0:
        return None
    raw = out.stdout.strip()
    # 'security -w' gibt Geheimnisse mit Sonderzeichen als Hex aus
    if raw and len(raw) % 2 == 0 and all(c in "0123456789abcdefABCDEF" for c in raw):
        try:
            raw = bytes.fromhex(raw).decode("utf-8")
        except (ValueError, UnicodeDecodeError):
            pass
    return parse_credentials(raw)


def read_token(config_dir: Path, now: float, use_env: bool = False) -> Token | None:
    """Token des Kontos: ``CLAUDE_CODE_OAUTH_TOKEN`` (nur Standardkonto, z. B. aus
    ``claude setup-token``), macOS-Schlüsselbund, ``.credentials.json``."""
    home = Path.home()
    found: list[Token] = []
    env_tok = os.environ.get("CLAUDE_CODE_OAUTH_TOKEN", "").strip() if use_env else ""
    if env_tok:
        found.append(Token(env_tok, None))
    kc = _keychain_token(config_dir, home)
    if kc:
        found.append(kc)
    try:
        ft = parse_credentials((config_dir / ".credentials.json").read_text(encoding="utf-8"))
        if ft:
            found.append(ft)
    except OSError:
        pass
    for tok in found:
        if not tok.expired(now):
            return tok
    return found[0] if found else None


# --------------------------------------------------------------------------
# Antwort auswerten (Port von Clawdmeters oauth.rs)
# --------------------------------------------------------------------------
def _parse_time(value) -> datetime | None:
    if not isinstance(value, str) or not value:
        return None
    try:
        return datetime.fromisoformat(value.replace("Z", "+00:00")).astimezone(timezone.utc)
    except ValueError:
        return None


def _window(obj, key: str) -> Window | None:
    if not isinstance(obj, dict):
        return None
    val = obj.get(key)
    if not isinstance(val, (int, float)):
        return None
    return Window(max(0, int(round(val))), _parse_time(obj.get("resets_at")))


def parse_usage_json(body: str, now: datetime) -> Reading:
    try:
        v = json.loads(body)
    except ValueError as exc:
        raise UsageError("error", f"Antwort nicht lesbar: {exc}") from exc
    if not isinstance(v, dict):
        raise UsageError("error", "Antwort ist kein Objekt")
    session = _window(v.get("five_hour"), "utilization")
    if session and not (session.resets_at and session.resets_at > now):
        session = None  # kein laufendes 5-h-Fenster
    week = _window(v.get("seven_day"), "utilization")
    limits = v.get("limits") if isinstance(v.get("limits"), list) else []
    fable = None
    spend_pct, spend_reset = None, None
    for lim in limits:
        if not isinstance(lim, dict):
            continue
        if lim.get("kind") == "weekly_scoped":
            try:
                name = lim["scope"]["model"]["display_name"]
            except (KeyError, TypeError):
                continue
            if isinstance(name, str) and name.lower() == "fable":
                fable = _window(lim, "percent")
        elif lim.get("kind") == "spend" and spend_pct is None:
            w = _window(lim, "percent")
            if w:
                spend_pct, spend_reset = w.pct, w.resets_at
    if spend_pct is None and v.get("five_hour") in (None, {}) and v.get("seven_day") in (None, {}):
        # Spend-Konto: Werte nur in "spend" / "extra_usage"
        extra = v.get("extra_usage") if isinstance(v.get("extra_usage"), dict) else {}
        spend = v.get("spend") if isinstance(v.get("spend"), dict) else {}
        capped = (extra.get("is_enabled") and extra.get("monthly_limit") is not None) or (
            spend.get("enabled") is not False and spend.get("limit") is not None)
        if capped:
            w = _window(spend, "percent") or _window(extra, "utilization")
            if w:
                spend_pct = w.pct if not extra.get("spend_limit_reached") else max(100, w.pct)
                first = now.replace(day=1, hour=0, minute=0, second=0, microsecond=0)
                spend_reset = first.replace(year=first.year + 1, month=1) if first.month == 12 else first.replace(
                    month=first.month + 1)
    extra = v.get("extra_usage") if isinstance(v.get("extra_usage"), dict) else {}
    overage = bool(extra.get("is_enabled")) and isinstance(extra.get("used_credits"), (int, float)) \
        and extra.get("used_credits") > 0 and session is not None
    five = v.get("five_hour")
    if isinstance(five, dict):
        limit = "applies"
    elif "five_hour" in v and five is None and week is not None:
        limit = "absent"
    else:
        limit = "unknown"
    if session is None and week is None and spend_pct is None and not isinstance(five, dict):
        raise UsageError("error", "Antwort enthält keine Limits")
    return Reading(session=session, week=week, fable=fable, spend_pct=spend_pct, spend_resets_at=spend_reset,
                   overage=overage, session_limit=limit)


def fetch_usage(token: Token) -> Reading:
    req = urllib.request.Request(USAGE_URL, method="GET", headers={
        "Authorization": f"Bearer {token.access}",
        "anthropic-beta": OAUTH_BETA,
        "User-Agent": f"desk-companion/{__version__}",
        "Accept": "application/json",
    })
    try:
        with urllib.request.urlopen(req, timeout=HTTP_TIMEOUT_S) as resp:
            body = resp.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as exc:
        if exc.code in (401, 403):
            raise UsageError("rejected", "Token abgelehnt – Claude Code einmal starten") from None
        if exc.code == 429:
            ra = exc.headers.get("retry-after") if exc.headers else None
            try:
                secs = float(ra) if ra else None
            except ValueError:
                secs = None
            raise UsageError("throttled", "Von Anthropic pausiert (429)", secs or 600) from None
        raise UsageError("error", f"HTTP {exc.code}") from None
    except (urllib.error.URLError, OSError, TimeoutError) as exc:
        raise UsageError("offline", f"Keine Verbindung ({getattr(exc, 'reason', exc)})") from None
    return parse_usage_json(body, datetime.now(timezone.utc))


# --------------------------------------------------------------------------
# Fallback: `claude --output-format json -p /usage` (sendet keine Nachricht)
# --------------------------------------------------------------------------
_MONTHS_EN = ("jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec")
_PCT = re.compile(r"(\d+(?:\.\d+)?)\s*%")


def find_claude_cli(configured: str = "") -> str | None:
    cands = []
    if configured:
        cands.append(os.path.expandvars(os.path.expanduser(configured)))
    for name in ("claude", "claude.exe", "claude.cmd"):
        w = shutil.which(name)
        if w:
            cands.append(w)
    home = Path.home()
    exe = "claude.exe" if sys.platform == "win32" else "claude"
    cands += [str(home / ".local" / "bin" / exe), str(home / ".claude" / "local" / exe)]
    if sys.platform == "win32" and os.environ.get("APPDATA"):
        cands.append(os.path.join(os.environ["APPDATA"], "npm", "claude.cmd"))
    for c in cands:
        if c and os.path.isfile(c):
            return c
    return None


def _parse_clock(s: str) -> tuple[int, int] | None:
    """'7am', '9:59pm', '7 PM', '12:00 a.m.', '19:00' -> (h, m)."""
    s = s.strip().lower().replace(".", "").replace(" ", "")
    mer = None
    if s.endswith("am"):
        s, mer = s[:-2], False
    elif s.endswith("pm"):
        s, mer = s[:-2], True
    try:
        h, m = (int(x) for x in s.split(":", 1)) if ":" in s else (int(s), 0)
    except ValueError:
        return None
    if m > 59:
        return None
    if mer is not None:
        if not 1 <= h <= 12:
            return None
        h = (h % 12) + (12 if mer else 0)
    elif h > 23:
        return None
    return h, m


def _parse_month_day(s: str) -> tuple[int, int] | None:
    parts = s.split()
    if len(parts) != 2:
        return None

    def month(p: str):
        p = p.rstrip(".").lower()
        return next((i + 1 for i, m in enumerate(_MONTHS_EN) if len(p) >= 3 and p.startswith(m)), None)

    def day(p: str):
        p = re.sub(r"[a-z]+$", "", p.lower())
        return int(p) if p.isdigit() else None

    m, d = month(parts[0]), day(parts[1])
    if m and d:
        return m, d
    d, m = day(parts[0]), month(parts[1])
    return (m, d) if m and d else None


def parse_reset_text(text: str, now: datetime) -> datetime | None:
    """'Oct 13, 3:30pm (Europe/Berlin)' -> UTC-Zeitpunkt.

    Die CLI schreibt Zeiten in der lokalen Zeitzone des PCs; die Zone in
    Klammern wird daher ignoriert und lokal interpretiert (Windows hat ohne
    tzdata keine IANA-Zonen). Ohne Jahr gilt das nächste Vorkommen."""
    text = re.sub(r"\([^)]*\)", "", text).strip().replace(" at ", ", ")
    year = None
    m_year = re.search(r",\s*(\d{4})\s*,", text)
    if m_year:
        year = int(m_year.group(1))
        text = text[:m_year.start()] + "," + text[m_year.end():]
    if "," in text:
        date_part, time_part = text.rsplit(",", 1)
    else:
        toks = text.split()
        date_part, time_part = (" ".join(toks[:2]), " ".join(toks[2:])) if len(toks) >= 3 else ("", text)
    hm = _parse_clock(time_part)
    if not hm:
        return None
    local_now = now.astimezone()
    md = _parse_month_day(date_part.strip()) if date_part.strip() else None
    candidates = []
    if md:
        years = [year] if year else [local_now.year, local_now.year + 1]
        for y in years:
            try:
                candidates.append(local_now.replace(year=y, month=md[0], day=md[1], hour=hm[0], minute=hm[1],
                                                    second=0, microsecond=0))
            except ValueError:
                continue
    else:
        base = local_now.replace(hour=hm[0], minute=hm[1], second=0, microsecond=0)
        candidates = [base, base + timedelta(days=1)]
    grace = 3600
    for c in candidates:
        if (c - local_now).total_seconds() > -grace:
            return c.astimezone(timezone.utc)
    return None


def parse_usage_text(text: str, now: datetime) -> Reading:
    session = week = fable = None
    spend_pct, spend_reset = None, None
    saw_session_line = False
    for raw in text.splitlines():
        line = raw.strip()
        if ":" not in line:
            continue
        head, body = line.split(":", 1)
        head_l = head.strip().lower()
        pct_m = _PCT.search(body)
        reset = None
        if "resets" in body:
            reset = parse_reset_text(body.split("resets", 1)[1], now)
        if head_l == "current session":
            saw_session_line = True
            if pct_m and reset and reset > now:
                session = Window(int(round(float(pct_m.group(1)))), reset)
        elif head_l == "current week (all models)":
            if pct_m:
                week = Window(int(round(float(pct_m.group(1)))), reset)
        elif head_l.startswith("current week (") and "fable" in head_l:
            if pct_m:
                fable = Window(int(round(float(pct_m.group(1)))), reset)
        elif head_l == "spend limit":
            if pct_m:
                spend_pct, spend_reset = int(round(float(pct_m.group(1)))), reset
    if session is None and week is None and spend_pct is None:
        low = text.lower()
        if "login" in low or "api key" in low or "not logged" in low or "total cost" in low:
            # "Total cost: …" = CLI ohne Abo-Anmeldung (API-Key-Modus oder abgemeldet)
            raise UsageError("no_login", "Claude-CLI nicht mit deinem Abo angemeldet – im Terminal 'claude' "
                                         "starten und /login, oder 'claude setup-token' + CLAUDE_CODE_OAUTH_TOKEN")
        raise UsageError("error", "/usage lieferte keine Limits")
    limit = "applies" if saw_session_line else ("absent" if week is not None else "unknown")
    return Reading(session=session, week=week, fable=fable, spend_pct=spend_pct, spend_resets_at=spend_reset,
                   session_limit=limit)


def run_usage_cli(cli: str, config_dir: Path, default_dir: bool) -> Reading:
    env = dict(os.environ)
    # Keine Werte aus einer laufenden Desktop-App-Sitzung erben
    for k in list(env):
        if k.startswith("CLAUDE_CODE_") and k != "CLAUDE_CODE_OAUTH_TOKEN" or k in ("CLAUDECODE", "ANTHROPIC_BASE_URL"):
            env.pop(k, None)
    if not default_dir:
        env["CLAUDE_CONFIG_DIR"] = str(config_dir)
    args = [cli, "--output-format", "json", "--settings", '{"disableAllHooks":true}', "-p", "/usage"]
    try:
        p = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=90,
                           cwd=str(Path.home()), env=env, stdin=subprocess.DEVNULL,
                           creationflags=0x08000000 if sys.platform == "win32" else 0)
    except subprocess.TimeoutExpired:
        raise UsageError("error", "claude /usage: Zeitüberschreitung") from None
    except OSError as exc:
        raise UsageError("error", f"claude nicht startbar: {exc}") from None
    out = p.stdout.strip()
    text = out
    try:
        data = json.loads(out[out.find("{"):]) if "{" in out else None
        if isinstance(data, dict) and isinstance(data.get("result"), str):
            text = data["result"]
    except ValueError:
        pass
    if not text:
        text = p.stderr
    return parse_usage_text(text, datetime.now(timezone.utc))


# --------------------------------------------------------------------------
# Konten und Abfrage-Planung
# --------------------------------------------------------------------------
def minutes_until(t: datetime | None, now: datetime) -> int:
    if t is None:
        return -1
    return max(0, int(round((t - now).total_seconds() / 60.0)))


def pace_pct(reset_min: int, window_min: int) -> float | None:
    if reset_min < 0:
        return None
    reset_min = min(reset_min, window_min)
    return round(100.0 * (window_min - reset_min) / window_min, 1)


@dataclass
class Account:
    path: Path
    label: str
    state: str = "waiting"
    msg: str = "Noch keine Abfrage"
    last: Reading | None = None
    last_ok_at: float | None = None
    misses: int = 0
    next_due: float = 0.0
    last_poll_at: float = 0.0
    last_rise_at: float = 0.0
    source: str = ""


def default_dirs(cfg_dirs: list[str]) -> list[Path]:
    dirs = [d for d in cfg_dirs if d.strip()]
    if not dirs:
        dirs = [os.environ.get("CLAUDE_CONFIG_DIR") or str(Path.home() / ".claude")]
    out = []
    for d in dirs:
        p = Path(os.path.expandvars(os.path.expanduser(d)))
        if p not in out:
            out.append(p)
    return out


class ClaudeUsage(threading.Thread):
    """Fragt die Limits aller konfigurierten Konten ab und liefert die Anzeige."""

    def __init__(self, config, hooks, on_reset=None):
        super().__init__(name="claude-usage", daemon=True)
        self.config = config
        self.hooks = hooks
        self.on_reset = on_reset
        self._lock = threading.Lock()
        self._wake = threading.Event()
        self._stop = threading.Event()
        self.accounts: list[Account] = []
        self._fired_resets: set = set()
        self._sync_accounts()

    # ------------------------------------------------------------ Steuerung
    def _sync_accounts(self) -> None:
        dirs = default_dirs(self.config.section("claude").get("config_dirs", []))
        with self._lock:
            keep = {a.path: a for a in self.accounts}
            home = str(Path.home())
            self.accounts = [keep.get(d) or Account(d, str(d).replace(home, "~")) for d in dirs]

    def refresh_now(self) -> None:
        now = time.time()
        with self._lock:
            for a in self.accounts:
                a.next_due = max(a.last_poll_at + MIN_GAP_S, now) if a.state != "throttled" else a.next_due
        self._wake.set()

    def on_hook_event(self, kind: str) -> None:
        """Prompt -> bald abfragen; Stop -> ~15 s später (wie Clawdmeter)."""
        delay = {"UserPromptSubmit": 5, "Stop": 15}.get(kind)
        if delay is None:
            return
        now = time.time()
        with self._lock:
            for a in self.accounts:
                if a.state in ("throttled",):
                    continue
                a.next_due = min(a.next_due, max(a.last_poll_at + MIN_GAP_S, now + delay))
        self._wake.set()

    def stop(self) -> None:
        self._stop.set()
        self._wake.set()

    # ------------------------------------------------------------- Abfrage
    def _interval(self, acc: Account) -> float:
        base = float(self.config.section("claude").get("poll_seconds", 300))
        working = self.hooks.working() if self.hooks else False
        if working:
            return max(MIN_GAP_S, base * 0.6)
        if acc.last and acc.last.main_window() is None:
            return base * 2
        return base

    def _poll(self, acc: Account) -> None:
        now = time.time()
        acc.last_poll_at = now
        is_default = bool(self.accounts) and acc is self.accounts[0]
        token = read_token(acc.path, now, use_env=is_default)
        cli = find_claude_cli(self.config.section("claude").get("cli_path", ""))
        try:
            try:
                if token is None:
                    raise UsageError("no_token", f"Keine Claude-Anmeldung in {acc.label}")
                if token.expired(now):
                    raise UsageError("expired", "Token abgelaufen – Claude Code erneuert es beim nächsten Start")
                reading = fetch_usage(token)
                acc.source = "endpoint"
            except UsageError as err:
                # Wie Clawdmeter: ohne (gültiges) Token fragt die Claude-CLI selbst – sie
                # erneuert ihre Anmeldung dabei und sendet keine Nachricht.
                if err.state not in ("no_token", "expired", "rejected") or not cli:
                    raise
                log.info("Claude-Limits %s: %s – frage 'claude -p /usage'", acc.label, err.msg)
                reading = run_usage_cli(cli, acc.path, is_default)
                acc.source = "cli"
        except UsageError as err:
            self._fail(acc, err, now)
            return
        prev = acc.last
        main_prev = prev.main_window() if prev else None
        main_new = reading.main_window()
        if main_new and (main_prev is None or main_new.pct > main_prev.pct):
            acc.last_rise_at = now
        acc.last, acc.last_ok_at, acc.misses = reading, now, 0
        acc.state, acc.msg = "ok", "Aktuell"
        acc.next_due = now + self._interval(acc)
        log.info("Claude-Limits %s: Sitzung %s %%, Woche %s %%", acc.label,
                 reading.session.pct if reading.session else "-", reading.week.pct if reading.week else "-")

    def _fail(self, acc: Account, err: UsageError, now: float) -> None:
        acc.state, acc.msg = err.state, err.msg
        if err.state == "throttled":
            acc.next_due = now + (err.retry_after or 600)
        elif err.state == "no_token":
            acc.next_due = now + 300
        elif err.state == "no_login":
            acc.next_due = now + 900   # CLI-Start kostet ~2 s CPU – ohne Login nur alle 15 min
        elif err.state == "expired":
            acc.next_due = now + MIN_GAP_S
        elif err.state == "offline":
            acc.misses += 1
            acc.next_due = now + min(600, MIN_GAP_S * acc.misses)
        else:  # rejected / error
            acc.misses += 1
            acc.next_due = now + min(1800, 600 * acc.misses)
        log.warning("Claude-Limits %s: %s", acc.label, err.msg)

    def run(self) -> None:
        while not self._stop.is_set():
            self._sync_accounts()
            enabled = self.config.section("claude").get("enabled", True)
            now = time.time()
            if enabled:
                with self._lock:
                    due = [a for a in self.accounts if a.next_due <= now]
                for acc in due:
                    try:
                        self._poll(acc)
                    except Exception:  # noqa: BLE001
                        log.exception("Claude-Abfrage fehlgeschlagen")
                        acc.next_due = time.time() + 600
                self._check_reset()
            self._wake.wait(1.0)
            self._wake.clear()

    # ----------------------------------------------------------- Auswertung
    def _selected(self) -> Account | None:
        good = [a for a in self.accounts if a.last is not None]
        if not good:
            return self.accounts[0] if self.accounts else None
        if len(good) == 1:
            return good[0]
        rising = [a for a in good if a.last_rise_at > 0]
        if rising:
            return max(rising, key=lambda a: a.last_rise_at)
        return max(good, key=lambda a: (a.last.main_window().pct if a.last.main_window() else -1))

    def _check_reset(self) -> None:
        """Reset-Glocke: das Hauptfenster (Sitzung bzw. Woche) ist gerade abgelaufen."""
        acc = self._selected()
        if not acc or not acc.last:
            return
        win = acc.last.main_window()
        if not win or not win.resets_at or win.pct <= 0:
            return
        now = datetime.now(timezone.utc)
        key = (acc.label, win.resets_at.isoformat())
        if now >= win.resets_at and key not in self._fired_resets:
            self._fired_resets.add(key)
            if (now - win.resets_at).total_seconds() < 300 and self.on_reset:
                self.on_reset()
            acc.next_due = min(acc.next_due, max(acc.last_poll_at + MIN_GAP_S, time.time() + 20))

    def view(self) -> dict:
        """Anzeige für Handy und Web-UI."""
        cfg = self.config.section("claude")
        if not cfg.get("enabled", True):
            return {"state": "disabled", "ok": False, "msg": "Claude-Anzeige deaktiviert"}
        with self._lock:
            acc = self._selected()
            if acc is None:
                return {"state": "waiting", "ok": False, "msg": "Kein Konto konfiguriert"}
            r = acc.last
            now_ts = time.time()
            stale = r is None or acc.last_ok_at is None or (now_ts - acc.last_ok_at) > STALE_AFTER_S or acc.misses >= 3
            out = {
                "state": acc.state,
                "ok": r is not None,
                "stale": bool(r is not None and stale),
                "msg": acc.msg,
                "label": acc.label,
                "age_s": int(now_ts - acc.last_ok_at) if acc.last_ok_at else None,
                "next_s": max(0, int(acc.next_due - now_ts)),
                "accounts": len(self.accounts),
                "source": acc.source,
            }
            if r is None:
                return out
        now = datetime.now(timezone.utc)

        def win(w: Window | None, window_min: int):
            if w is None:
                return None
            rm = minutes_until(w.resets_at, now)
            return {"pct": w.pct, "reset_min": rm, "pace": pace_pct(rm, window_min)}

        s, w = win(r.session, SESSION_WINDOW_MIN), win(r.week, WEEK_WINDOW_MIN)
        limited = any(x and x["pct"] >= 100 for x in (s, w)) or (r.spend_pct or 0) >= 100
        out.update({
            "acct": r.kind,
            "s": s,
            "w": w,
            "fable": r.fable.pct if r.fable and r.kind != "ent" else None,
            "spend": None if r.spend_pct is None else {
                "pct": r.spend_pct,
                "reset": f"{r.spend_resets_at.day}. {MONTHS_DE[r.spend_resets_at.month - 1]}"
                if r.spend_resets_at else "",
            },
            "status": "overage" if r.overage else ("limited" if limited else "allowed"),
            "session_limit": r.session_limit,
        })
        return out

    def accounts_view(self) -> list[dict]:
        with self._lock:
            return [{"label": a.label, "state": a.state, "msg": a.msg,
                     "age_s": int(time.time() - a.last_ok_at) if a.last_ok_at else None,
                     "next_s": max(0, int(a.next_due - time.time()))} for a in self.accounts]


def format_reset(minutes: int) -> str:
    """'1h 20m' / '5d 2h' / '45m' – wie auf dem Display."""
    if minutes < 0:
        return "–"
    if minutes >= 24 * 60:
        return f"{minutes // 1440}d {(minutes % 1440) // 60}h"
    if minutes >= 60:
        return f"{minutes // 60}h {minutes % 60}m"
    return f"{minutes}m"

