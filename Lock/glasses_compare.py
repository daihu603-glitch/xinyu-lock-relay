from PIL import Image, ImageDraw, ImageFont
import os

SRC = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/senyu_glasses_crops"
PHOTO = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images/senyu_identity_front.jpg"
OUTDIR = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work"
names = ["neutral","happy","excited","shy","coquettish","worried","sad","angry","surprised","sleepy","thinking"]
try:
    f = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 16)
except OSError:
    f = ImageFont.load_default()
cw, ch, lh = 430, 330, 24
photo = Image.open(PHOTO).convert("RGB")
for s in range(3):
    chunk = names[s*4:(s+1)*4]
    sheet = Image.new("RGB", (cw*2, (ch+lh)*len(chunk)), (255,248,242))
    d = ImageDraw.Draw(sheet)
    for i, name in enumerate(chunk):
        y = i*(ch+lh)
        p = photo.copy(); p.thumbnail((cw-8, ch-8))
        n = Image.open(os.path.join(SRC, f"{name}.png")).copy(); n.thumbnail((cw-8, ch-8))
        sheet.paste(p, ((cw-p.width)//2, y+(ch-p.height)//2))
        sheet.paste(n, (cw+(cw-n.width)//2, y+(ch-n.height)//2))
        d.text((10, y+3), "ID photo (reference)", font=f, fill=(104,74,70))
        d.text((cw+10, y+3), f"{name} | glasses likeness", font=f, fill=(104,74,70))
        d.line((cw-1, y, cw-1, y+ch+lh), fill=(226,196,188), width=2)
    out = os.path.join(OUTDIR, f"glasses_likeness_compare_{s+1}.png")
    sheet.save(out)
    print("saved", out)
