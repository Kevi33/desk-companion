"""Tastendruck am PC auslösen – für die Long-Press-Aktion am Display.

Wie die Hardware-Tasten von Clawdmeter (Space für Push-to-Talk, Shift+Tab für
den Claude-Code-Modus, Medientasten). Windows: ``SendInput`` über ctypes;
Linux: ``xdotool`` (falls installiert); macOS: nicht unterstützt.
"""
from __future__ import annotations

import logging
import shutil
import subprocess
import sys
import time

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
_EXTENDED = {0xB3, 0xB0, 0xB1, 0xAD, 0xAF, 0xAE}


def _send_windows(codes: list[int]) -> None:
    import ctypes
    from ctypes import wintypes

    KEYEVENTF_KEYUP = 0x0002
    KEYEVENTF_EXTENDEDKEY = 0x0001
    INPUT_KEYBOARD = 1

    class KEYBDINPUT(ctypes.Structure):
        _fields_ = [("wVk", wintypes.WORD), ("wScan", wintypes.WORD), ("dwFlags", wintypes.DWORD),
                    ("time", wintypes.DWORD), ("dwExtraInfo", ctypes.c_size_t)]

    class _U(ctypes.Union):
        _fields_ = [("ki", KEYBDINPUT), ("pad", ctypes.c_byte * 32)]

    class INPUT(ctypes.Structure):
        _fields_ = [("type", wintypes.DWORD), ("u", _U)]

    def ev(vk: int, up: bool) -> INPUT:
        flags = (KEYEVENTF_KEYUP if up else 0) | (KEYEVENTF_EXTENDEDKEY if vk in _EXTENDED else 0)
        inp = INPUT()
        inp.type = INPUT_KEYBOARD
        inp.u.ki = KEYBDINPUT(vk, 0, flags, 0, 0)
        return inp

    seq = [ev(c, False) for c in codes] + [ev(c, True) for c in reversed(codes)]
    arr = (INPUT * len(seq))(*seq)
    ctypes.windll.user32.SendInput(len(seq), arr, ctypes.sizeof(INPUT))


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
