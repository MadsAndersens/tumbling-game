#!/usr/bin/env python3
"""A clip, and what the engine plays, against the 2D track of the video the clip was made from, in numbers:

    videocheck.py TRACK.json TAKEOFF_FRAME CLIP.json [--land FRAME] [--engine DUMP.json] [--fps 25]
                  [--from -0.10] [--to S] [--step 1] [--right]

TRACK.json     the tracker's points per video frame (data/laym.json, twm_p1..4.json, tuckm_r1..3.json; 26 points
               in Halpe order). TAKEOFF_FRAME: the frame at which the feet leave the floor (README, "Inputs").
--land FRAME   the frame at which the feet come down. With it, times in the air are matched by the share of the
               flight, for a clip or an engine flight that is longer or shorter than the filmed one (the punched
               tuck against the standing one). Without it the same time after takeoff is compared.
--engine       a frame dump of tools/twist_hold_test.cpp with REC_FROM set to the element, so that the dump
               starts at its touchdown.
--right        the athlete travels to the right in the picture (default: to the left).

Per video frame, for the video, the clip and the engine (side view, degrees):
  trunk   lean of the hips-to-shoulders line against the vertical, + toward the direction of travel: the somersault
  legs    the same for the ankles-to-hips line
  hip     bend between the thigh and the hips-to-shoulders line, + arched, - piked
  knee    bend of the knee, + flexed
and at the end the mean and the largest difference in the air.

What to expect (2026-12-23, published clips): trunk and legs within about 5 degrees of the video through the
flight, the engine within 1 to 2 degrees of the clip. The tracker puts the knee on the kneecap, so a straight leg
reads as 5 to 12 degrees of knee bend in the video, and its ankles lag on fast, blurred legs. To see how far a
limb really is off, lay the clip over the picture: tools/clipoverlay.py."""
import sys, json, os, argparse
import numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from tumble_body import Body, S

b = Body()
wrap = lambda a: (a + np.pi) % (2 * np.pi) - np.pi


def measures(sho, hip, kn, ank, ang):
    trunk, thigh, shank = ang(sho - hip), ang(hip - kn), ang(kn - ank)
    return [trunk, ang(hip - ank), wrap(trunk - thigh), wrap(thigh - shank)]


def model_series(path):
    """Rows (t, trunk, legs, hip, knee) of a clip or an engine dump, and its events."""
    d = json.load(open(path)); rows = []
    for fr in d['frames']:
        R, o = b.fk(np.array(fr['p']), np.array(fr['q']), np.array(fr['a'])); m = lambda x, y: 0.5 * (o[S[x]] + o[S[y]])
        rows.append([fr['t']] + measures(m('upperarm_l', 'upperarm_r'), m('thigh_l', 'thigh_r'), m('shank_l', 'shank_r'), m('foot_l', 'foot_r'),
                                         lambda v: np.arctan2(v[0], v[2])))
    return np.array(rows), d['events']


def video_series(path, f0, fps, right):
    tr = json.load(open(path)); rows = []; sg = 1.0 if right else -1.0
    for k in sorted(tr, key=int):
        p = np.array(tr[k]['xy']); m = lambda i, j: 0.5 * (p[i] + p[j])
        rows.append([(int(k) - f0) / fps] + measures(m(5, 6), m(11, 12), m(13, 14), m(15, 16), lambda v: np.arctan2(sg * v[0], -v[1])))
    return np.array(rows)


def unwrapped(s, t_takeoff):
    """The two leans as continuous angles, on the branch nearest 0 at the takeoff."""
    for k in (1, 2):
        s[:, k] = np.unwrap(s[:, k])
        s[:, k] -= 2 * np.pi * np.round(np.interp(t_takeoff, s[:, 0], s[:, k]) / (2 * np.pi))
    return s


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('track'); ap.add_argument('takeoff', type=float); ap.add_argument('clip')
    ap.add_argument('--land', type=float); ap.add_argument('--engine'); ap.add_argument('--fps', type=float, default=25.0)
    ap.add_argument('--from', dest='t0', type=float, default=-0.10); ap.add_argument('--to', dest='t1', type=float)
    ap.add_argument('--step', type=int, default=1); ap.add_argument('--right', action='store_true')
    a = ap.parse_args()
    v = unwrapped(video_series(a.track, a.takeoff, a.fps, a.right), 0.0)
    c, ev = model_series(a.clip); c = unwrapped(c, ev['takeoff']); Tc = ev['land'] - ev['takeoff']
    Tv = (a.land - a.takeoff) / a.fps if a.land else Tc
    e = None
    if a.engine:
        e, ee = model_series(a.engine); e = unwrapped(e, ee['takeoff']); Te = ee['land'] - ee['takeoff']

    def at(s, t_takeoff, T, tv):
        """The model's measures at the video time tv from takeoff (flight T against the video's Tv)."""
        t = tv if tv <= 0 else tv * T / Tv if tv < Tv else T + tv - Tv
        return np.array([np.interp(t_takeoff + t, s[:, 0], s[:, k]) for k in (1, 2, 3, 4)])

    cols = 'video  clip' + (' engine' if e is not None else '')
    print('flight: video %.3f s, clip %.3f s%s%s' % (Tv, Tc, ', engine %.3f s' % Te if e is not None else '',
                                                    '' if a.land else ' (no --land: the video counts as the clip\'s)'))
    print('    t     trunk %-22s legs %-22s hip %-22s knee %s' % (cols, cols, cols, cols))
    t1 = a.t1 if a.t1 is not None else Tv + 0.2; D = np.degrees; dif_c, dif_e = [], []
    for i, row in enumerate(v):
        tv = row[0]
        if tv < a.t0 - 1e-9 or tv > t1 + 1e-9:
            continue
        mc = at(c, ev['takeoff'], Tc, tv); me = at(e, ee['takeoff'], Te, tv) if e is not None else None
        if i % a.step == 0:
            line = '%+6.2f  ' % tv
            for k in range(4):
                line += '   %7.0f %5.0f' % (D(row[k + 1]), D(mc[k])) + (' %5.0f' % D(me[k]) if me is not None else '') + ' ' * 9
            print(line.rstrip())
        if 0.02 <= tv <= Tv - 0.02:
            dif_c.append(np.abs(D(wrap(mc - row[1:]))))
            if me is not None:
                dif_e.append(np.abs(D(wrap(me - mc))))
    names = ('trunk', 'legs', 'hip', 'knee')
    if dif_c:
        dc = np.array(dif_c)
        print('in the air, clip against video (mean / largest, deg): ' + ', '.join('%s %.0f / %.0f' % (n, dc[:, k].mean(), dc[:, k].max()) for k, n in enumerate(names)))
    if dif_e:
        de = np.array(dif_e)
        print('in the air, engine against clip (mean / largest, deg): ' + ', '.join('%s %.0f / %.0f' % (n, de[:, k].mean(), de[:, k].max()) for k, n in enumerate(names)))


if __name__ == '__main__':
    main()
