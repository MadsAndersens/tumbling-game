#!/usr/bin/env python3
"""The clip's stick figure drawn over the real video frames it was made from:

    clipoverlay.py FRAMES_DIR TRACK.json TAKEOFF_FRAME CLIP.json OUT.jpg FRAME[,FRAME...]
                   [--land FRAME] [--fit trunk|size] [--half 210] [--zoom 1.6] [--cols 4] [--fps 25] [--right]

FRAMES_DIR     the video's frames as f_001.png, f_002.png ... (frame n is file n + 1, as everywhere in anim/)
TRACK.json     the tracker's points per frame; TAKEOFF_FRAME: the frame at which the feet leave the floor
--land FRAME   the frame at which the feet come down: times in the air are matched by the share of the flight
--fit trunk    (default) the figure is scaled, turned and shifted so that its hips and shoulders lie on the
               tracker's: legs, arms and head then show how far the clip's shape is from the athlete's. The
               turn that was needed is printed in each picture.
--fit size     only scaled and shifted (hips on hips), not turned: shows how far the clip's somersault is from
               the athlete's as well.
--right        the athlete travels to the right in the picture (default: to the left)

Yellow: the clip (head, shoulders, hips, knees, ankles, toes; shoulders, elbows, wrists). Cyan rings: the
tracker's shoulders, elbows, wrists, hips, knees, ankles and head. Where the rings sit off the body the tracker
is wrong there, not the clip: on fast, blurred legs its ankles lag, and it puts the knee on the kneecap."""
import sys, json, os, argparse
import numpy as np
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from tumble_body import Body, S

FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('frames'); ap.add_argument('track'); ap.add_argument('takeoff', type=float); ap.add_argument('clip'); ap.add_argument('out'); ap.add_argument('list')
    ap.add_argument('--land', type=float); ap.add_argument('--fit', choices=('trunk', 'size'), default='trunk')
    ap.add_argument('--half', type=int, default=210); ap.add_argument('--zoom', type=float, default=1.6); ap.add_argument('--cols', type=int, default=4)
    ap.add_argument('--fps', type=float, default=25.0); ap.add_argument('--right', action='store_true')
    a = ap.parse_args()
    b = Body(); trk = json.load(open(a.track)); clip = json.load(open(a.clip)); ev = clip['events']
    ct = np.array([fr['t'] for fr in clip['frames']]) - ev['takeoff']; Tc = ev['land'] - ev['takeoff']
    Tv = (a.land - a.takeoff) / a.fps if a.land else Tc
    font = ImageFont.truetype(FONT, 20) if os.path.exists(FONT) else ImageFont.load_default()
    sx = 1.0 if a.right else -1.0; cells = []
    for f in (int(x) for x in a.list.split(',')):
        tv = (f - a.takeoff) / a.fps; t = tv if tv <= 0 else tv * Tc / Tv if tv < Tv else Tc + tv - Tv
        fr = clip['frames'][int(np.argmin(abs(ct - t)))]
        R, o = b.fk(np.array(fr['p']), np.array(fr['q']), np.array(fr['a'])); m = lambda x, y: 0.5 * (o[S[x]] + o[S[y]])
        P = dict(sho=m('upperarm_l', 'upperarm_r'), hip=m('thigh_l', 'thigh_r'), kn=m('shank_l', 'shank_r'), ank=m('foot_l', 'foot_r'), elb=m('forearm_l', 'forearm_r'),
                 wri=m('hand_l', 'hand_r'), head=o[S['head']] + R[S['head']] @ b.comL[S['head']] * 2,
                 toe=0.5 * (b.contact(R, o, 'toe_l') + b.contact(R, o, 'toe_r')) if 'toe_l' in b.contacts else m('foot_l', 'foot_r'))
        c2 = {k: np.array([sx * v[0], -v[2]]) for k, v in P.items()}          # the clip travels along +x; up is -y in the picture
        p = np.array(trk[str(f)]['xy']); mm = lambda i, j: 0.5 * (p[i] + p[j]); vs, vh = mm(5, 6), mm(11, 12)
        u, w = c2['sho'] - c2['hip'], vs - vh
        if a.fit == 'trunk':
            s = np.linalg.norm(w) / np.linalg.norm(u); th = np.arctan2(w[1], w[0]) - np.arctan2(u[1], u[0])
        else:                                                             # size: the athlete's shoulder-hip-knee-ankle length against the clip's
            lv = np.linalg.norm(vs - vh) + np.linalg.norm(vh - mm(13, 14)) + np.linalg.norm(mm(13, 14) - mm(15, 16))
            lc = np.linalg.norm(u) + np.linalg.norm(c2['hip'] - c2['kn']) + np.linalg.norm(c2['kn'] - c2['ank'])
            s = lv / lc; th = 0.0
        Rm = np.array([[np.cos(th), -np.sin(th)], [np.sin(th), np.cos(th)]]); T = lambda v: s * Rm @ (v - c2['hip']) + vh
        im = Image.open(os.path.join(a.frames, 'f_%03d.png' % (f + 1))).convert('RGB'); cx, cy = 0.5 * (vs + vh); h = a.half; z = a.zoom
        x0, y0 = int(cx - h), int(cy - h); cell = Image.new('RGB', (2 * h, 2 * h))
        cell.paste(im.crop((max(0, x0), max(0, y0), min(im.size[0], x0 + 2 * h), min(im.size[1], y0 + 2 * h))), (max(0, -x0), max(0, -y0)))
        cell = cell.resize((int(2 * h * z), int(2 * h * z)), Image.LANCZOS); d = ImageDraw.Draw(cell); q = lambda v: tuple(((np.asarray(v) - (x0, y0)) * z).tolist())
        for chain in (('head', 'sho', 'hip', 'kn', 'ank', 'toe'), ('sho', 'elb', 'wri')):
            d.line([q(T(c2[k])) for k in chain], fill=(255, 235, 0), width=3)
        for i in (5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17):
            x, y = q(p[i]); d.ellipse((x - 4, y - 4, x + 4, y + 4), outline=(0, 255, 255), width=2)
        d.text((8, 6), '%+.2f s' % tv + (', turned %+.0f deg' % np.degrees(th) if a.fit == 'trunk' else ''), font=font, fill=(255, 255, 255))
        cells.append(cell)
    W = cells[0].size[0]; cols = min(a.cols, len(cells)); rows = (len(cells) + cols - 1) // cols
    sheet = Image.new('RGB', (cols * W, rows * W))
    for i, c in enumerate(cells):
        sheet.paste(c, ((i % cols) * W, (i // cols) * W))
    sheet.save(a.out, quality=88); print(sheet.size, a.out)


if __name__ == '__main__':
    main()
