from PIL import Image, ImageDraw

SRC = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/senyu_atlas_likeness_v1_1795139825531_f43d2962.png"
im = Image.open(SRC).convert("RGB")
d = ImageDraw.Draw(im)
cols = [(528, 815), (862, 1147), (1194, 1478)]
rows = [(10, 203), (258, 452), (505, 696), (750, 942)]
for (x0, x1) in cols:
    for (y0, y1) in rows:
        d.rectangle([x0, y0, x1, y1], outline=(255, 0, 0), width=3)
im.save(r"C:/Users/m1332/Desktop/xinyu/Lock/panel_box_check.png")
print("saved")
