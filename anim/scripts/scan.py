#!/usr/bin/env python3
"""Cheap athlete follower for scanning a pass: camera-motion-compensated frame differences.

usage: scan.py video start seconds name [scale]
Cuts frames, finds the moving athlete, writes sheets/<name>_<k>.jpg with zoomed crops of every frame
(label = seconds from the start of the video) and <name>_scan.json with the centre per frame.
"""
import sys, os, json, subprocess, glob
import numpy as np, cv2

video, start, dur, name = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
scale = float(sys.argv[5]) if len(sys.argv) > 5 else 1.0     # working scale of the frames (0.5 for the 1440p video)
cell = int(sys.argv[6]) if len(sys.argv) > 6 else 150        # crop size in working pixels
d = f'scan/{name}'
os.makedirs(d, exist_ok=True)
os.makedirs('sheets', exist_ok=True)
if not glob.glob(d + '/f_*.jpg'):
    vf = [] if scale == 1 else ['-vf', f'scale=iw*{scale}:ih*{scale}']
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-ss', str(start), '-i', video, '-t', str(dur), *vf, '-q:v', '2', d + '/f_%04d.jpg'], check=True)
r = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=r_frame_rate', '-of', 'csv=p=0', video], capture_output=True, text=True).stdout.strip()
a, b = r.strip().strip(',').split('/')
fps = float(a) / float(b.strip(','))
fs = sorted(glob.glob(d + '/f_*.jpg'))
prev = None
cs = []
c = None
for i, f in enumerate(fs):
    im = cv2.imread(f)
    g = cv2.cvtColor(im, cv2.COLOR_BGR2GRAY)
    H, W = g.shape
    if prev is not None:
        p0 = cv2.goodFeaturesToTrack(prev, 400, 0.01, 8)
        ok = False
        if p0 is not None and len(p0) > 20:
            p1, st, _ = cv2.calcOpticalFlowPyrLK(prev, g, p0, None, winSize=(21, 21), maxLevel=3)
            m = st.ravel() == 1
            if m.sum() > 12:
                A, inl = cv2.estimateAffinePartial2D(p0[m], p1[m], ransacReprojThreshold=2.0)
                ok = A is not None
        if ok:
            w = cv2.warpAffine(prev, A, (W, H), borderMode=cv2.BORDER_REPLICATE)
            df = cv2.absdiff(cv2.GaussianBlur(g, (5, 5), 0), cv2.GaussianBlur(w, (5, 5), 0))
            df[:int(.1 * H)] = 0                      # scoreboard strip
            _, th = cv2.threshold(df, 22, 255, cv2.THRESH_BINARY)
            th = cv2.morphologyEx(th, cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
            th = cv2.dilate(th, np.ones((9, 9), np.uint8))
            n, lab, stats, cen = cv2.connectedComponentsWithStats(th)
            best = None
            for k in range(1, n):
                ar = stats[k, cv2.CC_STAT_AREA]
                if ar < 60 * scale * scale * (4 if scale < 1 else 1):
                    continue
                # prefer big blobs near the last position (or the frame centre at the start)
                ref = c if c is not None else np.array([W / 2, H / 2])
                dist = np.linalg.norm(cen[k] - ref)
                sc = ar / (1 + (dist / (60 if c is not None else 200)) ** 2)
                if best is None or sc > best[0]:
                    best = (sc, cen[k])
            if best is not None:
                c = best[1] if c is None else .5 * c + .5 * best[1]
    cs.append(None if c is None else [float(c[0]), float(c[1])])
    prev = g
first = next(i for i, v in enumerate(cs) if v is not None)
for i in range(first):
    cs[i] = cs[first]
json.dump(dict(start=start, fps=fps, c=cs), open(f'scan/{name}_scan.json', 'w'))
# sheets
h = cell // 2
out = int(os.environ.get('OUT', 220))
tiles = []
for i, f in enumerate(fs):
    im = cv2.imread(f)
    x, y = map(int, cs[i])
    q = cv2.copyMakeBorder(im, h, h, h, h, cv2.BORDER_REPLICATE)
    x = max(0, min(x, im.shape[1] - 1))
    y = max(0, min(y, im.shape[0] - 1))
    t = cv2.resize(q[y:y + 2 * h, x:x + 2 * h], (out, out), interpolation=cv2.INTER_CUBIC)
    cv2.putText(t, '%.2f' % (start + i / fps), (4, 18), 0, .55, (0, 0, 0), 3, cv2.LINE_AA)
    cv2.putText(t, '%.2f' % (start + i / fps), (4, 18), 0, .55, (255, 255, 255), 1, cv2.LINE_AA)
    tiles.append(t)
step = int(os.environ.get('STEP', 1))
cols = int(os.environ.get('COLS', 9))
rows = int(os.environ.get('ROWS', 6))
tiles = tiles[::step]
per = cols * rows
for k in range(0, len(tiles), per):
    tt = tiles[k:k + per]
    while len(tt) % cols:
        tt.append(np.zeros_like(tiles[0]))
    cv2.imwrite(f'sheets/{name}_{k // per}.jpg', np.vstack([np.hstack(tt[j:j + cols]) for j in range(0, len(tt), cols)]), [cv2.IMWRITE_JPEG_QUALITY, 88])
print(name, len(fs), 'frames', fps, 'fps; sheets', (len(tiles) + per - 1) // per)
