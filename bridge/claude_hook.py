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

PermissionRequest ist der Sonderfall: Damit du am Handy siehst, was du genehmigst,
geht hier auch der Inhalt der Anfrage (Befehl, Datei, Frage) an die Bridge auf
diesem PC und von dort nur per USB ans Handy. Das Skript wartet auf deinen Tipp und
gibt dann die Entscheidung aus. Der Dialog am PC steht gleichzeitig offen; antwortest
du dort, beendet Claude Code das Skript. Ohne Antwort gibt es nichts aus.

Sonst gibt das Skript nichts aus (Hook-Ausgaben können beim Modell landen), wartet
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


def _lines(value) -> str:
    if isinstance(value, str):
        return value
    return json.dumps(value, ensure_ascii=False)


def describe(tool: str, ti: dict) -> dict:
    """Anfrage in Titel, Zusatz und vollständigen Inhalt fürs Pop-up übersetzen."""
    note = ti.get("description") if isinstance(ti.get("description"), str) else ""
    if tool in ("Bash", "PowerShell"):
        # Alles außer Befehl und Beschreibung (z. B. „ohne Sandbox“) gehört sichtbar dazu
        extra = [f"[{k}: {_lines(v)}]" for k, v in ti.items() if k not in ("command", "description", "timeout")]
        return {"title": "Befehl ausführen?", "note": note, "detail": "\n".join(extra + [_lines(ti.get("command", ""))])}
    if tool == "ExitPlanMode":
        return {"title": "Plan genehmigen?", "note": "", "detail": _lines(ti.get("plan", ""))}
    title = {"Edit": "Datei ändern?", "MultiEdit": "Datei ändern?", "Write": "Datei schreiben?",
             "NotebookEdit": "Notebook ändern?", "Read": "Datei lesen?", "WebFetch": "Webseite abrufen?",
             "WebSearch": "Im Web suchen?"}.get(tool)
    if title is None:
        parts = tool.split("__")
        title = f"{parts[1]}: {'__'.join(parts[2:])}?" if tool.startswith("mcp__") and len(parts) > 2 else f"{tool}?"
    return {"title": title, "note": "", "detail": "\n".join(f"{k}: {_lines(v)}" for k, v in ti.items())}


def permission(data: dict, out) -> None:
    """PermissionRequest: am Handy fragen und die Entscheidung im Format von Claude Code ausgeben."""
    tool = str(data.get("tool_name") or "")
    ti = data.get("tool_input") if isinstance(data.get("tool_input"), dict) else {}
    cwd = str(data.get("cwd") or "").rstrip("/\\")
    req = {"session": str(data.get("session_id") or ""), "project": os.path.basename(cwd) if cwd else ""}
    question, labels = "", []
    if tool == "AskUserQuestion":
        # Als Knöpfe geht nur eine einzelne Frage mit genau einer Antwort; alles andere bleibt am PC
        qs = ti.get("questions")
        if not (isinstance(qs, list) and len(qs) == 1 and isinstance(qs[0], dict)) or qs[0].get("multiSelect"):
            return
        question = str(qs[0].get("question") or "")
        labels = [str(o.get("label") or "") for o in qs[0].get("options") or [] if isinstance(o, dict)]
        if not question or not 2 <= len(labels) <= 4 or len(set(labels)) != len(labels) or not all(labels):
            return
        details = [f"{o.get('label')}: {o.get('description')}" for o in qs[0]["options"] if o.get("description")]
        req.update(kind="choice", title="Frage an dich", note="", detail="\n".join([question, ""] + details),
                   options=labels)
    else:
        req.update(kind="plan" if tool == "ExitPlanMode" else "permission", **describe(tool, ti))
    # Obergrenze unter dem Body-Limit der Bridge; das Pop-up weist auf Gekürztes hin
    req["cut"] = len(req["detail"]) > 20000
    req["detail"] = req["detail"][:20000]
    try:
        req["win"] = window_target()
    except Exception:  # noqa: BLE001
        pass
    answer = post("/hook/permission", req, 7250)
    decision = None
    if answer.get("do") == "allow":
        decision = {"behavior": "allow"}
        if tool == "ExitPlanMode":
            decision["updatedInput"] = ti
        elif tool == "AskUserQuestion":
            decision["updatedInput"] = dict(ti, answers={question: labels[answer["n"]]})
    elif answer.get("do") == "deny":
        decision = {"behavior": "deny", "message": "Vom Nutzer am Handy abgelehnt."}
    if decision:
        out.write(json.dumps({"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": decision}}))
        out.flush()


def post(path: str, body: dict, timeout: float) -> dict:
    base = os.environ.get("DESK_COMPANION_URL", "http://127.0.0.1:8080").rstrip("/")
    req = urllib.request.Request(base + path, data=json.dumps(body).encode("utf-8"),
                                 headers={"Content-Type": "application/json"}, method="POST")
    # Kein Proxy für localhost – sonst hängt der Hook an Firmen-Proxys
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    answer = json.loads(opener.open(req, timeout=timeout).read().decode("utf-8") or "{}")
    return answer if isinstance(answer, dict) else {}


def main(out) -> None:
    try:
        raw = sys.stdin.buffer.read(2 * 1024 * 1024)
        data = json.loads(raw.decode("utf-8", "replace") or "{}")
        if not isinstance(data, dict):
            data = {}
    except Exception:  # noqa: BLE001
        data = {}
    if data.get("hook_event_name") == "PermissionRequest":
        return permission(data, out)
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
    try:
        post("/hook", event, 0.6)
    except Exception:  # noqa: BLE001 – Bridge aus? Egal.
        pass


if __name__ == "__main__":
    try:
        stdout, sys.stdout = sys.stdout, open(os.devnull, "w")  # noqa: SIM115
        main(stdout)
    except Exception:  # noqa: BLE001
        pass
    sys.exit(0)
