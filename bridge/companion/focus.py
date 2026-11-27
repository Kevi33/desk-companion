"""Programme am PC nach vorn holen – „Tippen am Display = zum Programm springen“.

Ziele kommen aus zwei Quellen:

* **Claude-Code-Hooks:** ``claude_hook.py`` schickt bei einem Alert die Prozesskette, in der
  der Hook lief (Hook → Shell → Claude Code → Terminal / VS Code / Claude-App). Das erste
  Glied mit einem sichtbaren Fenster ist das Programm, das auf dich wartet.
* **Windows-Mitteilungen:** die App-Kennung (AppUserModelID) der Mitteilung.

Windows lässt Hintergrundprozesse nicht ohne Weiteres Fenster nach vorn holen
(Schutz vor Fokus-Diebstahl). Ein ALT-Tastendruck gibt das Umschalten frei (so steht
es in der Doku zu ``LockSetForegroundWindow``); eine unbelegte Taste (VK 0xE8, wie
AutoHotkeys „Menu-Mask“) verhindert, dass dabei eine Menüleiste aufklappt. Danach
Fenster wiederherstellen und ``SetForegroundWindow`` – notfalls mit ``AttachThreadInput``.

Nur Windows; auf anderen Systemen melden die Funktionen „nicht unterstützt“.
"""
from __future__ import annotations

import logging
import os
import re
import subprocess
import sys
import time

log = logging.getLogger("companion.focus")

IS_WIN = sys.platform == "win32"

# Prozesse mit Fenstern, die nie „das Programm“ sind (Desktop, Shell, Systemdienste)
SKIP_EXE = {
    "explorer.exe", "svchost.exe", "services.exe", "wininit.exe", "winlogon.exe", "sihost.exe",
    "runtimebroker.exe", "dwm.exe", "csrss.exe", "textinputhost.exe", "shellexperiencehost.exe",
    "startmenuexperiencehost.exe", "searchhost.exe", "searchapp.exe", "lockapp.exe", "taskmgr.exe",
}
# Browser: nie per AppsFolder starten (öffnet sonst ein neues Fenster)
BROWSERS = ("chrome", "msedge", "firefox", "brave", "opera", "vivaldi", "308046b0af4a39cb")
_GENERIC = {"microsoft", "windows", "desktop", "com", "squirrel", "app", "apps", "exe", "the", "client",
            "messages", "messenger", "notifications", "immersive", "system", "toast", "www", "net", "org",
            "office", "systemtoast"}

if IS_WIN:
    import ctypes
    from ctypes import wintypes

    user32 = ctypes.WinDLL("user32", use_last_error=True)
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    try:
        dwmapi = ctypes.WinDLL("dwmapi")
    except OSError:  # pragma: no cover
        dwmapi = None

    WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [WNDENUMPROC, wintypes.LPARAM]
    user32.EnumChildWindows.argtypes = [wintypes.HWND, WNDENUMPROC, wintypes.LPARAM]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.GetWindowThreadProcessId.restype = wintypes.DWORD
    for _fn in ("IsWindowVisible", "IsWindow", "IsIconic", "GetWindowTextLengthW", "BringWindowToTop",
                "SetForegroundWindow"):
        getattr(user32, _fn).argtypes = [wintypes.HWND]
    user32.GetWindow.argtypes = [wintypes.HWND, wintypes.UINT]
    user32.GetWindow.restype = wintypes.HWND
    user32.GetAncestor.argtypes = [wintypes.HWND, wintypes.UINT]
    user32.GetAncestor.restype = wintypes.HWND
    user32.GetWindowLongW.argtypes = [wintypes.HWND, ctypes.c_int]
    user32.GetWindowLongW.restype = ctypes.c_long
    user32.GetForegroundWindow.restype = wintypes.HWND
    user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
    user32.AttachThreadInput.argtypes = [wintypes.DWORD, wintypes.DWORD, wintypes.BOOL]
    user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    user32.keybd_event.argtypes = [wintypes.BYTE, wintypes.BYTE, wintypes.DWORD, ctypes.c_size_t]
    kernel32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    kernel32.OpenProcess.restype = wintypes.HANDLE
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel32.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR,
                                                    ctypes.POINTER(wintypes.DWORD)]
    kernel32.GetApplicationUserModelId.argtypes = [wintypes.HANDLE, ctypes.POINTER(ctypes.c_uint32),
                                                   wintypes.LPWSTR]
    kernel32.GetApplicationUserModelId.restype = ctypes.c_long
    kernel32.GetCurrentThreadId.restype = wintypes.DWORD
    if dwmapi is not None:
        dwmapi.DwmGetWindowAttribute.argtypes = [wintypes.HWND, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD]

GW_OWNER = 4
GA_ROOTOWNER = 3
GWL_EXSTYLE = -20
WS_EX_TOOLWINDOW = 0x00000080
SW_RESTORE = 9
SW_SHOW = 5
PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
DWMWA_CLOAKED = 14


# ------------------------------------------------------------------ Prozesse/Fenster
def proc_info(pid: int) -> tuple[str, str]:
    """(exe-Name klein, AppUserModelID bei Store-/MSIX-Apps)."""
    if not IS_WIN or not pid:
        return "", ""
    h = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, int(pid))
    if not h:
        return "", ""
    try:
        buf = ctypes.create_unicode_buffer(1024)
        n = wintypes.DWORD(1024)
        exe = os.path.basename(buf.value).lower() if kernel32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(n)) else ""
        ln = ctypes.c_uint32(512)
        ab = ctypes.create_unicode_buffer(512)
        aumid = ab.value if kernel32.GetApplicationUserModelId(h, ctypes.byref(ln), ab) == 0 else ""
        return exe, aumid
    finally:
        kernel32.CloseHandle(h)


def _pid_of(hwnd) -> int:
    pid = wintypes.DWORD()
    user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    return pid.value


def _is_app_window(hwnd) -> bool:
    if not user32.IsWindowVisible(hwnd) or user32.GetWindow(hwnd, GW_OWNER):
        return False
    if user32.GetWindowTextLengthW(hwnd) <= 0 or user32.GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW:
        return False
    if dwmapi is not None:
        cloaked = ctypes.c_int(0)
        if dwmapi.DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, ctypes.byref(cloaked), 4) == 0 and cloaked.value:
            return False
    return True


def app_windows() -> list[tuple[int, int]]:
    """Sichtbare Hauptfenster als (hwnd, pid), oberstes zuerst."""
    if not IS_WIN:
        return []
    out: list[tuple[int, int]] = []

    def cb(hwnd, _):
        if _is_app_window(hwnd):
            out.append((int(hwnd), _pid_of(hwnd)))
        return True

    user32.EnumWindows(WNDENUMPROC(cb), 0)
    return out


def _uwp_child_pid(hwnd) -> int:
    """Store-Apps laufen im Rahmen von ApplicationFrameHost; die eigentliche App ist ein Kindfenster."""
    found = []
    cls = ctypes.create_unicode_buffer(64)

    def cb(child, _):
        user32.GetClassNameW(child, cls, 64)
        if cls.value == "Windows.UI.Core.CoreWindow":
            found.append(_pid_of(child))
            return False
        return True

    user32.EnumChildWindows(hwnd, WNDENUMPROC(cb), 0)
    return found[0] if found else 0


def window_app(hwnd: int, pid: int | None = None) -> tuple[str, str]:
    """(exe, AppUserModelID) des Programms hinter einem Fenster (Store-Apps aufgelöst)."""
    pid = pid or _pid_of(hwnd)
    exe, aumid = proc_info(pid)
    if exe == "applicationframehost.exe":
        child = _uwp_child_pid(hwnd)
        if child:
            exe, aumid = proc_info(child)
    return exe, aumid


# ------------------------------------------------------------------ Nach vorn holen
def _unlock_foreground() -> None:
    """ALT drücken gibt SetForegroundWindow frei; VK 0xE8 verhindert das Aufklappen von Menüs."""
    KEYUP, ALT, MASK = 0x0002, 0x12, 0xE8
    user32.keybd_event(ALT, 0, 0, 0)
    user32.keybd_event(MASK, 0, 0, 0)
    user32.keybd_event(MASK, 0, KEYUP, 0)
    user32.keybd_event(ALT, 0, KEYUP, 0)


def bring_to_front(hwnd: int) -> bool:
    if not IS_WIN or not hwnd or not user32.IsWindow(hwnd):
        return False
    if user32.IsIconic(hwnd):
        user32.ShowWindow(hwnd, SW_RESTORE)
    _unlock_foreground()
    user32.SetForegroundWindow(hwnd)
    if _is_front(hwnd):
        return True
    # Fallback: an den Eingabe-Thread des aktuellen Vordergrundfensters koppeln
    fg = user32.GetForegroundWindow()
    fg_tid = user32.GetWindowThreadProcessId(fg, None) if fg else 0
    me = kernel32.GetCurrentThreadId()
    attached = bool(fg_tid and fg_tid != me and user32.AttachThreadInput(me, fg_tid, True))
    try:
        user32.BringWindowToTop(hwnd)
        user32.ShowWindow(hwnd, SW_SHOW)
        user32.SetForegroundWindow(hwnd)
    finally:
        if attached:
            user32.AttachThreadInput(me, fg_tid, False)
    time.sleep(0.05)
    return _is_front(hwnd)


def _is_front(hwnd: int) -> bool:
    fg = user32.GetForegroundWindow()
    return bool(fg) and (int(fg) == int(hwnd) or int(user32.GetAncestor(fg, GA_ROOTOWNER) or 0) == int(hwnd))


def foreground_app() -> tuple[int, str, str]:
    """(hwnd, exe, aumid) des Vordergrundfensters."""
    if not IS_WIN:
        return 0, "", ""
    fg = user32.GetForegroundWindow()
    if not fg:
        return 0, "", ""
    root = user32.GetAncestor(fg, GA_ROOTOWNER) or fg
    exe, aumid = window_app(root)
    return int(root), exe, aumid


# ------------------------------------------------------------------ Ziele finden
def window_for_chain(chain: list, console: int = 0) -> int:
    """Fenster zur Prozesskette eines Claude-Hooks: Konsolenfenster oder erster Vorfahr mit Fenster."""
    if not IS_WIN:
        return 0
    if console and user32.IsWindow(console):
        if user32.IsWindowVisible(console):
            return int(console)
        root = user32.GetAncestor(console, GA_ROOTOWNER)
        if root and int(root) != int(console) and user32.IsWindowVisible(root):
            return int(root)
    windows = app_windows()
    by_pid: dict[int, int] = {}
    for hwnd, pid in windows:            # oberstes Fenster je Prozess
        by_pid.setdefault(pid, hwnd)
    for item in chain or []:
        try:
            pid, name = int(item[0]), str(item[1]).lower()
        except (TypeError, ValueError, IndexError):
            continue
        if name in SKIP_EXE:
            break                          # ab hier beginnt die Windows-Shell
        if pid in by_pid:
            exe, _ = proc_info(pid)
            if exe and exe != name:        # PID inzwischen neu vergeben
                continue
            return by_pid[pid]
    return 0


def app_tokens(aumid: str) -> list[str]:
    """Wörter aus einer App-Kennung, mit denen sich exe-Namen vergleichen lassen."""
    out: list[str] = []

    def add(tok: str, min_len: int = 4) -> None:
        lp = tok.lower()
        if len(lp) < min_len or lp in _GENERIC or lp in out:
            return
        if re.fullmatch(r"[0-9a-f]+", lp) and re.search(r"[0-9]", lp):   # GUID-/Hash-Stücke
            return
        out.append(lp)

    if "\\" in aumid or "/" in aumid:                                # Pfad-Kennung: …\Ordner\Programm.exe
        segs = re.split(r"[\\/]", aumid)
        add(segs[-1][:-4] if segs[-1].lower().endswith(".exe") else segs[-1], 3)
        for p in re.split(r"[^A-Za-z0-9]+", segs[-2] if len(segs) > 1 else ""):
            add(p)
    else:
        base = re.sub(r"_[a-z0-9]{13}$", "", aumid.split("!")[0], flags=re.I)   # Store-Hash
        for p in re.split(r"[^A-Za-z0-9]+", base + " " + aumid.split("!")[-1]):
            add(p)
    if aumid.lower() == "308046b0af4a39cb":
        out.append("firefox")
    return out


def window_matches(exe: str, win_aumid: str, aumid: str) -> bool:
    """Gehört ein Fenster (exe, Fenster-AUMID) zu der App mit der Kennung ``aumid``?"""
    if not aumid:
        return False
    if win_aumid and win_aumid.lower() == aumid.lower():
        return True
    stem = exe.lower()[:-4] if exe.lower().endswith(".exe") else exe.lower()
    if not stem or exe.lower() in SKIP_EXE:
        return False
    for tok in app_tokens(aumid):
        if tok in stem or (len(stem) >= 4 and stem in tok):
            return True
    return False


def window_for_aumid(aumid: str) -> int:
    for hwnd, pid in app_windows():
        exe, win_aumid = window_app(hwnd, pid)
        if window_matches(exe, win_aumid, aumid):
            return hwnd
    return 0


def _launch_aumid(aumid: str) -> bool:
    """Aktiviert eine Store-/MSIX-App über ihre Kennung – eine laufende App kommt dabei nach vorn.

    Nur für Paket-Kennungen ("Name_hash!App"): Desktop-Programme (Skripte, Konsolen, Browser)
    würden sonst ein neues Fenster öffnen.
    """
    if not aumid or "!" not in aumid or any(b in aumid.lower() for b in BROWSERS):
        return False
    if not re.fullmatch(r"[\w.!\-]+", aumid):
        return False
    try:
        subprocess.Popen(["explorer.exe", "shell:AppsFolder\\" + aumid], close_fds=True,
                         creationflags=0x08000000)  # CREATE_NO_WINDOW
        return True
    except OSError:
        return False


def focus_target(target: dict | None) -> bool:
    """Holt das Programm zu einem Alert-Ziel nach vorn. True, wenn es geklappt hat."""
    if not target:
        return False
    if not IS_WIN:
        log.info("Programm nach vorn holen wird nur unter Windows unterstützt")
        return False
    try:
        hwnd = 0
        if target.get("hwnd") and user32.IsWindow(int(target["hwnd"])):
            hwnd = int(target["hwnd"])
        if not hwnd and (target.get("chain") or target.get("console")):
            hwnd = window_for_chain(target.get("chain") or [], int(target.get("console") or 0))
        if not hwnd and target.get("aumid"):
            hwnd = window_for_aumid(target["aumid"])
        if hwnd:
            ok = bring_to_front(hwnd)
            log.info("Programm nach vorn geholt: %s (%s)", window_app(hwnd)[0] or hwnd, "ok" if ok else "blockiert")
            return ok
        if target.get("aumid") and _launch_aumid(target["aumid"]):
            log.info("App über ihre Kennung aktiviert: %s", target["aumid"])
            return True
    except Exception:  # noqa: BLE001
        log.exception("Programm nach vorn holen fehlgeschlagen")
    log.info("Kein passendes Fenster gefunden")
    return False
