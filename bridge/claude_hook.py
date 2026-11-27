#!/usr/bin/env python3
"""Claude-Code-Hook für das Desk-Companion-Display (Pendant zu Clawdmeters attention-hook).

Claude Code ruft dieses Skript bei UserPromptSubmit, PostToolUse, Stop,
Notification und PreToolUse(AskUserQuestion) auf und übergibt das Hook-JSON
auf stdin. Weitergeleitet werden nur: Ereignisname, Sitzungs-ID,
Notification-Typ, Toolname und der Name des Projektordners – keine Prompts,
keine Tool-Eingaben.

Bei Alerts (Notification, AskUserQuestion) kommt die Prozesskette dazu, in der
der Hook läuft (nur PIDs und Programmnamen, z. B. claude.exe → WindowsTerminal.exe).
Daraus findet die Bridge beim Tippen am Display das Fenster, das auf dich wartet.

Das Skript gibt nichts aus (Hook-Ausgaben können beim Modell landen), wartet
höchstens ~0,6 s und endet immer mit Exit-Code 0 – auch wenn die Bridge nicht
läuft. Einrichtung: ``python install_hooks.py``.
"""
import json
import os
import sys
import urllib.request


def window_target() -> dict:
    """Vorfahren dieses Prozesses (Windows: Toolhelp-Snapshot) und ggf. das Konsolenfenster."""
    if os.name != "nt":
        return {"chain": [[os.getppid(), ""]]}
    import ctypes
    from ctypes import wintypes

    class PROCESSENTRY32W(ctypes.Structure):
        _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD),
                    ("th32ProcessID", wintypes.DWORD), ("th32DefaultHeapID", ctypes.c_size_t),
                    ("th32ModuleID", wintypes.DWORD), ("cntThreads", wintypes.DWORD),
                    ("th32ParentProcessID", wintypes.DWORD), ("pcPriClassBase", ctypes.c_long),
                    ("dwFlags", wintypes.DWORD), ("szExeFile", ctypes.c_wchar * 260)]

    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    k32.CreateToolhelp32Snapshot.argtypes = [wintypes.DWORD, wintypes.DWORD]
    k32.Process32FirstW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
    k32.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
    k32.CloseHandle.argtypes = [wintypes.HANDLE]
    k32.GetConsoleWindow.restype = wintypes.HWND
    snap = k32.CreateToolhelp32Snapshot(0x2, 0)          # TH32CS_SNAPPROCESS
    parent, names = {}, {}
    if snap and snap != wintypes.HANDLE(-1).value:
        try:
            entry = PROCESSENTRY32W()
            entry.dwSize = ctypes.sizeof(entry)
            ok = k32.Process32FirstW(snap, ctypes.byref(entry))
            while ok:
                parent[entry.th32ProcessID] = entry.th32ParentProcessID
                names[entry.th32ProcessID] = entry.szExeFile
                ok = k32.Process32NextW(snap, ctypes.byref(entry))
        finally:
            k32.CloseHandle(snap)
    chain, pid = [], os.getpid()
    for _ in range(16):
        pid = parent.get(pid)
        if not pid or pid not in names or any(p == pid for p, _n in chain):
            break
        chain.append([pid, names[pid]])
    return {"chain": chain, "console": int(k32.GetConsoleWindow() or 0)}


def main() -> None:
    try:
        raw = sys.stdin.buffer.read(2 * 1024 * 1024)
        data = json.loads(raw.decode("utf-8", "replace") or "{}")
        if not isinstance(data, dict):
            data = {}
    except Exception:  # noqa: BLE001
        data = {}
    cwd = str(data.get("cwd") or "").rstrip("/\\")
    event = {
        "event": str(data.get("hook_event_name") or (sys.argv[1] if len(sys.argv) > 1 else "")),
        "session": str(data.get("session_id") or ""),
        "ntype": data.get("notification_type"),
        "tool": data.get("tool_name"),
        "project": os.path.basename(cwd) if cwd else "",
    }
    if event["event"] == "Notification" or (event["event"] == "PreToolUse" and event["tool"] == "AskUserQuestion"):
        try:
            event["win"] = window_target()
        except Exception:  # noqa: BLE001 – ohne Fensterziel geht der Alert trotzdem raus
            pass
    base = os.environ.get("DESK_COMPANION_URL", "http://127.0.0.1:8080").rstrip("/")
    req = urllib.request.Request(
        base + "/hook",
        data=json.dumps(event).encode("utf-8"),
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    # Kein Proxy für localhost – sonst hängt der Hook an Firmen-Proxys
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    try:
        opener.open(req, timeout=0.6).read()
    except Exception:  # noqa: BLE001 – Bridge aus? Egal.
        pass


if __name__ == "__main__":
    try:
        sys.stdout = open(os.devnull, "w")  # noqa: SIM115
        main()
    except Exception:  # noqa: BLE001
        pass
    sys.exit(0)
