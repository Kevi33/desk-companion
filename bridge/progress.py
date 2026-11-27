#!/usr/bin/env python3
"""Task-Fortschritt an die Bridge melden – für Skripte, Builds, Downloads, KI-Jobs.

Beispiele:
    python progress.py set build 42 --label "Gradle Build"   # 42 %
    python progress.py set render --label "Blender"           # ohne % (Lauflicht)
    python progress.py done build
    python progress.py fail build
    python progress.py remove build
    python progress.py run --label "npm install" -- npm install
        -> läuft während des Befehls als Task, danach fertig/Fehler,
           Exit-Code des Befehls wird durchgereicht
    python progress.py idle off 600     # Display 10 min aktiv halten
    python progress.py idle auto        # wieder automatisch

Ohne Python geht es auch per curl:
    curl -X POST localhost:8080/progress -H "Content-Type: application/json" \
         -d "{\\"id\\":\\"build\\",\\"progress\\":42}"
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import threading
import time
import urllib.request

BASE = os.environ.get("DESK_COMPANION_URL", "http://127.0.0.1:8080").rstrip("/")
_opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def post(path: str, payload: dict, quiet: bool = False) -> dict | None:
    req = urllib.request.Request(BASE + path, data=json.dumps(payload).encode("utf-8"),
                                 headers={"Content-Type": "application/json"}, method="POST")
    try:
        with _opener.open(req, timeout=3) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except Exception as exc:  # noqa: BLE001
        if not quiet:
            print(f"Bridge nicht erreichbar ({BASE}): {exc}", file=sys.stderr)
        return None


def cmd_run(args) -> int:
    tid = args.id or "run"
    label = args.label or " ".join(args.command)[:40]
    post("/progress", {"id": tid, "label": label, "progress": None, "state": "running"}, quiet=True)
    stop = threading.Event()

    def heartbeat():  # hält den Task frisch, auch bei sehr langen Befehlen
        while not stop.wait(60):
            post("/progress", {"id": tid, "label": label, "progress": None}, quiet=True)

    threading.Thread(target=heartbeat, daemon=True).start()
    start = time.time()
    try:
        rc = subprocess.call(args.command)
    except OSError as exc:
        print(f"Befehl konnte nicht gestartet werden: {exc}", file=sys.stderr)
        rc = 127
    stop.set()
    state = "done" if rc == 0 else "error"
    post("/progress", {"id": tid, "label": label, "state": state,
                       "detail": f"{int(time.time() - start)} s, Exit {rc}"}, quiet=True)
    return rc


def main() -> int:
    ap = argparse.ArgumentParser(description="Task-Fortschritt an Desk Companion melden")
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("set", help="Fortschritt setzen")
    s.add_argument("id")
    s.add_argument("percent", nargs="?", type=float)
    s.add_argument("--label")
    s.add_argument("--eta", type=float, help="Restzeit in Sekunden")
    s.add_argument("--detail")
    for name in ("done", "fail", "remove"):
        p = sub.add_parser(name)
        p.add_argument("id")
    r = sub.add_parser("run", help="Befehl als Task ausführen")
    r.add_argument("--id")
    r.add_argument("--label")
    r.add_argument("command", nargs=argparse.REMAINDER)
    i = sub.add_parser("idle", help="Idle-Steuerung")
    i.add_argument("what", choices=["on", "off", "auto"])
    i.add_argument("seconds", nargs="?", type=float, default=300)
    args = ap.parse_args()

    if args.cmd == "set":
        payload = {"id": args.id, "progress": args.percent}
        if args.label:
            payload["label"] = args.label
        if args.eta is not None:
            payload["eta"] = args.eta
        if args.detail:
            payload["detail"] = args.detail
        return 0 if post("/progress", payload) else 1
    if args.cmd in ("done", "fail", "remove"):
        state = {"done": "done", "fail": "error", "remove": "remove"}[args.cmd]
        return 0 if post("/progress", {"id": args.id, "state": state}) else 1
    if args.cmd == "run":
        if args.command and args.command[0] == "--":
            args.command = args.command[1:]
        if not args.command:
            ap.error("run braucht einen Befehl, z. B.: progress.py run -- npm install")
        return cmd_run(args)
    if args.cmd == "idle":
        if args.what == "auto":
            return 0 if post("/idle", {"mode": "auto"}) else 1
        return 0 if post("/idle", {"idle": args.what == "on", "seconds": args.seconds}) else 1
    return 1


if __name__ == "__main__":
    sys.exit(main())
