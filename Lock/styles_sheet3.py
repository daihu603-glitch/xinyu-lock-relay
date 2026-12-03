# -*- coding: utf-8 -*-
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

BASE = Path(r"C:\Users\m1332\Desktop\xinyu\Lock\vibe_images")
OUT = Path(r"C:\Users\m1332\Desktop\简历\cxy\3D-Character Modeling\_work\style_variants_sheet_hair.png")

ITEMS = [
    ("1. Ghibli 吉卜力", "style_ghibli_v5_1795143930180_f1283087.png"),
    ("2. Shinkai 新海诚", "style_shinkai_v4_1795143790089_f0e931a5.png"),
    ("3. Healing 治愈插画", "style_healing_v2_1795143820944_f66ccc64.png"),
    ("4. Pixar 3D", "style_pixar_v2_1795143849729_213f4f51.png"),
    ("5. Chibi Q版", "style_chibi_v2_1795143871967_4ba9ebdd.png"),
    ("6. Paint 厚涂", "style_paint_v4_1795143897428_211eeeec.png"),
]

CELL_W, CELL_H, LABEL_H, PAD = 460, 640, 46, 14
cols, rows = 2, 3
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
