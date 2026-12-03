# -*- coding: utf-8 -*-
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

BASE = Path(r"C:\Users\m1332\Desktop\xinyu\Lock\vibe_images")
OUT = Path(r"C:\Users\m1332\Desktop\简历\cxy\3D-Character Modeling\_work\cap_panels_sheet.png")

ITEMS = [
    ("1 neutral", "cap_neutral_1795156484066_8bc7d1ed.png"),
    ("2 happy", "cap_happy_1795156500342_78989803.png"),
    ("3 excited", "cap_excited_1795156521942_1c544095.png"),
    ("4 shy", "cap_shy_1795156541780_f0507a66.png"),
    ("5 coquettish", "cap_coquettish_1795156561812_baa3daf8.png"),
    ("6 worried", "cap_worried_1795156577757_6ee66bb7.png"),
    ("7 sad", "cap_sad_1795156644417_4604ae2e.png"),
    ("8 angry", "cap_angry_1795156665911_a51771e3.png"),
    ("9 surprised", "cap_surprised_1795156690245_e93defb4.png"),
    ("10 sleepy", "cap_sleepy_1795156712995_0cc4e79a.png"),
    ("11 thinking", "cap_thinking_1795156731882_cb3746cb.png"),
]

CELL_W, CELL_H, LABEL_H, PAD = 320, 320, 34, 10
cols = 4
rows = 3
W = cols * CELL_W + (cols + 1) * PAD
H = rows * (CELL_H + LABEL_H) + (rows + 1) * PAD

sheet = Image.new("RGB", (W, H), (250, 250, 252))
draw = ImageDraw.Draw(sheet)
try:
    font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 20)
except Exception:
    font = ImageFont.load_default()

for i, (label, fname) in enumerate(ITEMS):
    r, c = divmod(i, cols)
    x = PAD + c * (CELL_W + PAD)
    y = PAD + r * (CELL_H + LABEL_H + PAD)
    img = Image.open(BASE / fname).convert("RGB")
    img = img.resize((CELL_W, CELL_H), Image.LANCZOS)
    sheet.paste(img, (x, y))
    draw.rectangle([x, y, x + CELL_W - 1, y + CELL_H - 1], outline=(200, 200, 205))
    draw.text((x + 6, y + CELL_H + 4), label, fill=(40, 40, 45), font=font)

OUT.parent.mkdir(parents=True, exist_ok=True)
sheet.save(OUT)
print("saved", OUT, sheet.size)
