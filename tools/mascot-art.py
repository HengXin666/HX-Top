#!/usr/bin/env python3
# Writes the mascot pictures and app icons from the source art (HXLoLi blog 看板娘), see docs/design.md
# usage: tools/mascot-art.py <source dir with icon-b.png and mood-*.png>
import sys
from pathlib import Path
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SRC = Path(sys.argv[1] if len(sys.argv) > 1 else "/tmp/v9art")
MOODS = ["idle", "busy", "happy", "annoyed", "worried", "sleep"]
OUT = ROOT / "data/resources/mascot"
ICONS = ROOT / "data/icons"


def defringe(im):
    # give the outermost opaque ring its inner neighbours' colour so no chroma-key tint survives the downscale
    r, g, b, a = im.split()
    inner = a.filter(ImageFilter.MinFilter(5))
    ring = Image.eval(Image.merge("L", (a,)), lambda v: 255 if v else 0)
    ring = Image.composite(Image.new("L", a.size, 0), ring, inner)
    rgb = Image.merge("RGB", (r, g, b))
    # spread inner colours outward: blur only the inner pixels
    inner_rgb = Image.composite(rgb, Image.new("RGB", a.size), inner).filter(ImageFilter.BoxBlur(3))
    weight = inner.filter(ImageFilter.BoxBlur(3))
    px, wp = inner_rgb.load(), weight.load()
    fixed = rgb.copy()
    fp, rp = fixed.load(), ring.load()
    for y in range(a.height):
        for x in range(a.width):
            if rp[x, y] and wp[x, y]:
                k = 255 / wp[x, y]
                c = px[x, y]
                fp[x, y] = tuple(min(255, round(v * k)) for v in c)
    out = fixed.convert("RGBA")
    out.putalpha(a)
    return out


def quant(im):
    # 256-colour palette with alpha: a third of the bytes and no visible banding on flat cel art
    return im.quantize(256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)


def drop_top_scraps(im):
    # the busts were cut from a sheet: bits of the row above can touch the top edge; clear small pieces there
    a = im.getchannel("A")
    w, h = im.size
    ap = a.load()
    total = sum(1 for v in a.tobytes() if v)
    seen = set()
    for x0 in range(w):
        if not ap[x0, 0] or (x0, 0) in seen:
            continue
        comp, stack = [], [(x0, 0)]
        seen.add((x0, 0))
        while stack:
            x, y = stack.pop()
            comp.append((x, y))
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= nx < w and 0 <= ny < h and ap[nx, ny] and (nx, ny) not in seen:
                    seen.add((nx, ny))
                    stack.append((nx, ny))
        if len(comp) < total * 0.2:
            for x, y in comp:
                ap[x, y] = 0
    im.putalpha(a)
    return im


def scaled(im, h):
    w = round(im.width * h / im.height)
    return im.resize((w, h), Image.LANCZOS)


def save(im, path):
    im.save(path, optimize=True)
    return path.stat().st_size


def head(im):
    # the top of the bust: a square around the face
    side = round(im.height * 0.6)
    top = round(im.height * 0.14)
    x = (im.width - side) // 2
    return im.crop((x, top, x + side, top + side))


total = 0
OUT.mkdir(parents=True, exist_ok=True)
for m in MOODS:
    im = defringe(drop_top_scraps(Image.open(SRC / f"mood-{m}.png").convert("RGBA")))
    total += save(quant(scaled(im, 400)), OUT / f"{m}.png")
    total += save(quant(head(im).resize((224, 224), Image.LANCZOS)), OUT / f"{m}-head.png")
print("mascot bytes", total)

icon = Image.open(SRC / "icon-b.png").convert("RGBA")
bbox = icon.getbbox()
for s in [16, 24, 32, 48, 64, 128, 256, 512]:
    src = icon
    if s <= 32:
        # trim most of the transparent margin so the head stays big at tiny sizes
        l, t, r, b = bbox
        pad = 4
        side = max(r - l, b - t) + pad * 2
        cx, cy = (l + r) // 2, (t + b) // 2
        src = icon.crop((cx - side // 2, cy - side // 2, cx + side // 2, cy + side // 2))
    d = ICONS / "hicolor" / f"{s}x{s}"
    d.mkdir(parents=True, exist_ok=True)
    small = src.resize((s, s), Image.LANCZOS)
    if s <= 32:
        small = small.filter(ImageFilter.UnsharpMask(radius=0.6, percent=60, threshold=0))
    save(small, d / "com.hengxin666.HXTop.png")
print("icons done")
