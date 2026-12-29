#!/usr/bin/env python3
"""Overlay sheets: for each frame, crop | crop+RTMPose | crop+SAM k2.  usage: overlay.py clip first last out.jpg [samjson...]"""
import sys, json, glob, numpy as np, cv2
d, a, b, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
T = json.load(open(d + '.json'))
R = {}
for f in sys.argv[5:]:
    R.update({k: v for k, v in json.load(open(f)).items() if v})
ER = [(5, 7), (7, 9), (6, 8), (8, 10), (5, 6), (5, 11), (6, 12), (11, 12), (11, 13), (13, 15), (12, 14), (14, 16), (15, 20), (16, 21), (15, 24), (16, 25), (17, 18)]
ES = [(5, 7), (7, 62), (6, 8), (8, 41), (5, 6), (5, 9), (6, 10), (9, 10), (9, 11), (11, 13), (10, 12), (12, 14), (13, 15), (14, 18), (13, 17), (14, 20), (0, 69)]
LEFT_R = {5, 7, 9, 11, 13, 15}
LEFT_S = {5, 7, 62, 9, 11, 13, 15}
h, Z = 70, 5
tiles = []
for n in range(a, b + 1):
    r = T[str(n)]
    im = cv2.imread(f'{d}/f_{n + 1:03d}.png')
    x, y = map(int, r['c'])
    q = cv2.copyMakeBorder(im, h, h, h, h, cv2.BORDER_REPLICATE)
    x = max(0, min(x, im.shape[1] - 1)); y = max(0, min(y, im.shape[0] - 1))
    c0 = cv2.resize(q[y:y + 2 * h, x:x + 2 * h], (2 * h * Z, 2 * h * Z), interpolation=cv2.INTER_CUBIC)
    row = [c0.copy()]
    c1 = c0.copy()
    k = ((np.array(r['xy']) - [x - h, y - h]) * Z).astype(int)
    for i, j in ER:
        cv2.line(c1, tuple(map(int, k[i])), tuple(map(int, k[j])), (0, 255, 0) if (i in LEFT_R and j in LEFT_R | {20, 24}) else (0, 140, 255), 2, cv2.LINE_AA)
    cv2.putText(c1, 'RTM %.2f' % np.mean(r['score'][5:17]), (5, 20), 0, .6, (255, 255, 255), 2)
    row.append(c1)
    key = f'{d}:{n}'
    c2 = c0.copy()
    if key in R:
        k = ((np.array(R[key]['k2']) - [x - h, y - h]) * Z).astype(int)
        for i, j in ES:
            cv2.line(c2, tuple(map(int, k[i])), tuple(map(int, k[j])), (0, 255, 0) if (i in LEFT_S and j in LEFT_S | {17}) else (0, 140, 255), 2, cv2.LINE_AA)
        cv2.putText(c2, 'SAM %.2f%s' % (R[key]['err'], ' sw' if R[key]['swap'] else ''), (5, 20), 0, .6, (255, 255, 255), 2)
    row.append(c2)
    t = np.hstack(row)
    cv2.putText(t, str(n), (5, 2 * h * Z - 8), 0, .8, (255, 255, 0), 2)
    tiles.append(t)
cols = 2
while len(tiles) % cols: tiles.append(np.zeros_like(tiles[0]))
cv2.imwrite(out, np.vstack([np.hstack(tiles[i:i + cols]) for i in range(0, len(tiles), cols)]), [cv2.IMWRITE_JPEG_QUALITY, 88])
