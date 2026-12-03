# -*- coding: utf-8 -*-
from pathlib import Path
from PIL import Image

BASE = Path(r"C:\Users\m1332\Desktop\xinyu\Lock\vibe_images")
OUT = BASE / "composite_healstyle.png"

H = 1080
W_HALF = 720

left = Image.open(BASE / "user_style_ref_1.png").convert("RGB")
left = left.resize((W_HALF, H), Image.LANCZOS)

right = Image.open(BASE / "style_healing_v2_1795143820944_f66ccc64.png").convert("RGB")
right = right.resize((W_HALF, H), Image.LANCZOS)

canvas = Image.new("RGB", (W_HALF * 2, H), (255, 255, 255))
canvas.paste(left, (0, 0))
canvas.paste(right, (W_HALF, 0))
canvas.save(OUT)
print("saved", OUT, canvas.size)
