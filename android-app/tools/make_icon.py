#!/usr/bin/env python3
"""Erzeugt das Launcher-Icon (2×2 Punkte mit Slime-Brücke) als PNG – ohne Zusatzpakete.

    python tools/make_icon.py
"""
import math
import os
import struct
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
RES = os.path.join(HERE, "..", "app", "src", "main", "res")
SIZES = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144}
COLORS = [(0xD9, 0x5B, 0x26), (0xA8, 0xD5, 0xF2), (0x4A, 0x6B, 0x82), (0xD9, 0x5B, 0x26)]


def sd_round_rect(x, y, half, r):
    qx, qy = abs(x) - half + r, abs(y) - half + r
    return min(max(qx, qy), 0.0) + math.hypot(max(qx, 0.0), max(qy, 0.0)) - r


def smin(a, b, k):
    """Weiches Minimum = Metaball-Verschmelzung."""
    h = max(k - abs(a - b), 0.0) / k
    return min(a, b) - h * h * k * 0.25


def render(size: int) -> bytes:
    ss = 4
    rows = []
    for py in range(size):
        row = bytearray([0])
        for px in range(size):
            acc = [0.0, 0.0, 0.0, 0.0]
            for sy in range(ss):
                for sx in range(ss):
                    x = (px + (sx + 0.5) / ss) / size * 2 - 1
                    y = (py + (sy + 0.5) / ss) / size * 2 - 1
                    bg = sd_round_rect(x, y, 0.96, 0.32)
                    if bg > 0:
                        continue
                    col = (0, 0, 0)
                    cs = [(-0.38, -0.38), (0.38, -0.38), (-0.38, 0.38), (0.38, 0.38)]
                    d = [math.hypot(x - cx, y - cy) - 0.27 for cx, cy in cs]
                    # Slime-Brücke zwischen Punkt 0 und 3 (gleiche Farbe, diagonal)
                    bridge = smin(d[0], d[3], 1.16)
                    best = min(range(4), key=lambda i: d[i])
                    if bridge < 0 and bridge <= min(d[1], d[2]):
                        col = COLORS[0]
                    elif d[best] < 0:
                        col = COLORS[best]
                    acc[0] += col[0]
                    acc[1] += col[1]
                    acc[2] += col[2]
                    acc[3] += 255
            n = ss * ss
            row += bytes(int(v / n) for v in acc)
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(t, data):
        return struct.pack(">I", len(data)) + t + data + struct.pack(">I", zlib.crc32(t + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


if __name__ == "__main__":
    for dpi, px in SIZES.items():
        out = os.path.join(RES, f"drawable-{dpi}")
        os.makedirs(out, exist_ok=True)
        with open(os.path.join(out, "ic_launcher.png"), "wb") as fh:
            fh.write(render(px))
        print(f"drawable-{dpi}/ic_launcher.png ({px}px)")
