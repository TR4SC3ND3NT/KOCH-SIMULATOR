# contact_sheet.py <folder> <out.png> [cols]: labelled contact sheet of the PoseTest screenshots (Scripts/Unreal/anim/pose_loop.sh).
import sys, os
from PIL import Image, ImageDraw
folder, out = sys.argv[1], sys.argv[2]
cols = int(sys.argv[3]) if len(sys.argv) > 3 else 4
files = sorted(f for f in os.listdir(folder) if f.endswith(".png"))
tw = 480
ims = []
for f in files:
    im = Image.open(os.path.join(folder, f)).convert("RGB")
    im = im.resize((tw, int(im.height * tw / im.width)))
    ImageDraw.Draw(im).rectangle([0, 0, 200, 18], fill=(0, 0, 0))
    ImageDraw.Draw(im).text((4, 3), f[:-4], fill=(255, 255, 0))
    ims.append(im)
th = ims[0].height
rows = (len(ims) + cols - 1) // cols
sheet = Image.new("RGB", (cols * tw, rows * th))
for i, im in enumerate(ims):
    sheet.paste(im, ((i % cols) * tw, (i // cols) * th))
sheet.save(out)
print(len(ims), "shots", sheet.size)
