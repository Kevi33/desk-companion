#!/usr/bin/env python3
"""Erzeugt main/font_data.c: Roboto als geglättete 4-Bit-Glyphen in den Größen der Display-Ansichten.

Die App auf dem Xperia zeichnet mit Roboto (Android 4.0). Hier wird dieselbe Schrift vorab gerastert:
jede Größe ein eigener Satz, damit kleine Texte so scharf bleiben wie am Handy. Zwischengrößen
(z. B. die Ringwerte, die beim Ein- und Ausblenden der unteren Zeile wachsen) skaliert gfx_text
aus dem nächstgrößeren Satz.

Fett: Liegt keine Roboto-Bold.ttf vor (Windows bringt nur die normale mit), wird die normale
Schrift gleichmäßig verdickt. Mit --bold <Datei> lässt sich die echte fette Roboto einsetzen.

Aufruf (ohne Argumente sucht es Roboto unter C:/Windows/Fonts bzw. /usr/share/fonts):
    python tools/make_fonts.py [--regular Roboto-Regular.ttf] [--bold Roboto-Bold.ttf] [--sheet fonts.png]

Roboto steht unter der Apache-Lizenz 2.0 (Google), die gerasterten Glyphen dürfen in die Firmware.
"""
import argparse
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "main", "font_data.c")

# Zeichensätze: ASCII, Latin-1 (Umlaute, °, ·, ×) und die typografischen Zeichen, die Bridge und App nutzen
FULL = ([chr(c) for c in range(0x20, 0x7F)] + [chr(c) for c in range(0xA0, 0x100)]
        + list("–—‘’‚“”„•…€−→←↑↓↔⇄"))
DIGITS = list(" 0123456789:.,%+-–−°/AMP")

# (fett, Pixel, Zeichensatz) – Größen aus ActiveScene.java (Design-Pixel = Display-Pixel)
FONTS = [
    (False, 12, FULL), (False, 13, FULL), (False, 14, FULL), (False, 15, FULL), (False, 16, FULL),
    (False, 17, FULL), (False, 19, FULL), (False, 20, FULL), (False, 23, FULL), (False, 30, FULL),
    (False, 21, FULL), (False, 46, DIGITS), (False, 104, DIGITS),   # 21/104: Wetter-Seite (Ort, große Temperatur)
    (True, 18, FULL), (True, 22, FULL), (True, 46, DIGITS), (True, 96, DIGITS),
]

# Verdickung pro Seite in em (Roboto Regular → Bold: Stammbreite etwa 0,092 → 0,135 em)
BOLD_EM = 0.021

REGULAR_CANDIDATES = ["C:/Windows/Fonts/Roboto-Regular.ttf", "/usr/share/fonts/truetype/roboto/unhinted/RobotoTTF/Roboto-Regular.ttf",
                      "/usr/share/fonts/truetype/roboto/Roboto-Regular.ttf"]
# Pfeile u. Ä. fehlen in Roboto: von hier nehmen (nur, wenn vorhanden)
SYMBOL_CANDIDATES = ["C:/Windows/Fonts/seguisym.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"]
BOLD_CANDIDATES = [os.path.join(HERE, "Roboto-Bold.ttf"), "C:/Windows/Fonts/Roboto-Bold.ttf",
                   "/usr/share/fonts/truetype/roboto/unhinted/RobotoTTF/Roboto-Bold.ttf"]


def first(paths):
    for p in paths:
        if p and os.path.isfile(p):
            return p
    return None


def render(font, ch, stroke):
    """Rendert ein Zeichen. Liefert (x, y, w, h, adv16, Pixel 0..15) relativ zur Grundlinie."""
    adv = font.getlength(ch) + 2 * stroke * 0.85
    x0, y0, x1, y1 = font.getbbox(ch, anchor="ls", stroke_width=stroke)
    x0, y0, x1, y1 = math.floor(x0), math.floor(y0), math.ceil(x1), math.ceil(y1)
    w, h = x1 - x0, y1 - y0
    if w <= 0 or h <= 0 or ch.isspace():
        return 0, 0, 0, 0, round(adv * 16), []
    img = Image.new("L", (w, h), 0)
    ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255, anchor="ls",
                             stroke_width=stroke, stroke_fill=255)
    px = [(v * 15 + 127) // 255 for v in img.tobytes()]
    # leere Ränder abschneiden (spart Platz und Zeichenzeit)
    rows = [px[r * w:(r + 1) * w] for r in range(h)]
    while rows and not any(rows[0]):
        rows.pop(0)
        y0 += 1
    while rows and not any(rows[-1]):
        rows.pop()
    if not rows:
        return 0, 0, 0, 0, round(adv * 16), []
    left = min(next(i for i, v in enumerate(r) if v) for r in rows if any(r))
    right = max(len(r) - next(i for i, v in enumerate(reversed(r)) if v) for r in rows if any(r))
    rows = [r[left:right] for r in rows]
    x0 += left
    # Verdickung wächst nach links über den Stift hinaus: um die Hälfte zurückschieben
    x0 += round(stroke * 0.85)
    return x0, y0, right - left, len(rows), round(adv * 16), rows


def signature(font, ch):
    """Gerastertes Zeichen als Vergleichswert (fehlende Zeichen sehen aus wie U+FFFF)."""
    x0, y0, x1, y1 = (math.floor(v) for v in font.getbbox(ch))
    img = Image.new("L", (max(1, x1 - x0 + 2), max(1, y1 - y0 + 2)), 0)
    ImageDraw.Draw(img).text((1 - x0, 1 - y0), ch, font=font, fill=255)
    return img.size, img.tobytes()


def has_glyph(font, ch, notdef):
    return ch.isspace() or signature(font, ch) != notdef


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--regular", default=first(REGULAR_CANDIDATES))
    ap.add_argument("--bold", default=first(BOLD_CANDIDATES))
    ap.add_argument("--sheet", help="Übersichtsbild aller Größen schreiben (PNG)")
    args = ap.parse_args()
    if not args.regular:
        sys.exit("Roboto-Regular.ttf nicht gefunden – Pfad mit --regular angeben.")

    out = []
    out.append("// Erzeugt von tools/make_fonts.py – nicht von Hand ändern.")
    out.append(f"// Schrift: Roboto (Apache-Lizenz 2.0), fehlende Pfeile aus einer Symbolschrift. Fett: {'Roboto-Bold' if args.bold else 'Roboto Regular, verdickt'}.")
    out.append('#include "gfx_text.h"')
    out.append("")
    names = []
    sheet_rows = []
    total = 0
    for bold, size, chars in FONTS:
        path = args.bold if (bold and args.bold) else args.regular
        stroke = size * BOLD_EM if (bold and not args.bold) else 0
        font = ImageFont.truetype(path, size)
        notdef = signature(font, "\uffff")
        sym_path = first(SYMBOL_CANDIDATES)
        sym = ImageFont.truetype(sym_path, size) if sym_path else None
        sym_notdef = signature(sym, "\uffff") if sym else None
        ascent, descent = font.getmetrics()
        name = f"{'b' if bold else 'r'}{size}"
        glyphs, bits = [], bytearray()
        for ch in sorted(set(chars), key=ord):
            src = font
            if not has_glyph(font, ch, notdef):
                if not (sym and ord(ch) > 0xFF and has_glyph(sym, ch, sym_notdef)):
                    continue
                src = sym
            x, y, w, h, adv, rows = render(src, ch, stroke)
            off = len(bits)
            for r in rows:
                for i in range(0, w, 2):
                    hi = r[i]
                    lo = r[i + 1] if i + 1 < w else 0
                    bits.append((hi << 4) | lo)
            assert 0 <= w < 256 and 0 <= h < 256 and -128 <= x < 128 and -128 <= y < 128, (name, ch)
            glyphs.append((ord(ch), w, h, x, y, adv, off))
        total += len(bits) + len(glyphs) * 12
        out.append(f"static const uint8_t {name}_bits[{max(1, len(bits))}] = {{")
        for i in range(0, len(bits), 24):
            out.append("    " + ", ".join(f"0x{b:02x}" for b in bits[i:i + 24]) + ",")
        if not bits:
            out.append("    0,")
        out.append("};")
        out.append(f"static const gfx_glyph_t {name}_glyphs[{len(glyphs)}] = {{")
        for cp, w, h, x, y, adv, off in glyphs:
            out.append(f"    {{0x{cp:04x}, {w}, {h}, {x}, {y}, {adv}, {off}}},")
        out.append("};")
        out.append("")
        full = "true" if chars is FULL else "false"
        names.append(f"    {{{size}, {'true' if bold else 'false'}, {full}, {ascent}, {descent}, "
                     f"{len(glyphs)}, {name}_glyphs, {name}_bits}},")
        sheet_rows.append((name, font, stroke, size))
    out.append("const gfx_font_t gfx_fonts[] = {")
    out.extend(names)
    out.append("};")
    out.append(f"const int gfx_font_count = {len(FONTS)};")
    out.append("")
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))
    print(f"{os.path.normpath(OUT)}: {len(FONTS)} Schriften, {total / 1024:.0f} KB")

    if args.sheet:
        hgt = sum(int(s * 1.35) + 4 for *_, s in sheet_rows) + 10
        img = Image.new("L", (980, hgt), 0)
        d = ImageDraw.Draw(img)
        y = 6
        for name, font, stroke, size in sheet_rows:
            d.text((6, y), f"{name}: Größe 0123456789 % – … · °C äöüß ÄÖÜ", font=font, fill=255,
                   stroke_width=stroke, stroke_fill=255)
            y += int(size * 1.35) + 4
        img.save(args.sheet)


if __name__ == "__main__":
    main()
