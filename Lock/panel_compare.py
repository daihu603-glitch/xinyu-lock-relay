from PIL import Image, ImageDraw, ImageFont
import os, glob

VIBE = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images"
OLD = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/senyu_crops"
OUTDIR = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work"

panels = {}
for name in ["neutral","happy","excited","shy","coquettish","worried","sad","angry","surprised","sleepy","thinking"]:
    hits = glob.glob(os.path.join(VIBE, f"senyu_panel_{name}_v1_*.png"))
    assert hits, name
    panels[name] = hits[0]

try:
    f = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 16)
except OSError:
    f = ImageFont.load_default()

cw, ch, lh = 430, 330, 24
names = list(panels.keys())
for s in range(3):
    chunk = names[s*4:(s+1)*4]
    sheet = Image.new("RGB", (cw*2, (ch+lh)*len(chunk)), (255,248,242))
    d = ImageDraw.Draw(sheet)
    for i, name in enumerate(chunk):
        y = i*(ch+lh)
        o = Image.open(os.path.join(OLD, f"{name}.png")).copy(); o.thumbnail((cw-8, ch-8))
        n = Image.open(panels[name]).copy(); n.thumbnail((cw-8, ch-8))
        sheet.paste(o, ((cw-o.width)//2, y+(ch-o.height)//2))
        sheet.paste(n, (cw+(cw-n.width)//2, y+(ch-n.height)//2))
        d.text((10, y+3), f"{name} | original", font=f, fill=(104,74,70))
        d.text((cw+10, y+3), f"{name} | likeness", font=f, fill=(104,74,70))
        d.line((cw-1, y, cw-1, y+ch+lh), fill=(226,196,188), width=2)
    out = os.path.join(OUTDIR, f"panel_likeness_compare_{s+1}.png")
    sheet.save(out)
    print("saved", out)
