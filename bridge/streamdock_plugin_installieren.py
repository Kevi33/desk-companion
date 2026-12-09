"""Installiert das Desk-Companion-Soundboard-Plugin in die Stream-Dock-Software (Ajazz/MiraBox).

    python streamdock_plugin_installieren.py            # kopieren + Stream Dock neu starten
    python streamdock_plugin_installieren.py --no-restart

Kopiert ``streamdock-plugin/de.deskcompanion.soundboard.sdPlugin`` nach
``%APPDATA%\\HotSpot\\StreamDock\\plugins`` und schreibt ``plugin/token.js`` mit dem Schlüssel aus
``plugin_token.txt`` (legt ihn an, falls die Bridge noch nie lief) und dem Port der Bridge.
"""
from __future__ import annotations

import argparse
import json
import os
import secrets
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.normpath(os.path.join(HERE, "..", "streamdock-plugin", "de.deskcompanion.soundboard.sdPlugin"))
NAME = os.path.basename(SRC)
NO_WINDOW = 0x08000000 if sys.platform == "win32" else 0


def token() -> str:
    path = os.path.join(HERE, "plugin_token.txt")
    try:
        with open(path, encoding="ascii") as fh:
            tok = fh.read().strip()
        if len(tok) >= 16:
            return tok
    except OSError:
        pass
    tok = secrets.token_hex(16)
    with open(path, "w", encoding="ascii") as fh:
        fh.write(tok)
    return tok


def port() -> int:
    try:
        with open(os.path.join(HERE, "config.json"), encoding="utf-8") as fh:
            return int(json.load(fh).get("server", {}).get("port", 8080))
    except (OSError, ValueError):
        return 8080


def key_order() -> str:
    """Ajazz AKP153/AKP153E nummeriert die Tasten intern anders, als sie sichtbar liegen (siehe index.js)."""
    import glob
    base = os.path.join(os.environ.get("APPDATA", ""), "HotSpot", "StreamDock", "profiles")
    for f in glob.glob(os.path.join(base, "*.sdProfile", "manifest.json")):
        try:
            with open(f, encoding="utf-8", errors="replace") as fh:
                if "153" in str(json.load(fh).get("DeviceUUID", "")):
                    return "akp153"
        except (OSError, ValueError):
            continue
    return "normal"


def stream_dock_exe() -> str | None:
    """Pfad der laufenden Stream-Dock-Software (für den Neustart)."""
    try:
        out = subprocess.run(["powershell", "-NoProfile", "-Command",
                              "Get-Process | Where-Object { $_.ProcessName -like 'Stream Dock*' } | "
                              "Select-Object -First 1 -ExpandProperty Path"],
                             capture_output=True, text=True, timeout=20, creationflags=NO_WINDOW).stdout.strip()
        return out or None
    except (OSError, subprocess.SubprocessError):
        return None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--no-restart", action="store_true", help="Stream-Dock-Software nicht neu starten")
    a = ap.parse_args()
    plugins = os.path.join(os.environ.get("APPDATA", ""), "HotSpot", "StreamDock", "plugins")
    if not os.path.isdir(plugins):
        print(f"Stream-Dock-Plugin-Ordner nicht gefunden: {plugins}\nIst die Ajazz-Stream-Dock-Software installiert?")
        return 1
    exe = stream_dock_exe()
    if exe and not a.no_restart:
        print(f"Beende Stream Dock ({os.path.basename(exe)}) …")
        subprocess.run(["taskkill", "/IM", os.path.basename(exe), "/F"], capture_output=True, creationflags=NO_WINDOW)
        time.sleep(2)
    dst = os.path.join(plugins, NAME)
    if os.path.isdir(dst):
        shutil.rmtree(dst)
    shutil.copytree(SRC, dst)
    with open(os.path.join(dst, "plugin", "token.js"), "w", encoding="utf-8") as fh:
        fh.write(f'var DC_TOKEN = "{token()}";\nvar DC_PORT = {port()};\nvar DC_KEY_ORDER = "{key_order()}";\n')
    print(f"Plugin installiert: {dst} (Tastenreihenfolge: {key_order()})")
    if exe and not a.no_restart:
        subprocess.Popen([exe], cwd=os.path.dirname(exe), creationflags=NO_WINDOW)
        print("Stream Dock neu gestartet.")
    elif not exe:
        print("Stream Dock läuft nicht – beim nächsten Start ist das Plugin da.")
    else:
        print("Bitte die Stream-Dock-Software neu starten, damit das Plugin erscheint.")
    print("\nIn der Stream-Dock-Software unter „Desk Companion“: „Clip aufnehmen“ auf eine Taste ziehen und")
    print("„Sound-Platz“ auf so viele freie Tasten, wie du Sounds haben möchtest.")
    print("Optional: „Musik ins Mikro“ auf eine Taste – die anderen hören dann YouTube Music über dein Mikro.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
