from PIL import Image
import numpy as np

IN = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/composite_neutral.png"
OUT = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/composite_neutral_likeness_v1_1795141799116_7dd0897f.png"
PANEL_OUT = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/senyu_glasses_crops/neutral.png"
import os
os.makedirs(os.path.dirname(PANEL_OUT), exist_ok=True)

a = Image.open(IN).convert("RGB")
b = Image.open(OUT).convert("RGB")
print("sizes:", a.size, b.size)
if b.size != a.size:
    b = b.resize(a.size, Image.LANCZOS)
na, nb = np.asarray(a, dtype=int), np.asarray(b, dtype=int)
diff = np.abs(na - nb).mean(axis=(0, 2))
# photo region columns 100..831 should be ~identical
photo_diff = diff[100:831].mean()
panel_diff = diff[871:2407].mean()
print(f"photo region mean diff: {photo_diff:.3f} | panel region mean diff: {panel_diff:.3f}")
panel = b.crop((871, 28, 2407, 1052))
panel.save(PANEL_OUT)
print("panel saved:", PANEL_OUT, panel.size)
