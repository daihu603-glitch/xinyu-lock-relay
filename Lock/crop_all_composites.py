from PIL import Image
import os, glob

VIBE = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images"
OUTD = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/senyu_glasses_crops"
os.makedirs(OUTD, exist_ok=True)
BOX = (871, 28, 2407, 1052)
names = ["neutral","happy","excited","shy","coquettish","worried","sad","angry","surprised","sleepy","thinking"]
for name in names:
    hits = glob.glob(os.path.join(VIBE, f"composite_{name}_likeness_v1_*.png"))
    assert hits, name
    im = Image.open(hits[0]).convert("RGB")
    if im.size != (2560, 1080):
        im = im.resize((2560, 1080), Image.LANCZOS)
    panel = im.crop(BOX)
    panel.save(os.path.join(OUTD, f"{name}.png"))
    print("cropped", name, panel.size)
