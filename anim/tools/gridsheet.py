"""Re-tile a long still sheet (clipsheet.py, joinsheet.py) so that it can be read on one screen:
    gridsheet.py in.jpg out.jpg rows cols [scale]
`rows` is the number of rows in the sheet (one per clip, square frames). The sheet is cut into blocks of `cols`
frames, the rows of a block stay together, the blocks are stacked."""
import sys
from PIL import Image
im = Image.open(sys.argv[1]); R = int(sys.argv[3]); cols = int(sys.argv[4]); s = im.height // R; n = im.width // s
blocks = (n + cols - 1) // cols
out = Image.new('RGB', (cols * s, blocks * (R * s + 6)), (255, 255, 255))
for b in range(blocks):
    w = min(cols, n - b * cols) * s
    out.paste(im.crop((b * cols * s, 0, b * cols * s + w, R * s)), (0, b * (R * s + 6)))
if len(sys.argv) > 5: out = out.resize((int(out.width * float(sys.argv[5])), int(out.height * float(sys.argv[5]))))
out.save(sys.argv[2], quality=85); print(out.size)
