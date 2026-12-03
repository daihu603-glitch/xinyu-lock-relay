from PIL import Image, ImageDraw, ImageFont
import os, glob

VIBE = r"C:/Users/m1332/Desktop/xinyu/Lock/vibe_images"
OUT = r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/_work/style_variants_sheet_v2.png"
styles = [("ghibli","1. Ghibli 吉卜力"),("shinkai","2. Shinkai 新海诚"),("healing","3. Healing 治愈插画"),
          ("pixar","4. Pixar 3D"),("chibi","5. Chibi Q版"),("paint","6. Paint 厚涂")]
try:
    f = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 20)
except OSError:
    f = ImageFont.load_default()
cw, ch, lh = 420, 560, 34
sheet = Image.new("RGB", (cw*2, (ch+lh)*3), (255,248,242))
d = ImageDraw.Draw(sheet)
for i,(key,label) in enumerate(styles):
    hits = glob.glob(os.path.join(VIBE, f"style_{key}_v2_*.png")) or glob.glob(os.path.join(VIBE, f"style_{key}_v1_*.png"))
    im = Image.open(hits[0]).convert("RGB"); im.thumbnail((cw-8, ch-8))
    x = (i%2)*cw; y = (i//2)*(ch+lh)
    sheet.paste(im, (x+(cw-im.width)//2, y+(ch-im.height)//2))
    d.text((x+12, y+4), label, font=f, fill=(104,74,70))
sheet.save(OUT)
print("saved", OUT)
