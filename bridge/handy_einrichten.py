#!/usr/bin/env python3
"""Richtet das Xperia U als reines Desk-Companion-Display ein.

Ohne Optionen wird nur der Plan angezeigt – am Handy ändert sich nichts.

  python handy_einrichten.py                 Bestandsaufnahme + Plan (ändert nichts)
  python handy_einrichten.py --los           Plan ausführen (alles umkehrbar):
                                             APK installieren, Bloatware deaktivieren,
                                             Desk Companion als Startbildschirm, WLAN und
                                             mobile Daten aus, App starten
  python handy_einrichten.py --los --deinstallieren
                                             zusätzlich die vom Nutzer installierten Apps
                                             ENDGÜLTIG entfernen (Rückfrage "JA")
  python handy_einrichten.py --rueckgaengig  alles Deaktivierte wieder einschalten

"Deaktivieren" (pm disable) lässt die App auf dem Handy, sie startet nur nie wieder und
verschwindet aus allen Listen – jederzeit mit --rueckgaengig umkehrbar. Systemkomponenten,
Root-Verwaltung, Tastatur und Sperrbildschirm werden nie angefasst. Was geändert wurde,
steht in handy_einrichtung.json (pro Gerät).
"""
from __future__ import annotations

import argparse
import glob
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from companion.adb_link import APP_PACKAGE, find_adb  # noqa: E402

STATE_FILE = os.path.join(HERE, "handy_einrichtung.json")
SONY_HOME = "com.sonyericsson.home"
NO_WINDOW = 0x08000000 if sys.platform == "win32" else 0
SU_ENV = "LD_LIBRARY_PATH=/vendor/lib:/system/lib "   # alte su-Versionen verlieren sonst die Bibliotheken

# Vorinstallierte Apps ohne Aufgabe auf einem Tisch-Display. Ein Eintrag passt auf den
# Paketnamen selbst und alle Unterpakete (Eintrag + "."); Einträge mit "." am Ende sind Präfixe.
DISABLE = [
    # Google
    "com.android.vending", "com.google.android.youtube", "com.google.android.apps.", "com.google.android.gm",
    "com.google.android.talk", "com.google.android.music", "com.google.android.street",
    "com.google.android.videos", "com.google.android.voicesearch", "com.google.android.googlequicksearchbox",
    "com.google.android.feedback", "com.google.android.partnersetup", "com.google.android.tts",
    "com.android.chrome",
    # Sony
    "com.sonyericsson.music", "com.sonyericsson.album", "com.sonyericsson.android.camera",
    "com.sonyericsson.fmradio", "com.sonyericsson.trackid", "com.sonyericsson.video",
    "com.sonyericsson.timescape", "com.sonyericsson.android.timescape", "com.sonyericsson.updatecenter",
    "com.sonyericsson.extras.liveware", "com.sonyericsson.dlna", "com.sonyericsson.facebook",
    "com.sonyericsson.conversations", "com.sonyericsson.android.socialphonebook", "com.sonyericsson.idd",
    "com.sonyericsson.storefront", "com.sonyericsson.sonyselect", "com.sonyericsson.notes",
    "com.sonyericsson.android.notes", "com.sonyericsson.android.pcc", "com.sonyericsson.android.xperialink",
    "com.sonyericsson.mediaproxy", "com.sonyericsson.android.mediaconverter", "com.sonyericsson.weather",
    "com.sonyericsson.android.weather", "com.sonyericsson.android.smartsearch", "com.sonyericsson.android.wakeup",
    # andere Vorinstallierte
    "com.facebook.", "com.mcafee.", "com.mobisystems.", "com.sony.snei.", "com.wisepilot.", "de.gavitec.",
    "com.android.email", "com.android.browser", "com.android.calendar", "com.android.music",
    "com.android.gallery3d", "com.android.deskclock", "com.android.mms", "com.android.contacts",
    "com.android.quicksearchbox", "com.android.voicedialer", "com.android.musicfx",
]

# Wird nie angefasst – auch nicht, wenn es oben passen würde.
KEEP = [
    "android", APP_PACKAGE, "com.android.systemui", "com.android.phone", "com.android.providers.",
    "com.android.settings", "com.android.packageinstaller", "com.android.defcontainer", "com.android.keychain",
    "com.android.certinstaller", "com.android.inputdevices", "com.android.server.", "com.android.location",
    "com.google.android.gsf", "com.google.android.gsf.login", "com.stericsson.", "com.sonyericsson.textinput",
    "com.sonyericsson.lockscreen", "com.sonyericsson.usbux", "com.sonyericsson.provider",
    "com.sonyericsson.setupwizard", SONY_HOME,
    # Root-Verwaltung und Werkzeuge: ohne sie gibt es kein su mehr (LED-Leiste!)
    "com.noshufou.android.su", "eu.chainfire.supersu", "com.koushikdutta.superuser", "com.topjohnwu.magisk",
    "stericson.busybox", "jackpal.androidterm",
]


def matches(pkg: str, entries: list[str]) -> bool:
    for e in entries:
        if e.endswith("."):
            if pkg.startswith(e):
                return True
        elif pkg == e or pkg.startswith(e + "."):
            return True
    return False


# ---------------------------------------------------------------------------- adb
class Phone:
    def __init__(self, adb: str, serial: str):
        self.adb, self.serial = adb, serial
        self.root = False

    def run(self, *args: str, timeout: float = 30.0) -> str:
        try:
            p = subprocess.run([self.adb, "-s", self.serial, *args], capture_output=True, timeout=timeout,
                               creationflags=NO_WINDOW)
        except subprocess.TimeoutExpired:
            return "TIMEOUT"
        return (p.stdout + p.stderr).decode("utf-8", "replace").replace("\r", "").strip()

    def shell(self, cmd: str, timeout: float = 30.0) -> str:
        return self.run("shell", cmd, timeout=timeout)

    def sh_root(self, cmd: str, timeout: float = 45.0) -> str:
        """Mit Root (falls vorhanden) – sonst als normaler Shell-Nutzer."""
        if self.root:
            return self.shell(f"su -c '{SU_ENV}{cmd}'", timeout=timeout)
        return self.shell(cmd, timeout=timeout)

    def prop(self, name: str) -> str:
        return self.shell(f"getprop {name}", timeout=10)

    def packages(self) -> tuple[dict[str, str], set[str], set[str]]:
        """{paket: apk-pfad}, System-Pakete und deaktivierte Pakete."""
        pk: dict[str, str] = {}
        for line in self.shell("pm list packages -f", timeout=60).splitlines():
            line = line.strip()
            if line.startswith("package:") and "=" in line:
                path, name = line[8:].rsplit("=", 1)
                pk[name.strip()] = path.strip()

        def flagged(flag: str) -> set[str] | None:
            out = self.shell(f"pm list packages {flag}", timeout=60)
            if re.search(r"(?i)error|unknown option|usage:", out):
                return None                                    # ältere pm ohne diese Option
            return {ln.strip()[8:].strip() for ln in out.splitlines() if ln.strip().startswith("package:")}

        # "-3" nutzt das System-Flag: aktualisierte System-Apps liegen unter /data/app, sind aber keine
        # selbst installierten Apps. Ohne "-3" entscheidet der Pfad.
        third = flagged("-3")
        if third is None:
            third = {p for p, path in pk.items() if path.startswith(("/data/", "/mnt/"))}
        return pk, set(pk) - third, flagged("-d") or set()

    def disable_many(self, pkgs: list[str], verb: str = "disable") -> set[str]:
        """pm disable/enable in Blöcken (eine su-Abfrage pro Block). Gibt die erfolgreichen zurück."""
        done: set[str] = set()
        want = "new state: " + ("disabled" if verb == "disable" else "enabled")
        for i in range(0, len(pkgs), 8):
            block = pkgs[i:i + 8]
            out = self.sh_root("; ".join(f"pm {verb} {p}" for p in block), timeout=240)
            for line in out.splitlines():
                if want in line:
                    for p in block:
                        if f"Package {p} " in line:
                            done.add(p)
            for p in block:
                print(f"      {'ok ' if p in done else 'FEHLER'} {p}")
            if not done.intersection(block) and out:
                print(f"      Ausgabe: {out[-160:]}")
        return done


def pick_device(adb: str, serial: str | None) -> str:
    out = subprocess.run([adb, "devices"], capture_output=True, creationflags=NO_WINDOW).stdout.decode()
    devs = [ln.split()[0] for ln in out.splitlines()[1:] if ln.strip().endswith("device")]
    others = [ln for ln in out.splitlines()[1:] if ln.strip() and not ln.strip().endswith("device")]
    if serial:
        if serial not in devs:
            sys.exit(f"Gerät {serial} nicht verbunden. Gefunden: {', '.join(devs) or 'keins'}")
        return serial
    if not devs:
        hint = ""
        if any("unauthorized" in o for o in others):
            hint = "\n  Am Handy erscheint eine Abfrage 'USB-Debugging zulassen?' – bitte bestätigen."
        sys.exit("Kein Handy gefunden. USB-Kabel stecken, am Handy unter Einstellungen > Entwickleroptionen "
                 "'USB-Debugging' einschalten." + hint)
    if len(devs) > 1:
        sys.exit("Mehrere Geräte verbunden – bitte mit --serial auswählen: " + ", ".join(devs))
    return devs[0]


def find_apk(path: str | None) -> str | None:
    if path:
        return path if os.path.isfile(path) else None
    cands = sorted(glob.glob(os.path.join(HERE, "..", "dist", "desk-companion-*.apk")), key=os.path.getmtime)
    return os.path.abspath(cands[-1]) if cands else None


def load_state() -> dict:
    try:
        with open(STATE_FILE, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_state(state: dict) -> None:
    with open(STATE_FILE, "w", encoding="utf-8") as f:
        json.dump(state, f, indent=2, ensure_ascii=False)


# ---------------------------------------------------------------------------- Plan
def make_plan(pk: dict[str, str], system: set[str], disabled: set[str]) -> dict:
    user = sorted(p for p in pk if p not in system and not matches(p, KEEP))
    to_disable = sorted(p for p in system if p not in disabled and matches(p, DISABLE) and not matches(p, KEEP))
    keep = sorted(p for p in pk if p not in to_disable and p not in user)
    return {"disable": to_disable, "user": user, "keep": keep, "already": sorted(disabled)}


def print_plan(ph: Phone, plan: dict, apk: str | None, pk: dict[str, str], show_all: bool) -> None:
    print()
    print("Plan (nichts davon ist bisher passiert):")
    print(f"  1. App installieren/aktualisieren: {os.path.basename(apk) if apk else 'KEINE APK in dist/ gefunden'}")
    print(f"  2. Deaktivieren (umkehrbar) – {len(plan['disable'])} vorinstallierte Apps:")
    for p in plan["disable"]:
        print(f"       - {p}")
    home = SONY_HOME in pk and SONY_HOME not in plan["already"]
    if home:
        print(f"  3. Startbildschirm: Sony-Launcher ({SONY_HOME}) deaktivieren -> Desk Companion ist HOME"
              + ("" if ph.root else "  [ohne Root: Auswahl 'Immer' am Handy]"))
    print("  4. WLAN und mobile Daten aus (das Display bekommt alles über USB)")
    print("  5. Desk Companion starten")
    if plan["user"]:
        print(f"\n  Nur mit --deinstallieren (ENDGÜLTIG, Daten weg) – {len(plan['user'])} selbst installierte Apps:")
        for p in plan["user"]:
            print(f"       - {p}")
    else:
        print("\n  Keine selbst installierten Apps gefunden.")
    if plan["already"]:
        print(f"\n  Bereits deaktiviert: {len(plan['already'])}")
    print(f"\n  Bleibt unverändert: {len(plan['keep'])} Pakete (Systemkomponenten, Tastatur, Root, …)"
          + ("" if show_all else "  – Liste mit --alle"))
    if show_all:
        for p in plan["keep"]:
            print(f"       · {p}")


# ---------------------------------------------------------------------------- Ausführen
def execute(ph: Phone, plan: dict, apk: str | None, pk: dict[str, str], uninstall: bool, yes: bool) -> None:
    state = load_state()
    st = state.setdefault(ph.serial, {"disabled": [], "uninstalled": []})
    st["zuletzt"] = time.strftime("%Y-%m-%d %H:%M")

    print("\n[1/5] App installieren …")
    if apk:
        out = ph.run("install", "-r", apk, timeout=180)
        print("      " + (out.splitlines()[-1] if out else "?"))
        if "Success" not in out:
            sys.exit("Installation fehlgeschlagen – nichts weiter geändert.")
    else:
        print("      übersprungen (keine APK – erst bauen: android-app\\gradlew.bat assembleDebug)")

    print(f"[2/5] {len(plan['disable'])} Apps deaktivieren …")
    for p in sorted(ph.disable_many(plan["disable"])):
        if p not in st["disabled"]:
            st["disabled"].append(p)
    save_state(state)

    if uninstall and plan["user"]:
        print(f"\nEndgültig deinstallieren ({len(plan['user'])}): " + ", ".join(plan["user"]))
        answer = "JA" if yes else input("Die Apps und ihre Daten sind danach weg. Zum Bestätigen JA tippen: ").strip()
        if answer == "JA":
            for p in plan["user"]:
                out = ph.run("uninstall", p, timeout=90)
                ok = "Success" in out
                print(f"      {'ok ' if ok else 'FEHLER'} {p}" + ("" if ok else f"  ({out[-90:]})"))
                if ok:
                    st["uninstalled"].append(p)
            save_state(state)
        else:
            print("      abgebrochen – nichts deinstalliert.")

    print("[3/5] Startbildschirm …")
    if SONY_HOME in pk and ph.root:
        out = ph.sh_root(f"pm disable {SONY_HOME}")
        if "new state: disabled" in out:
            st["launcher_aus"] = True
            print("      Sony-Launcher deaktiviert – Desk Companion ist jetzt der Startbildschirm")
        else:
            print(f"      Sony-Launcher ließ sich nicht deaktivieren ({out[-90:]})")
    else:
        ph.shell("am start -a android.intent.action.MAIN -c android.intent.category.HOME")
        print("      Am Handy 'Desk Companion' wählen und 'Immer'/'Standard' antippen.")
    save_state(state)

    print("[4/5] WLAN und mobile Daten aus …")
    first = (ph.shell("dumpsys wifi", timeout=20).splitlines() or [""])[0]   # "Wi-Fi is enabled"
    if "enabled" in first.lower():
        st["wlan_war_an"] = True
    ph.sh_root("svc wifi disable")
    ph.sh_root("svc data disable")
    st["daten_aus"] = True
    save_state(state)

    print("[5/5] Desk Companion starten …")
    ph.shell(f"am start -n {APP_PACKAGE}/.MainActivity")
    print(f"\nFertig. Änderungen gespeichert in {os.path.basename(STATE_FILE)} – rückgängig mit --rueckgaengig.")
    print("Jetzt start_bridge.bat starten (oder läuft schon) – das Display zeigt dann die Daten vom PC.")


def undo(ph: Phone) -> None:
    state = load_state()
    st = state.get(ph.serial)
    if not st:
        sys.exit("Für dieses Gerät ist nichts gespeichert.")
    print("Wieder aktivieren:")
    back = ph.disable_many(list(st.get("disabled", [])), verb="enable")
    st["disabled"] = [p for p in st.get("disabled", []) if p not in back]
    if st.pop("launcher_aus", False):
        print("  Sony-Launcher: " + ph.sh_root(f"pm enable {SONY_HOME}")[-60:])
    if st.pop("wlan_war_an", False):
        ph.sh_root("svc wifi enable")
        print("  WLAN wieder an")
    if st.pop("daten_aus", False):
        ph.sh_root("svc data enable")
        print("  mobile Daten wieder an")
    if st.get("uninstalled"):
        print("  Deinstalliert (nicht wiederherstellbar, bei Bedarf neu installieren): " + ", ".join(st["uninstalled"]))
    save_state(state)


# ---------------------------------------------------------------------------- main
def main() -> None:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="Xperia U als reines Desk-Companion-Display einrichten.")
    ap.add_argument("--los", action="store_true", help="Plan ausführen (umkehrbar)")
    ap.add_argument("--deinstallieren", action="store_true",
                    help="zusätzlich selbst installierte Apps endgültig entfernen (mit Rückfrage)")
    ap.add_argument("--ja", action="store_true", help="Rückfrage beim Deinstallieren bereits beantwortet")
    ap.add_argument("--rueckgaengig", action="store_true", help="Deaktiviertes wieder einschalten")
    ap.add_argument("--alle", action="store_true", help="auch die unveränderten Pakete auflisten")
    ap.add_argument("--apk", help="Pfad zur APK (Standard: neueste in dist/)")
    ap.add_argument("--serial", help="Gerät, falls mehrere verbunden sind")
    a = ap.parse_args()

    adb = find_adb()
    if not adb:
        sys.exit("adb nicht gefunden – Android SDK Platform-Tools installieren.")
    ph = Phone(adb, pick_device(adb, a.serial))
    model = ph.prop("ro.product.model")
    print(f"Gerät: {model} ({ph.serial}), Android {ph.prop('ro.build.version.release')}, "
          f"Firmware {ph.prop('ro.build.display.id')}")
    print("Root prüfen … (falls am Handy eine Superuser-Abfrage erscheint: 'Zulassen')")
    ph.root = "uid=0" in ph.shell("su -c id", timeout=40)
    print("Root: " + ("ja" if ph.root else "nein – System-Apps lassen sich dann evtl. nicht deaktivieren"))

    if a.rueckgaengig:
        undo(ph)
        return
    pk, system, disabled = ph.packages()
    if not pk:
        sys.exit("Paketliste leer – ist das Handy entsperrt und vollständig gestartet?")
    apk = find_apk(a.apk)
    plan = make_plan(pk, system, disabled)
    print_plan(ph, plan, apk, pk, a.alle)
    if not a.los and sys.stdin.isatty() and sys.stdout.isatty():
        a.los = input("\nPlan jetzt ausführen? (j/N) ").strip().lower() in ("j", "ja", "y")
        if a.los and plan["user"] and not a.deinstallieren:
            a.deinstallieren = input("Selbst installierte Apps auch endgültig löschen? (j/N) ").strip().lower() in ("j", "ja")
    if a.los:
        execute(ph, plan, apk, pk, a.deinstallieren, a.ja)
    else:
        print("\nNichts geändert. Ausführen mit:  python handy_einrichten.py --los")


if __name__ == "__main__":
    main()
