"""Tastendruck am PC auslösen – für die Long-Press-Aktion am Display.

Wie die Hardware-Tasten von Clawdmeter (Space für Push-to-Talk, Shift+Tab für
den Claude-Code-Modus, Medientasten). Windows: ``SendInput`` über ctypes;
Linux: ``xdotool`` (falls installiert); macOS: nicht unterstützt.
"""
from __future__ import annotations

import logging
import re
import shutil
import subprocess
import sys
import time
from datetime import date

log = logging.getLogger("companion.keys")

# Windows Virtual-Key-Codes
_VK = {
    "space": [0x20], "shift_tab": [0x10, 0x09], "enter": [0x0D], "esc": [0x1B],
    "play_pause": [0xB3], "next": [0xB0], "prev": [0xB1], "mute": [0xAD],
    "vol_up": [0xAF], "vol_down": [0xAE],
}
# xdotool-Namen
_X = {
    "space": "space", "shift_tab": "shift+Tab", "enter": "Return", "esc": "Escape",
    "play_pause": "XF86AudioPlay", "next": "XF86AudioNext", "prev": "XF86AudioPrev",
    "mute": "XF86AudioMute", "vol_up": "XF86AudioRaiseVolume", "vol_down": "XF86AudioLowerVolume",
}
# KEYEVENTF_*
_EXTENDEDKEY, _KEYUP, _UNICODE = 0x0001, 0x0002, 0x0004
_EXTENDED = {0xB3, 0xB0, 0xB1, 0xAD, 0xAF, 0xAE}


def _send_input(events: list[tuple[int, int, int]]) -> bool:
    """``SendInput`` mit (Virtual-Key, Scancode, Flags) je Ereignis – in einem Aufruf, damit nichts dazwischenkommt."""
    import ctypes
    from ctypes import wintypes

    INPUT_KEYBOARD = 1

    class KEYBDINPUT(ctypes.Structure):
        _fields_ = [("wVk", wintypes.WORD), ("wScan", wintypes.WORD), ("dwFlags", wintypes.DWORD),
                    ("time", wintypes.DWORD), ("dwExtraInfo", ctypes.c_size_t)]

    class _U(ctypes.Union):
        _fields_ = [("ki", KEYBDINPUT), ("pad", ctypes.c_byte * 32)]

    class INPUT(ctypes.Structure):
        _fields_ = [("type", wintypes.DWORD), ("u", _U)]

    arr = (INPUT * len(events))()
    for inp, (vk, scan, flags) in zip(arr, events):
        inp.type = INPUT_KEYBOARD
        inp.u.ki = KEYBDINPUT(vk, scan, flags, 0, 0)
    return ctypes.windll.user32.SendInput(len(events), arr, ctypes.sizeof(INPUT)) == len(events)


def _send_windows(codes: list[int]) -> None:
    def ev(vk: int, up: bool) -> tuple[int, int, int]:
        return vk, 0, (_KEYUP if up else 0) | (_EXTENDEDKEY if vk in _EXTENDED else 0)

    _send_input([ev(c, False) for c in codes] + [ev(c, True) for c in reversed(codes)])


def expand_text(text: str, today: date | None = None) -> str:
    """Platzhalter für die Taste „Text mit Datum“: ``{datum}`` -> heutiges Datum als TT.MM.JJ."""
    return re.sub(r"\{datum\}", (today or date.today()).strftime("%d.%m.%y"), text, flags=re.IGNORECASE)


def text_events(text: str) -> list[tuple[int, int, int]]:
    """Text -> Tastenereignisse. Zeichen gehen als Unicode raus (unabhängig vom Tastaturlayout, Zwischenablage
    bleibt unberührt); Zeilenumbruch und Tabulator als echte Tasten."""
    out = []
    for ch in text.replace("\r\n", "\n").replace("\r", "\n"):
        if ch in "\n\t":
            vk = 0x0D if ch == "\n" else 0x09
            out += [(vk, 0, 0), (vk, 0, _KEYUP)]
            continue
        raw = ch.encode("utf-16-le", "ignore")
        for i in range(0, len(raw), 2):     # Emojis bestehen aus zwei UTF-16-Einheiten
            unit = int.from_bytes(raw[i:i + 2], "little")
            out += [(0, unit, _UNICODE), (0, unit, _UNICODE | _KEYUP)]
    return out


def type_text(text: str) -> bool:
    """Schreibt den Text ins gerade aktive Fenster (Platzhalter siehe :func:`expand_text`)."""
    events = text_events(expand_text(text))
    if not events or sys.platform != "win32":
        return False
    try:
        return _send_input(events)
    except Exception:  # noqa: BLE001
        log.exception("Text einfügen fehlgeschlagen")
        return False


def press(action: str) -> bool:
    """Löst die Aktion aus. Rückgabe True bei Erfolg."""
    if action not in _VK:
        return False
    try:
        if sys.platform == "win32":
            _send_windows(_VK[action])
            return True
        if sys.platform.startswith("linux") and shutil.which("xdotool"):
            subprocess.run(["xdotool", "key", "--clearmodifiers", _X[action]], timeout=3, check=False)
            return True
    except Exception:  # noqa: BLE001
        log.exception("Tastendruck %s fehlgeschlagen", action)
        return False
    log.warning("Tastendruck %s wird auf diesem System nicht unterstützt", action)
    return False


_last = 0.0


def press_throttled(action: str) -> bool:
    """Maximal ein Tastendruck pro 400 ms (gegen versehentliches Mehrfachauslösen)."""
    global _last
    now = time.monotonic()
    if now - _last < 0.4:
        return False
    _last = now
    return press(action)
