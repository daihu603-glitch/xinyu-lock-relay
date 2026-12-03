# -*- coding: utf-8 -*-
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

BASE = Path(r"C:\Users\m1332\Desktop\xinyu\Lock\vibe_images")
OUT = Path(r"C:\Users\m1332\Desktop\简历\cxy\3D-Character Modeling\_work\cute_versions_sheet.png")

ITEMS = [
    ("1. 厚涂图1→可爱版", "cute_from_paint1_1795146528099_00b2f6bf.png"),
    ("2. 厚涂图2→可爱版", "cute_from_paint2_1795146548418_bff8c3d7.png"),
    ("3. 帽子照1→可爱版", "cute_from_cap1_1795146570206_6d6b4356.png"),
    ("4. 帽子照2→可爱版", "cute_from_cap2_1795146589719_e7bdeef4.png"),
    ("5. 证件照→戴帽Q版", "cute_chibi_cap_1795146610288_0dc8621e.png"),
]

CELL_W, CELL_H, LABEL_H, PAD = 460, 640, 46, 14
cols = 3
rows = 2
W = cols * CELL_W + (cols + 1) * PAD
H = rows * (CELL_H + LABEL_H) + (rows + 1) * PAD

sheet = Image.new("RGB", (W, H), (250, 250, 252))
draw = ImageDraw.Draw(sheet)
try:
    font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 24)
except Exception:
    font = ImageFont.load_default()

for i, (label, fname) in enumerate(ITEMS):
    r, c = divmod(i, cols)
    x = PAD + c * (CELL_W + PAD)
    y = PAD + r * (CELL_H + LABEL_H + PAD)
    img = Image.open(BASE / fname).convert("RGB")
    img.thumbnail((CELL_W, CELL_H), Image.LANCZOS)
    ox = x + (CELL_W - img.width) // 2
    oy = y + (CELL_H - img.height) // 2
    sheet.paste(img, (ox, oy))
    draw.rectangle([x, y, x + CELL_W - 1, y + CELL_H - 1], outline=(200, 200, 205))
    draw.text((x + 6, y + CELL_H + 8), label, fill=(40, 40, 45), font=font)

OUT.parent.mkdir(parents=True, exist_ok=True)
sheet.save(OUT)
print("saved", OUT, sheet.size)
