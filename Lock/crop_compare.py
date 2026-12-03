from PIL import Image, ImageDraw, ImageFont

ATLAS = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/senyu_atlas_likeness_v1_1795139825531_f43d2962.png"
CROPS_DIR = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/senyu_likeness_crops"
OUT = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/face_likeness_comparison.png"

NEW_BOXES = {
    "neutral": (528, 10, 815, 203),
    "happy": (862, 10, 1147, 203),
    "excited": (1194, 10, 1478, 203),
    "shy": (528, 258, 815, 452),
    "coquettish": (862, 258, 1147, 452),
    "worried": (1194, 258, 1478, 452),
    "sad": (528, 505, 815, 696),
    "angry": (862, 505, 1147, 696),
    "surprised": (1194, 505, 1478, 696),
    "sleepy": (528, 750, 815, 942),
    "thinking": (862, 750, 1147, 942),
}

import os
os.makedirs(CROPS_DIR, exist_ok=True)
atlas = Image.open(ATLAS).convert("RGB")

# sample interior background color from a panel corner (inside border)
probe = atlas.crop((535, 17, 560, 42))
colors = probe.getcolors(maxcolors=100000)
bg = max(colors)[1]
print("panel bg color:", bg)

new_crops = {}
for name, box in NEW_BOXES.items():
    x0, y0, x1, y1 = box
    crop = atlas.crop((x0+4, y0+4, x1-3, y1-3))
    new_crops[name] = crop
    crop.save(os.path.join(CROPS_DIR, f"{name}.png"))

old_dir = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/senyu_crops"
cell_w, cell_h, label_h = 330, 250, 26
names = list(NEW_BOXES.keys())
sheet = Image.new("RGB", (cell_w*2, (cell_h+label_h)*len(names)), (255, 248, 242))
d = ImageDraw.Draw(sheet)
try:
    f = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 15)
except OSError:
    f = ImageFont.load_default()
for i, name in enumerate(names):
    old = Image.open(os.path.join(old_dir, f"{name}.png"))
    y = i*(cell_h+label_h)
    o = old.copy(); o.thumbnail((cell_w-10, cell_h-10))
    n = new_crops[name].copy(); n.thumbnail((cell_w-10, cell_h-10))
    sheet.paste(o, ((cell_w-o.width)//2, y+(cell_h-o.height)//2))
    sheet.paste(n, (cell_w+(cell_w-n.width)//2, y+(cell_h-n.height)//2))
    d.text((14, y+4), f"{name} | original", font=f, fill=(104,74,70))
    d.text((cell_w+14, y+4), f"{name} | likeness v1", font=f, fill=(104,74,70))
    d.line((cell_w-2, y, cell_w-2, y+cell_h+label_h), fill=(226,196,188), width=2)
sheet.save(OUT)
print("comparison saved:", OUT)
