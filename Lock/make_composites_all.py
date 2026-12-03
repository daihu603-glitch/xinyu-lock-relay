from PIL import Image
import os

PHOTO = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/senyu_identity_front.jpg"
SRC = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/senyu_likeness_crops"
OUTD = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images"
photo = Image.open(PHOTO).convert("RGB")
ph = 1024
pw = round(photo.width * ph / photo.height)
photo_r = photo.resize((pw, ph), Image.LANCZOS)
for name in ["happy","excited","shy","coquettish","worried","sad","angry","surprised","sleepy","thinking"]:
    panel = Image.open(os.path.join(SRC, f"{name}.png")).convert("RGB")
    canvas = Image.new("RGB", (2560, 1080), (250, 246, 238))
    canvas.paste(photo_r, (100, 28))
    canvas.paste(panel, (100 + pw + 40, 28))
    out = os.path.join(OUTD, f"composite_{name}.png")
    canvas.save(out)
    print("saved", out)
