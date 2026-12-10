#!/usr/bin/env python3
"""PC-Vorschau der Firmware-Ansichten ohne Board.

Übersetzt die Zeichen-Module aus main/ (gfx, Schrift, Stats-Ansicht) mit clang nach WebAssembly und lässt
sie in Node laufen; heraus kommen PNGs mit genau den Pixeln, die auch das Display zeigen würde (RGB565).

Braucht clang mit WebAssembly-Ziel und wasm-ld (z. B. aus dem Android-NDK) sowie Node 22 oder neuer.
    python tools/preview/preview.py [--out Ordner] [--clang Pfad/zu/clang]
"""
import argparse
import glob
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MAIN = os.path.normpath(os.path.join(HERE, "..", "..", "main"))
SOURCES = ["gfx.c", "gfx_text.c", "font_data.c", "fmt.c", "scene_active.c", "scene_matrix.c", "scene_show.c", "scene_weather.c", "weather_icons.c", "scene_device.c", "scene_settings.c", "scene_clip.c", "scene_pick.c", "png_tiny.c", "config_defaults.c"]


def find_clang(given):
    if given:
        return given
    cands = []
    for root in (os.environ.get("ANDROID_NDK_HOME"), os.environ.get("ANDROID_NDK_ROOT")):
        if root:
            cands += glob.glob(os.path.join(root, "toolchains", "llvm", "prebuilt", "*", "bin", "clang*"))
    sdk = os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT") or os.path.join(
        os.environ.get("LOCALAPPDATA", ""), "Android", "Sdk")
    cands += sorted(glob.glob(os.path.join(sdk, "ndk", "*", "toolchains", "llvm", "prebuilt", "*", "bin", "clang*")),
                    reverse=True)
    for c in cands:
        if os.path.basename(c).lower() in ("clang", "clang.exe"):
            return c
    return shutil.which("clang")


def write_icons(out):
    """Beispiel-Emojis für die Auswahl: genau so erzeugt wie in der Bridge (clip_ai.emoji_b64), sonst leer."""
    icons = []
    try:
        sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "bridge")))
        from companion import clip_ai
        icons = [clip_ai.emoji_b64(e, 72) for e in ("\U0001F602", "\U0001F525", "\U0001F389", "\U0001F44D", "\U0001F60E", "\U0001F4AC")]
    except Exception as e:   # noqa: BLE001 – ohne Bridge/Pillow bleiben die Kacheln leer
        print("Hinweis: keine Beispiel-Emojis (" + str(e) + ")")
    with open(os.path.join(out, "sample_icons.h"), "w", encoding="ascii") as f:
        f.write("static const char *const SAMPLE_ICONS[] = {\n")
        for b in icons:
            f.write('    "' + b + '",\n')
        f.write("    0};\n")


def main():
    ap = argparse.ArgumentParser(description="PC-Vorschau der Firmware-Ansichten")
    ap.add_argument("--out", default=os.path.join(HERE, "out"))
    ap.add_argument("--clang")
    args = ap.parse_args()
    clang = find_clang(args.clang)
    if not clang:
        sys.exit("clang nicht gefunden (Android-NDK installieren oder --clang angeben).")
    os.makedirs(args.out, exist_ok=True)
    write_icons(args.out)
    wasm = os.path.join(args.out, "preview.wasm")
    common = ["--target=wasm32", "-O2", "-std=gnu11", "-mbulk-memory", "-nostdlib", "-fno-math-errno",
              "-Wall", "-Wno-unused-function", "-isystem", os.path.join(HERE, "shim"), "-I", MAIN, "-I", args.out]
    objs = []
    for src in [os.path.join(HERE, "shim.c")] + [os.path.join(MAIN, s) for s in SOURCES] + [os.path.join(HERE, "preview.c")]:
        obj = os.path.join(args.out, os.path.basename(src) + ".o")
        extra = ["-fno-builtin"] if src.endswith("shim.c") else []
        subprocess.run([clang, *common, *extra, "-c", src, "-o", obj], check=True)
        objs.append(obj)
    subprocess.run([clang, "--target=wasm32", "-nostdlib", "-Wl,--no-entry", "-Wl,--allow-undefined",
                    "-Wl,--initial-memory=33554432", "-Wl,-z,stack-size=1048576", "-o", wasm, *objs], check=True)
    subprocess.run(["node", os.path.join(HERE, "run.mjs"), wasm, args.out], check=True)


if __name__ == "__main__":
    main()
