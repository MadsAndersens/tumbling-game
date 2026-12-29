"""Zoomed still sheet from a comparison film (real | figure per frame).
usage: pairsheet.py film.mp4 first last out.jpg [cols=4] [scale=0.5] [step=1]"""
import sys, subprocess, tempfile, glob, os
from PIL import Image, ImageDraw
film, a, b, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
cols = int(sys.argv[5]) if len(sys.argv) > 5 else 4
sc = float(sys.argv[6]) if len(sys.argv) > 6 else 0.5
step = int(sys.argv[7]) if len(sys.argv) > 7 else 1
tmp = tempfile.mkdtemp(prefix='ps_')
subprocess.run(['ffmpeg', '-v', 'error', '-i', film, '-vf', "select='between(n,%d,%d)'" % (a, b), '-vsync', '0', '-q:v', '2', tmp + '/f_%03d.jpg'], check=True)
fs = sorted(glob.glob(tmp + '/f_*.jpg'))[::step]
ims = [Image.open(f) for f in fs]
w, h = int(ims[0].width * sc), int(ims[0].height * sc)
rows = (len(ims) + cols - 1) // cols
S = Image.new('RGB', (cols * w, rows * h), 'white')
for i, im in enumerate(ims):
    im = im.resize((w, h), Image.LANCZOS)
    S.paste(im, ((i % cols) * w, (i // cols) * h))
S.save(out, quality=88)
print(out, S.size, len(ims))
