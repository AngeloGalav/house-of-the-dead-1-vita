#!/usr/bin/env python3
"""The Vita's LiveArea pictures (vita/sce_sys): the neutral icon of tools/make_neutral_icon.py (a red crosshair on a
dark tile, drawn from scratch: no game art) as 8-bit palette PNGs, as the LiveArea wants them. Plain Python:
    python3 vita/make_livearea.py"""
import math, os, struct, zlib

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sce_sys")
DARK, TILE, RED = (12, 12, 16), (28, 32, 44), (214, 40, 40)


def mark(dx, dy, n):
    """the crosshair of size n at (dx, dy) from its centre: its cover 0..1 (anti-aliased by 4x4 samples)"""
    hit = 0
    for sy in range(4):
        for sx in range(4):
            x, y = dx + (sx - 1.5) / 4, dy + (sy - 1.5) / 4
            r = math.hypot(x, y)
            ring = abs(r - n * 0.30) < n * 0.055
            cross = (abs(x) < n * 0.035 or abs(y) < n * 0.035) and n * 0.12 < r < n * 0.42
            hit += ring or cross or r < n * 0.05
    return hit / 16


def picture(w, h, n, tile):
    cx, cy = (w - 1) / 2, (h - 1) / 2
    px = []
    for y in range(h):
        for x in range(w):
            dx, dy = x - cx, y - cy
            base = DARK
            if tile:   # the rounded tile behind the mark (the icon)
                half = n / 2
                ax, ay = abs(dx) - (half - n * 0.18), abs(dy) - (half - n * 0.18)
                d = math.hypot(max(ax, 0), max(ay, 0)) + min(max(ax, ay), 0) - n * 0.18
                if d < 0:
                    base = TILE
            else:      # a soft light behind it
                g = math.exp(-(dx * dx + dy * dy) / (2 * (n * 0.6) ** 2))
                base = tuple(int(DARK[i] + (TILE[i] - DARK[i]) * g) for i in range(3))
            a = mark(dx, dy, n) if abs(dx) < n / 2 and abs(dy) < n / 2 else 0
            c = tuple(int(base[i] + (RED[i] - base[i]) * a) for i in range(3))
            px.append(tuple(v & ~3 for v in c))   # (fewer colours: a palette of at most 256)
    return px


def png8(path, w, h, px):
    pal = sorted(set(px))
    assert len(pal) <= 256, len(pal)
    idx = {c: i for i, c in enumerate(pal)}
    raw = b"".join(b"\0" + bytes(idx[px[y * w + x]] for x in range(w)) for y in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)) +
            chunk(b"PLTE", b"".join(bytes(c) for c in pal)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "wb").write(data)


png8(os.path.join(OUT, "icon0.png"), 128, 128, picture(128, 128, 128, True))
png8(os.path.join(OUT, "livearea/contents/bg.png"), 840, 500, picture(840, 500, 300, False))
png8(os.path.join(OUT, "livearea/contents/startup.png"), 280, 158, picture(280, 158, 120, False))
