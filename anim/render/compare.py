#!/usr/bin/env python3
"""Side by side: real video frames next to one of our clips drawn on the game figure at the same instants.

    compare.py --frames DIR --track track.json --first N --last N --clip clip.json --ref N:T --out OUT [options]

    --frames DIR      real frames f_%03d.png (frame n is file index n + 1)
    --track FILE      2D track: {"n": {"xy": 26 Halpe points, "score": [...]}}; the crop follows its hips and shoulders
    --pan FILE        frame-to-frame camera motion from pan.py; gives the floor row and the zoom in every frame
    --times X         true frame times: whip | dbt | even | long=K (the 0.06 s step is frame i with i % 5 == K) |
                      a json list of seconds. The 2026 video has uneven steps (0.04 0.04 0.04 0.06 0.02) from ~205.4 s
    --first, --last   real frames to show
    --clip FILE       our clip (shared clip format)
    --ref N:T[,N:T..] real frame N is clip time T s; the other frames follow from the true frame times.
                      With several pairs (e.g. every landing of a row of whips, T = k * clip length) the clip is
                      set back in step at each of them; add --warp to stretch the time in between instead of jumping
    --loop            the clip repeats (whips): wrap clip time around, shifting by the clip's travel
    --pxm 93          real pixels per metre at the reference frame        --yaw 0, --pitch 6   figure camera (deg)
    --win 260x260     crop window in real pixels                           --up 3    upscale (Lanczos)
    --floor 0.88      floor row as a fraction of the window height         --sigma 0.08  smoothing of the follow (s)
    --ghost FILE      a second clip as a see-through figure                --repeat 3   repeats in the normal-speed film
    --cols 8          columns per band of the contact sheet                --vfollow    no floor estimate: centre on the trunk
    --overlay         third picture: the figure drawn see-through over the real frame (same floor row, both centred on the trunk)
    --spec FILE       json with any of the options above (command line wins)
Writes OUT.mp4 (normal speed, one picture per real frame at 25 fps), OUT_slow.mp4 (quarter speed, figure
every 0.01 s of clip time), OUT_sheet.jpg (contact sheet; OUT_sheet2.jpg ... when it gets long) and OUT.json.
"""
import json, os, subprocess, sys, tempfile, shutil
import numpy as np, cv2

HERE = os.path.dirname(os.path.abspath(__file__))
SH, HIP, ANK, FEET = [5, 6], [11, 12], [15, 16], [20, 21, 22, 23, 24, 25]      # Halpe26: shoulders, hips, ankles, toes + heels


def options():
    a, o = sys.argv[1:], {}
    i = 0
    while i < len(a):
        if not a[i].startswith('--'): sys.exit('unexpected argument ' + a[i])
        k = a[i][2:]
        if i + 1 < len(a) and not (a[i + 1].startswith('--') and not a[i + 1][2:3].isdigit()): o[k] = a[i + 1]; i += 2
        else: o[k] = True; i += 1
    if 'spec' in o: o = {**json.load(open(o['spec'])), **o}
    for k in ('frames', 'track', 'first', 'last', 'clip', 'ref', 'out'):
        if k not in o: sys.exit(__doc__)
    return o


def frame_times(spec, n):
    """True time of each frame (s, frame 0 = 0)."""
    if spec in (None, 'even'): return np.arange(n) * .04
    spec = str(spec)
    if spec in ('whip', 'dbt'): long = {'whip': 4, 'dbt': 0}[spec]
    elif spec.startswith('long='): long = int(spec.split('=')[1])
    elif os.path.isfile(spec): return np.array(json.load(open(spec)), float)[:n]
    else: sys.exit('--times: whip, dbt, even, long=K or a json file')
    st = [.06 if i % 5 == long else .02 if i % 5 == (long + 1) % 5 else .04 for i in range(1, n)]
    return np.r_[0, np.cumsum(st)]


def to_world(pan, n):
    """H[i]: frame i pixels -> pixels of frame 0 (camera pan and zoom taken out)."""
    H = [np.eye(3)]
    for i in range(1, n):
        H.append(H[-1] @ np.linalg.inv(np.vstack([pan[i - 1][3], [0, 0, 1]])) if pan is not None else np.eye(3))
    return H


def smooth(t, x, sigma, w=None):
    """Kernel-weighted straight-line fit around each time: a low pass that does not lag at the ends."""
    out = np.empty(len(t))
    w = np.ones(len(t)) if w is None else w
    for i in range(len(t)):
        k = w * np.exp(-.5 * ((t - t[i]) / sigma) ** 2)
        A = np.c_[np.ones(len(t)), t - t[i]] * k[:, None]
        out[i] = np.linalg.lstsq(A.T @ np.c_[np.ones(len(t)), t - t[i]], A.T @ x, rcond=None)[0][0]
    return out


def foot_track(Xw, sc, ankle_up):
    """Per frame: the ankle (world px) and the lowest trusted foot point (y down): toes and heels the
    tracker is sure of, otherwise the ankle moved down by its height above the sole."""
    n = len(Xw); low = np.empty(n); ank = np.empty((n, 2))
    for i in range(n):
        ank[i] = Xw[i, ANK].mean(0) if sc[i, ANK].min() > .3 else Xw[i, max(ANK, key=lambda k: sc[i, k])]
        ok = [k for k in FEET if sc[i, k] >= .4]
        low[i] = max(Xw[i, k, 1] for k in ok) if ok else ank[i, 1] + ankle_up
    return ank, low


def floor_line(ank, low, pxm, tol=5):
    """Floor height (world px, y down) as a function of world x.
    A rough floor is the line with the most frames on it and the fewest below it. The floor is then pinned
    at every stretch where the feet stand still close to that line (the pan-compensated track is not
    perfectly straight), and joined linearly in between."""
    n, xw = len(low), ank[:, 0]
    best, line = -1e9, np.array([0.0, low.max()])
    cands = [np.array([0.0, y]) for y in low]
    for i in range(n):
        for j in range(i + 1, n):
            if abs(xw[j] - xw[i]) > 1.3 * pxm:
                m = (low[j] - low[i]) / (xw[j] - xw[i])
                if abs(m) < .12: cands.append(np.array([m, low[i] - m * xw[i]]))
    for c in cands:
        r = low - np.polyval(c, xw)
        score = (np.abs(r) <= tol).sum() - 2 * (r > tol).sum()
        if score > best: best, line = score, c
    step = np.r_[0, np.hypot(*np.diff(ank, axis=0).T)]
    still = np.r_[step[1:], 1e9] <= .13 * pxm
    still |= np.r_[1e9, step[1:]] <= .13 * pxm
    on = still & (np.abs(low - np.polyval(line, xw)) <= .32 * pxm)
    knots, i = [], 0
    while i < n:
        if on[i]:
            j = i
            while j + 1 < n and (on[j + 1] or (j + 2 < n and on[j + 2])): j += 1
            use = np.arange(i, j + 1)[on[i:j + 1]]
            if len(use) >= 2: knots.append((float(np.median(xw[use])), float(np.median(low[use]))))
            i = j + 1
        else: i += 1
    if not knots: return (lambda x: np.polyval(line, x)), []
    kx, ky = np.array([k[0] for k in knots]), np.array([k[1] for k in knots])
    order = np.argsort(kx); kx, ky = kx[order], ky[order]

    def f(x):
        y = np.interp(x, kx, ky)
        y = np.where(x < kx[0], ky[0] + line[0] * (x - kx[0]), y)
        return np.where(x > kx[-1], ky[-1] + line[0] * (x - kx[-1]), y)
    return f, knots


def label(im, text, org=(10, 26)):
    cv2.putText(im, text, org, cv2.FONT_HERSHEY_SIMPLEX, .65, (0, 0, 0), 4, cv2.LINE_AA)
    cv2.putText(im, text, org, cv2.FONT_HERSHEY_SIMPLEX, .65, (255, 255, 255), 1, cv2.LINE_AA)


def encode(dirname, out, fps=25):
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-framerate', str(fps), '-i', os.path.join(dirname, 'c_%05d.jpg'),
                    '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-crf', '18', '-movflags', '+faststart', out], check=True)


def main():
    o = options()
    first, last = int(o['first']), int(o['last'])
    refs = sorted((int(a), float(b)) for a, b in (r.split(':') for r in str(o['ref']).split(',')))
    nref, tref = refs[0]
    pxm, up = float(o.get('pxm', 93)), float(o.get('up', 3))
    wc, hc = [int(v) for v in str(o.get('win', '260x260')).split('x')]
    ffrac, sigma = float(o.get('floor', .88)), float(o.get('sigma', .08))
    W, Hh = int(round(wc * up / 2)) * 2, int(round(hc * up / 2)) * 2
    track = json.load(open(o['track']))
    n = len(track)
    if not (0 <= first <= last < n and all(0 <= r[0] < n for r in refs)): sys.exit('frames outside the track (0..%d)' % (n - 1))
    xy = np.array([track[str(i)]['xy'] for i in range(n)], float)
    sc = np.array([track[str(i)]['score'] for i in range(n)], float)
    t = frame_times(o.get('times'), n)
    pan = json.load(open(o['pan'])) if o.get('pan') else None
    H = to_world(pan, n)
    scale = np.array([np.hypot(h[0, 0], h[1, 0]) for h in H])                 # frame px -> world px
    real_pxm = pxm * scale[nref] / scale                                        # px per metre in each frame
    Xw = np.array([(np.c_[xy[i], np.ones(26)] @ H[i].T)[:, :2] for i in range(n)])
    mid = (Xw[:, SH].mean(1) + Xw[:, HIP].mean(1)) / 2
    wgt = np.clip(sc[:, SH + HIP].min(1), .05, 1)
    cxw = smooth(t, mid[:, 0], sigma, wgt)
    info = {}
    if o.get('vfollow') or pan is None and not o.get('floor-y'):
        cyw = smooth(t, mid[:, 1], sigma, wgt); anchor, centred = .5, True       # no floor: trunk mid at half height
        info['floor'] = 'none (trunk centred)'
    else:
        if o.get('floor-y'): cyw = np.full(n, float(o['floor-y'])); knots = []
        else:
            wpxm = pxm * scale[nref]                                            # world px per metre
            ank, low = foot_track(Xw, sc, .08 * wpxm)
            f, knots = floor_line(ank, low, wpxm); cyw = f(cxw)
        anchor, centred = ffrac, False
        info['floor_knots_world_px'] = [[round(float(a), 1), round(float(b), 1)] for a, b in knots]

    # real crops: constant scale (zoom taken out), athlete centred, floor on a fixed row
    def crop(i):
        im = cv2.imread(os.path.join(o['frames'], 'f_%03d.png' % (i + 1)))
        if im is None: sys.exit('missing frame %d in %s' % (i, o['frames']))
        c = np.linalg.inv(H[i]) @ np.array([cxw[i], cyw[i], 1.0]); c = c[:2] / c[2]
        s = up * pxm / real_pxm[i]
        M = np.array([[s, 0, W / 2 - s * c[0]], [0, s, anchor * Hh - s * c[1]]])
        return cv2.warpAffine(im, M, (W, Hh), flags=cv2.INTER_LANCZOS4, borderMode=cv2.BORDER_CONSTANT, borderValue=(0, 0, 0))

    # video time -> clip time: in step at every reference frame
    rt, rc = np.array([t[r[0]] for r in refs]), np.array([r[1] for r in refs])

    def tmap(tv):
        k = int(np.clip(np.searchsorted(rt, tv + 1e-9) - 1, 0, len(refs) - 1))
        if o.get('warp') and len(refs) > 1 and rt[0] <= tv < rt[-1]:
            k = min(k, len(refs) - 2)
            return rc[k] + (tv - rt[k]) * (rc[k + 1] - rc[k]) / (rt[k + 1] - rt[k])
        return rc[k] + tv - rt[k]

    # figure: every 0.01 s over the shown span; the real frame times fall on that grid
    step = .01
    k0, k1 = int(round(t[first] / step)), int(round((t[last] + (.04 if last == n - 1 else t[last + 1] - t[last])) / step))
    tv_grid = [k * step for k in range(k0, k1)]
    grid = [round(float(tmap(tv)), 6) for tv in tv_grid]
    tclip = np.array([tmap(tv) for tv in t])
    tmp = tempfile.mkdtemp(prefix='cmp_')
    try:
        json.dump(grid, open(os.path.join(tmp, 'times.json'), 'w'))
        cmd = ['node', os.path.join(HERE, 'render_clip.mjs'), '--clip', o['clip'], '--out', os.path.join(tmp, 'fig'), '--times-file', os.path.join(tmp, 'times.json'),
               '--size', '%dx%d' % (W, Hh), '--pxm', str(pxm * up), '--yaw', str(o.get('yaw', 0)), '--pitch', str(o.get('pitch', 6)), '--follow', '--sigma', str(sigma)]
        cmd += ['--vfollow'] if centred else ['--floor-row', str(anchor * Hh)]
        if o.get('loop'): cmd += ['--loops', '1']
        if o.get('ghost'): cmd += ['--ghost', o['ghost']]
        if o.get('overlay'): cmd += ['--matte']
        if o.get('web'): cmd += ['--web', o['web']]
        subprocess.run(cmd, check=True)
        fig = lambda k: cv2.imread(os.path.join(tmp, 'fig', 'f_%04d.jpg' % k))
        clip = json.load(open(o['clip'])); dur = (len(clip['frames']) - 1) * clip['dt']
        gap = np.full((Hh, 6, 3), 30, np.uint8)

        def over(i, k):
            """The figure see-through on the real frame, with its outline."""
            m = cv2.imread(os.path.join(tmp, 'fig', 'm_%04d.png' % k), cv2.IMREAD_UNCHANGED)
            a = (m[:, :, 3:4].astype(np.float32) / 255) * .5
            im = (crop_cache[i] * (1 - a) + m[:, :, :3] * a).astype(np.uint8)
            edge = cv2.morphologyEx((m[:, :, 3] > 127).astype(np.uint8), cv2.MORPH_GRADIENT, np.ones((3, 3), np.uint8))
            im[edge > 0] = (0, 255, 255)
            return im

        def pair(i, k, tc):
            a, b = crop_cache[i].copy(), fig(k)
            label(a, 'real  n=%d' % i)
            note = '' if o.get('loop') or -1e-6 <= tc <= dur + 1e-6 else '  (outside the clip)'
            label(b, 'clip  t=%.2f s%s' % (tc, note))
            if not o.get('overlay'): return np.hstack([a, gap, b])
            c = over(i, k); label(c, 'clip over real')
            return np.hstack([a, gap, b, gap, c])

        crop_cache = {i: crop(i) for i in range(first, last + 1)}
        kof = {i: int(round(t[i] / step)) - k0 for i in range(first, last + 1)}
        # normal speed: one picture per real frame
        d1 = os.path.join(tmp, 'n'); os.makedirs(d1); c = 0
        for _ in range(int(o.get('repeat', 3))):
            for i in range(first, last + 1):
                cv2.imwrite(os.path.join(d1, 'c_%05d.jpg' % c), pair(i, kof[i], tclip[i]), [cv2.IMWRITE_JPEG_QUALITY, 93]); c += 1
        encode(d1, o['out'] + '.mp4')
        # quarter speed: the figure moves every 0.01 s while the real frame holds
        d2 = os.path.join(tmp, 's'); os.makedirs(d2)
        for k, tc in enumerate(grid):
            i = max(j for j in range(first, last + 1) if t[j] <= tv_grid[k] + 1e-6)
            cv2.imwrite(os.path.join(d2, 'c_%05d.jpg' % k), pair(i, k, tc), [cv2.IMWRITE_JPEG_QUALITY, 93])
        encode(d2, o['out'] + '_slow.mp4')
        # contact sheet
        cols = int(o.get('cols', 8)); cw = 1920 // cols; ch = int(round(cw * Hh / W))
        cells = []
        for i in range(first, last + 1):
            a = cv2.resize(crop_cache[i], (cw, ch), interpolation=cv2.INTER_AREA)
            b = cv2.resize(fig(kof[i]), (cw, ch), interpolation=cv2.INTER_AREA)
            parts = [a, b] + ([cv2.resize(over(i, kof[i]), (cw, ch), interpolation=cv2.INTER_AREA)] if o.get('overlay') else [])
            cell = np.vstack(parts); cv2.rectangle(cell, (0, 0), (cw - 1, len(parts) * ch - 1), (30, 30, 30), 1)
            cv2.putText(cell, 'n=%d  t=%.2f' % (i, tclip[i]), (6, 18), cv2.FONT_HERSHEY_SIMPLEX, .5, (0, 0, 0), 3, cv2.LINE_AA)
            cv2.putText(cell, 'n=%d  t=%.2f' % (i, tclip[i]), (6, 18), cv2.FONT_HERSHEY_SIMPLEX, .5, (255, 255, 255), 1, cv2.LINE_AA)
            cells.append(cell)
        bands = [cells[j:j + cols] for j in range(0, len(cells), cols)]
        per = max(1, 2000 // ((3 if o.get("overlay") else 2) * ch)); sheets = []
        for s in range(0, len(bands), per):
            rows = []
            for band in bands[s:s + per]:
                band = band + [np.full_like(cells[0], 30)] * (cols - len(band)); rows.append(np.hstack(band))
            name = o['out'] + ('_sheet.jpg' if s == 0 else '_sheet%d.jpg' % (s // per + 1))
            cv2.imwrite(name, np.vstack(rows), [cv2.IMWRITE_JPEG_QUALITY, 90]); sheets.append(name)
        info.update(frames=[first, last], clip=os.path.abspath(o['clip']), ref=[list(r) for r in refs], pxm=pxm, up=up, window=[wc, hc],
                    clip_time={str(i): round(float(tclip[i]), 4) for i in range(first, last + 1)},
                    real_pxm={str(i): round(float(real_pxm[i]), 2) for i in range(first, last + 1)}, sheets=sheets)
        json.dump(info, open(o['out'] + '.json', 'w'), indent=1)
        print('wrote', o['out'] + '.mp4,', o['out'] + '_slow.mp4,', ', '.join(sheets))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


main()
