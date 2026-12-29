#!/usr/bin/env python3
"""Enlarged film frames of a 2D track with a pixel grid, to read a joint by hand where the estimators lose it.

    python3 tools/armgrid.py FRAMES_DIR OUT_DIR [--track data/whip.json] [--frames 24,25,26] [--zoom 12]
                             [--half 60] [--up 22] [--points]
    python3 tools/armgrid.py --angle 455,338 450,292 446,267     # hip, shoulder, elbow in film pixels -> degrees

FRAMES_DIR holds the film frames f_001.png, f_002.png, ... (frame n of the track is f_<n+1>.png; the Worlds frames
are not in the repository). Each picture is the square of 2 * half film pixels around the tracked figure, moved `up`
pixels, enlarged `zoom` times, with a line every ten film pixels labelled in film pixels. --points draws what the
tracker found: shoulders red, elbows green, wrists blue, hips purple.

--angle gives the upper arm against the trunk as the builders use it (fit.py `sho`): the angle between
shoulder->elbow and shoulder->hip, 0 = arm down along the trunk, 180 = arm overhead in line with it.

What it was made for (whip.py ARMS_BY_HAND). In a whip's contact the arms swing up while the trunk comes upright,
and in the 25 pictures a second of the broadcast they are a blur above the head just then. Read from these
pictures (hip, shoulder, elbow in film pixels; the elbow is the middle of the blur, good to about 3 pixels):

    frame  after the touchdown   hip        shoulder     elbow          arm    SAM   RTMPose
    25     0.025 s               467,331    442,290      418,290        121    123   (lost)
    26     0.065 s               455,338    450,292      446,267        177    140   (lost)   elbow 443 to 449: 171 to 180
    27     0.105 s               443,327    470,292      476,268        156    139   158      the other arm (458,262): 121
    28     0.145 s               436,314    481,300      496,267        132    134   106
    38     0.015 s               462,331    432,293      406,302        109    102   110
    39     0.075 s               449,340    456,297      447,272        151    119   132      to the hand (447,248): 160
    40     0.095 s               446,333    466,296      457.5,273.5    131    114   133
    42     0.175 s               445,308    492,310      507,270        108    105   141
    52     0.045 s               513,333    489,292      465,292        120    -     -        third whip, not in the fit
    53     0.085 s               506,345    509.5,298    500.5,273      156    -     -        third whip, not in the fit

whip.py takes 168 for frame 26 (a little under the lowest reading: the blur hides how far forward the elbow is),
155 for frame 39 (between elbow and hand) and 131 for frame 40; the other frames stay as the estimators have them.

So the arms are level when the trunk leans 30 degrees forward, overhead when it is upright 0.04 s later, and stay
pointing up while the body goes on over backwards. SAM follows that except in the upright frames (26, 39, 40)."""
import sys, os, json, argparse
import numpy as np


def angle(hip, sho, elb):
    a = np.asarray(elb, float) - np.asarray(sho, float); b = np.asarray(hip, float) - np.asarray(sho, float)
    return float(np.degrees(np.arccos(np.clip(a @ b / (np.linalg.norm(a) * np.linalg.norm(b)), -1, 1))))


def picture(frames_dir, track, n, zoom=12, half=60, up=22, points=False):
    from PIL import Image, ImageDraw
    im = Image.open(os.path.join(frames_dir, 'f_%03d.png' % (n + 1))).convert('RGB')
    xy = np.array(track[str(n)]['xy']); sc = np.array(track[str(n)]['score'])
    good = xy[sc > 0.3] if (sc > 0.3).sum() > 6 else xy
    x0 = int(np.median(good[:, 0])) - half; y0 = int(np.median(good[:, 1])) - up - half
    side = 2 * half * zoom
    cr = im.crop((x0, y0, x0 + 2 * half, y0 + 2 * half)).resize((side, side), Image.BICUBIC)
    d = ImageDraw.Draw(cr)
    for g in range(0, 2 * half + 1, 10):
        gx = g + (10 - x0 % 10) % 10; gy = g + (10 - y0 % 10) % 10
        if gx <= 2 * half:
            d.line([(gx * zoom, 0), (gx * zoom, side)], fill=(90, 90, 90), width=1)
            d.text((gx * zoom + 2, side - 14), str(x0 + gx), fill=(255, 255, 0))
        if gy <= 2 * half:
            d.line([(0, gy * zoom), (side, gy * zoom)], fill=(90, 90, 90), width=1)
            d.text((2, gy * zoom + 2), str(y0 + gy), fill=(255, 255, 0))
    d.text((8, 22), 'frame %d' % n, fill=(0, 255, 0))
    if points:      # halpe26: 5/6 shoulders, 7/8 elbows, 9/10 wrists, 11/12 hips
        for i, c in ((5, (255, 0, 0)), (6, (255, 0, 0)), (7, (0, 255, 0)), (8, (0, 255, 0)), (9, (0, 200, 255)), (10, (0, 200, 255)),
                     (11, (255, 0, 255)), (12, (255, 0, 255))):
            px, py = (xy[i][0] - x0) * zoom, (xy[i][1] - y0) * zoom
            d.ellipse([px - 5, py - 5, px + 5, py + 5], outline=c, width=2)
    return cr


def main():
    if len(sys.argv) > 1 and sys.argv[1] == '--angle':
        p = [[float(v) for v in s.split(',')] for s in sys.argv[2:5]]
        print('%.0f deg' % angle(*p)); return
    ap = argparse.ArgumentParser()
    ap.add_argument('frames_dir'); ap.add_argument('out_dir')
    ap.add_argument('--track', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data', 'whip.json'))
    ap.add_argument('--frames', default='24,25,26,27,28,38,39,40,41,42,51,52,53,54')
    ap.add_argument('--zoom', type=int, default=12); ap.add_argument('--half', type=int, default=60); ap.add_argument('--up', type=int, default=22)
    ap.add_argument('--points', action='store_true')
    a = ap.parse_args()
    track = json.load(open(a.track)); os.makedirs(a.out_dir, exist_ok=True)
    for n in [int(v) for v in a.frames.split(',')]:
        f = os.path.join(a.out_dir, 'grid_%d.jpg' % n)
        picture(a.frames_dir, track, n, a.zoom, a.half, a.up, a.points).save(f, quality=92); print(f)


if __name__ == '__main__':
    main()
