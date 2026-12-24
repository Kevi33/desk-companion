#!/usr/bin/env python3
"""Richtet die Claude-Code-Hooks für Desk Companion ein (oder entfernt sie).

    python install_hooks.py               # Änderungen anzeigen und nachfragen
    python install_hooks.py --yes         # ohne Nachfrage
    python install_hooks.py --uninstall   # Einträge wieder entfernen
    python install_hooks.py --config-dir ~/.claude-work   # anderes Konto

Bearbeitet ``<config dir>/settings.json``. Vor der ersten Änderung wird eine
Sicherung ``settings.json.bak`` angelegt. Fremde Hooks bleiben unangetastet;
eigene Einträge erkennt das Skript an ``claude_hook.py`` und ersetzt sie.
"""
from __future__ import annotations

import argparse
import copy
import difflib
import json
import os
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
HOOK_SCRIPT = HERE / "claude_hook.py"
MARKER = "claude_hook.py"

# Ereignis -> Matcher (None = alle)
EVENTS = {
    "UserPromptSubmit": None,
    "PostToolUse": None,
    "Stop": None,
    "Notification": None,
    "PreToolUse": "AskUserQuestion",
    "SessionEnd": None,
    "PermissionRequest": None,
}
# Sekunden, die Claude Code auf den Hook wartet. PermissionRequest wartet auf den Tipp am Handy; der Dialog am PC
# steht dabei gleichzeitig offen. Etwas mehr als das Maximum von alerts.max_age_min (120 min).
TIMEOUTS = {"PermissionRequest": 7260}


def hook_command() -> str:
    py = getattr(sys, "_base_executable", None) or sys.executable
    # Vorwärts-Slashes + Anführungszeichen funktionieren in cmd.exe und Git Bash
    return f'"{Path(py).as_posix()}" "{HOOK_SCRIPT.as_posix()}"'


def strip_ours(settings: dict) -> dict:
    out = copy.deepcopy(settings)
    hooks = out.get("hooks")
    if not isinstance(hooks, dict):
        return out
    for event in list(hooks):
        groups = hooks[event]
        if not isinstance(groups, list):
            continue
        new_groups = []
        for g in groups:
            if not isinstance(g, dict):
                new_groups.append(g)
                continue
            inner = [h for h in g.get("hooks", []) if not (isinstance(h, dict) and MARKER in str(h.get("command", "")))]
            if inner:
                g = dict(g)
                g["hooks"] = inner
                new_groups.append(g)
            elif not g.get("hooks"):
                new_groups.append(g)
        if new_groups:
            hooks[event] = new_groups
        else:
            del hooks[event]
    if not hooks:
        out.pop("hooks", None)
    return out


def add_ours(settings: dict) -> dict:
    out = strip_ours(settings)
    hooks = out.setdefault("hooks", {})
    cmd = hook_command()
    for event, matcher in EVENTS.items():
        group: dict = {"hooks": [{"type": "command", "command": cmd, "timeout": TIMEOUTS.get(event, 5)}]}
        if matcher:
            group = {"matcher": matcher, **group}
        hooks.setdefault(event, []).append(group)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--config-dir", default=os.environ.get("CLAUDE_CONFIG_DIR") or str(Path.home() / ".claude"))
    ap.add_argument("--uninstall", action="store_true")
    ap.add_argument("--yes", "-y", action="store_true", help="ohne Nachfrage schreiben")
    ap.add_argument("--dry-run", action="store_true", help="nur anzeigen")
    args = ap.parse_args()

    cfg_dir = Path(os.path.expanduser(args.config_dir))
    path = cfg_dir / "settings.json"
    if path.exists():
        try:
            current = json.loads(path.read_text(encoding="utf-8") or "{}")
        except ValueError as exc:
            print(f"{path} ist kein gültiges JSON ({exc}) – bitte erst reparieren.", file=sys.stderr)
            return 2
    else:
        current = {}
    if not isinstance(current, dict):
        print(f"{path} enthält kein JSON-Objekt.", file=sys.stderr)
        return 2

    new = strip_ours(current) if args.uninstall else add_ours(current)
    before = json.dumps(current, indent=2, ensure_ascii=False).splitlines()
    after = json.dumps(new, indent=2, ensure_ascii=False).splitlines()
    if before == after:
        print("Keine Änderung nötig – Hooks sind bereits", "entfernt." if args.uninstall else "eingerichtet.")
        return 0
    print(f"Änderungen an {path}:\n")
    for line in difflib.unified_diff(before, after, "settings.json (alt)", "settings.json (neu)", lineterm=""):
        print(line)
    print()
    if args.dry_run:
        return 0
    if not args.yes:
        try:
            answer = input("Übernehmen? [j/N] ").strip().lower()
        except EOFError:
            answer = ""
        if answer not in ("j", "ja", "y", "yes"):
            print("Abgebrochen – nichts geändert.")
            return 1
    cfg_dir.mkdir(parents=True, exist_ok=True)
    backup = path.with_suffix(".json.bak")
    if path.exists() and not backup.exists():
        shutil.copy2(path, backup)
        print(f"Sicherung: {backup}")
    tmp = path.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(new, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    os.replace(tmp, path)
    print("Fertig." if not args.uninstall else "Hooks entfernt.",
          "Neue Claude-Code-Sitzungen melden sich jetzt am Display." if not args.uninstall else "")
    return 0


if __name__ == "__main__":
    sys.exit(main())
