"""Zoomed contact sheet of a tracked athlete. usage: zoomsheet.py dir track.json first last out.jpg [win] [cols] [scale] [step]"""
import cv2, json, sys, numpy as np
d, tr, a, b, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
win = int(sys.argv[6]) if len(sys.argv) > 6 else 420
cols = int(sys.argv[7]) if len(sys.argv) > 7 else 6
sc = float(sys.argv[8]) if len(sys.argv) > 8 else 0.75
step = int(sys.argv[9]) if len(sys.argv) > 9 else 1
T = json.load(open(tr))
tiles = []
for n in range(a, b + 1, step):
    im = cv2.imread('%s/f_%03d.png' % (d, n + 1))
    p = np.array(T[str(n)]['xy'])[5:17]
    c = ((p.max(0) + p.min(0)) / 2).astype(int)
    pad = cv2.copyMakeBorder(im, win, win, win, win, cv2.BORDER_CONSTANT)
    cr = pad[c[1] + win - win // 2:c[1] + win + win // 2, c[0] + win - win // 2:c[0] + win + win // 2]
    cr = cv2.resize(cr, None, fx=sc, fy=sc, interpolation=cv2.INTER_AREA if sc < 1 else cv2.INTER_CUBIC)
    cv2.putText(cr, 'n=%d t=%.2f' % (n, n / 25), (4, 16), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (0, 255, 255), 1, cv2.LINE_AA)
    tiles.append(cr)
while len(tiles) % cols:
    tiles.append(np.zeros_like(tiles[0]))
cv2.imwrite(out, np.vstack([np.hstack(tiles[i:i + cols]) for i in range(0, len(tiles), cols)]), [cv2.IMWRITE_JPEG_QUALITY, 88])
