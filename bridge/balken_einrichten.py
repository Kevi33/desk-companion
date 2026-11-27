#!/usr/bin/env python3
"""Richtet die automatischen Fortschrittsbalken ein (oder entfernt sie wieder).

  python balken_einrichten.py              einrichten
  python balken_einrichten.py --entfernen  alles wieder entfernen

1. Gradle (alle Projekte): legt %USERPROFILE%\\.gradle\\init.d\\desk-companion.gradle an. Damit meldet
   jeder APK-/AAB-Build – aus VS Code, Terminal, Android Studio, "expo run:android" – seinen
   Fortschritt ans Display. Läuft die Bridge nicht, merkt der Build davon nichts.
2. DaVinci Resolve: kopiert "Desk Companion Render-Balken.lua" in den Skript-Ordner von Resolve.
   In Resolve einmal pro Sitzung starten: Arbeitsbereich > Skripte > Desk Companion Render-Balken.
"""
from __future__ import annotations

import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GRADLE_SRC = os.path.join(HERE, "gradle", "desk-progress.gradle")
INIT_DIR = os.path.join(os.path.expanduser("~"), ".gradle", "init.d")
INIT_FILE = os.path.join(INIT_DIR, "desk-companion.gradle")
LUA_NAME = "Desk Companion Render-Balken.lua"
LUA_SRC = os.path.join(HERE, "davinci", LUA_NAME)
APPDATA = os.environ.get("APPDATA") or os.path.join(os.path.expanduser("~"), "AppData", "Roaming")
RESOLVE_DIR = os.path.join(APPDATA, "Blackmagic Design", "DaVinci Resolve", "Support", "Fusion", "Scripts", "Utility")
RESOLVE_ROOT = os.path.join(APPDATA, "Blackmagic Design", "DaVinci Resolve")


def install() -> None:
    os.makedirs(INIT_DIR, exist_ok=True)
    src = GRADLE_SRC.replace("\\", "/")
    with open(INIT_FILE, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("// Desk Companion: Build-Fortschritt aller Gradle-Projekte als Balken am Display.\n"
                 "// Entfernen: bridge\\balken_einrichten.bat --entfernen (oder diese Datei löschen).\n"
                 f'def deskProgressScript = new File("{src}")\n'
                 "gradle.rootProject { p -> if (deskProgressScript.exists()) p.apply(from: deskProgressScript) }\n")
    print(f"[ok] Gradle: {INIT_FILE}")
    if os.path.isdir(RESOLVE_ROOT):
        os.makedirs(RESOLVE_DIR, exist_ok=True)
        shutil.copyfile(LUA_SRC, os.path.join(RESOLVE_DIR, LUA_NAME))
        print(f"[ok] DaVinci Resolve: {os.path.join(RESOLVE_DIR, LUA_NAME)}")
        print("     In Resolve (nach einem Neustart von Resolve): Arbeitsbereich > Skripte > Desk Companion Render-Balken")
    else:
        print("[--] DaVinci Resolve nicht gefunden – übersprungen.")


def remove() -> None:
    for path in (INIT_FILE, os.path.join(RESOLVE_DIR, LUA_NAME)):
        if os.path.exists(path):
            os.remove(path)
            print(f"[ok] entfernt: {path}")
        else:
            print(f"[--] nicht vorhanden: {path}")


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    remove() if "--entfernen" in sys.argv else install()
