from PIL import Image
import sys

PHOTO = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/senyu_identity_front.jpg"
PANEL = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/senyu_likeness_crops/neutral.png"
OUT = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/composite_neutral.png"

photo = Image.open(PHOTO).convert("RGB")
ph = 1024
pw = round(photo.width * ph / photo.height)
photo = photo.resize((pw, ph), Image.LANCZOS)
panel = Image.open(PANEL).convert("RGB")
canvas = Image.new("RGB", (2560, 1080), (250, 246, 238))
canvas.paste(photo, (100, 28))
canvas.paste(panel, (100 + pw + 40, 28))
canvas.save(OUT)
print("composite saved", OUT, canvas.size, "photo w:", pw, "panel at x:", 100 + pw + 40)
