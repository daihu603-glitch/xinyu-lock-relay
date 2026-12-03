# -*- coding: utf-8 -*-
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont

BASE = Path(r"C:\Users\m1332\Desktop\xinyu\Lock\vibe_images")
OUT = Path(r"C:\Users\m1332\Desktop\简历\cxy\3D-Character Modeling\_work\healstyle_sheet.png")

PAIRS = [
    ("healstyle_glasses_v1_1795146761134_2babe98d.png", "healstyle_glasses.png"),
    ("healstyle_noglass_v1_1795146789926_61ef3f46.png", "healstyle_noglass.png"),
]

for src, dst in PAIRS:
    im = Image.open(BASE / src).convert("RGB")
    w, h = im.size
    half = w // 2
    right = im.crop((half, 0, w, h))
    right.save(BASE / dst)
    # verify left half unchanged vs composite
    comp = Image.open(BASE / "composite_healstyle.png").convert("RGB")
    cw, ch = comp.size
    chalf = cw // 2
    a = np.asarray(comp.crop((0, 0, chalf, ch)), dtype=np.int16)
    b = np.asarray(im.crop((0, 0, chalf, h)).resize((chalf, ch)), dtype=np.int16) if im.size != comp.size else np.asarray(im.crop((0, 0, chalf, ch)), dtype=np.int16)
    diff = np.abs(a - b).mean()
    print(src, im.size, "->", dst, right.size, "left-half mean diff:", round(float(diff), 2))

CELL_W, CELL_H, LABEL_H, PAD = 460, 640, 46, 14
items = [
    ("1. 治愈风-戴眼镜", "healstyle_glasses.png"),
    ("2. 治愈风-不戴眼镜", "healstyle_noglass.png"),
]
W = 2 * CELL_W + 3 * PAD
H = CELL_H + LABEL_H + 2 * PAD
sheet = Image.new("RGB", (W, H), (250, 250, 252))
draw = ImageDraw.Draw(sheet)
try:
    font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 24)
except Exception:
    font = ImageFont.load_default()
for i, (label, fname) in enumerate(items):
    x = PAD + i * (CELL_W + PAD)
    y = PAD
    img = Image.open(BASE / fname).convert("RGB")
    img.thumbnail((CELL_W, CELL_H), Image.LANCZOS)
    ox = x + (CELL_W - img.width) // 2
    oy = y + (CELL_H - img.height) // 2
    sheet.paste(img, (ox, oy))
    draw.rectangle([x, y, x + CELL_W - 1, y + CELL_H - 1], outline=(200, 200, 205))
    draw.text((x + 6, y + CELL_H + 8), label, fill=(40, 40, 45), font=font)
sheet.save(OUT)
print("saved", OUT, sheet.size)
