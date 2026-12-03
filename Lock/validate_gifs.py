from pathlib import Path
from PIL import Image, ImageChops
import numpy as np

ROOT = Path(r"C:/Users/m1332/Desktop/简历/cxy/3D-Character Modeling/senyu_likeness_gif_21")
names = ["neutral","happy","laugh","funny","sad","angry","cry","love","awkward","surprised",
         "shocked","thinking","wink","cool","relaxed","delicious","kiss","confident","sleepy","naughty","confused"]
ok = True
for name in names:
    p = ROOT / f"{name}.gif"
    im = Image.open(p)
    frames = []
    try:
        i = 0
        while True:
            im.seek(i)
            frames.append(im.convert("RGB"))
            i += 1
    except EOFError:
        pass
    n = len(frames)
    sizes = {f.size for f in frames}
    duration = im.info.get("duration")
    loop = im.info.get("loop")
    arrs = [np.asarray(f, dtype=int) for f in frames]
    diffs = [np.abs(arrs[i] - arrs[i-1]).mean() for i in range(1, n)]
    hashes = {f.tobytes() for f in frames}
    mean_d = float(np.mean(diffs)) if diffs else 0.0
    max_d = float(np.max(diffs)) if diffs else 0.0
    good = (n == 12 and sizes == {(128,128)} and len(hashes) >= 7 and mean_d > 0.25 and max_d > 0.7 and duration == 80 and loop == 0)
    ok = ok and good
    print(f"{name:10s} frames={n} size={sizes} duration={duration} loop={loop} unique={len(hashes)} mean={mean_d:.3f} max={max_d:.3f} {'OK' if good else 'FAIL'}")
print("ALL OK" if ok else "SOME FAILED")
