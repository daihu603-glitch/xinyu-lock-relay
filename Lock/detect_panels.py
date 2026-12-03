from PIL import Image, ImageDraw
import numpy as np

SRC = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/senyu_atlas_likeness_v1_1795139825531_f43d2962.png"
im = Image.open(SRC).convert("RGB")
a = np.asarray(im).astype(int)
H, W, _ = a.shape
lum = a.mean(axis=2)

# Right region only (x > 500) where the panel grid lives
right = lum[:, 500:]
# Panel borders are slightly darker gray lines on cream bg. Background cream ~ (250, 246, 235) lum ~245
# Border pixels: lum between 180 and 225 (grayish), long straight runs
borderish = (right > 170) & (right < 228)

col_runs = borderish.sum(axis=0)
row_runs = borderish.sum(axis=1)

def lines(runs, thresh):
    idx = np.where(runs > thresh)[0]
    groups = []
    if len(idx):
        start = idx[0]; prev = idx[0]
        for i in idx[1:]:
            if i - prev > 4:
                groups.append((start+prev)//2); start = i
            prev = i
        groups.append((start+prev)//2)
    return groups

vlines = lines(col_runs, 300)
hlines = lines(row_runs, 300)
print("vlines(x+500):", [v+500 for v in vlines])
print("hlines:", hlines)
