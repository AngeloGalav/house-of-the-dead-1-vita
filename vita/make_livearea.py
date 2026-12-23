#!/usr/bin/env python3
"""The Vita's home screen pictures (vita/sce_sys) from the art in assets/, at the console's sizes and as the 8-bit
palette PNGs it wants (each a .png or a .jpg; two of one name: the newer). vita/build.sh runs it; needs Pillow:  python3 vita/make_livearea.py
    icon             icon0.png     128 x 128   the bubble (the console rounds it: the corners are cut)
    background1      bg.png        840 x 500   the LiveArea's background
    logo             startup.png   280 x 158   the picture on the start button (whole, see-through round it)
    background2      pic0.png      960 x 544   the screen while the game starts"""
import os
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ART, OUT = os.path.join(HERE, "..", "assets"), os.path.join(HERE, "sce_sys")
# source, output, size, filled (else fitted inside), where the cut keeps the picture (0 left / top .. 1 right / bottom)
PICTURES = [
    ("icon", "icon0.png", (128, 128), True, (0.5, 0.5)),
    ("background1", "livearea/contents/bg.png", (840, 500), True, (0.5, 0.5)),
    ("logo", "livearea/contents/startup.png", (280, 158), False, (0.5, 0.5)),
    ("background2", "pic0.png", (960, 544), True, (0.5, 0.5)),
]


def source(name):
    found = [f for e in ("png", "jpg", "jpeg") if os.path.isfile(f := os.path.join(ART, f"{name}.{e}"))]
    if not found:
        raise SystemExit(f"no assets/{name}.png or .jpg")
    return max(found, key=os.path.getmtime)


sources = [source(p[0]) for p in PICTURES]   # (all there before anything is written)
for file, (src, dst, (w, h), fill, (ax, ay)) in zip(sources, PICTURES):
    im = Image.open(file).convert("RGBA")
    if fill:
        s = max(w / im.width, h / im.height)
        cw, ch = w / s, h / s
        x, y = (im.width - cw) * ax, (im.height - ch) * ay
        out = im.convert("RGB").resize((w, h), Image.LANCZOS, box=(x, y, x + cw, y + ch))
        out = out.quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG)
    else:
        s = min((w - 16) / im.width, (h - 16) / im.height)   # (a margin of 8 pixels)
        fit = im.resize((round(im.width * s), round(im.height * s)), Image.LANCZOS)
        out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        out.paste(fit, ((w - fit.width) // 2, (h - fit.height) // 2))
        out = out.quantize(256, method=Image.Quantize.FASTOCTREE)
    path = os.path.join(OUT, dst)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    out.save(path, optimize=True, bits=8)
    print(f"{os.path.basename(file)} -> sce_sys/{dst} {w}x{h}, {os.path.getsize(path) // 1024} KB")
