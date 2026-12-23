#!/usr/bin/env python3
"""How well one clip hands over to the next: joincheck.py a.json b.json [a.json b.json ...]
Compares the last frame of a with the first frame of b: joint angles, joint speeds (one-sided differences over
two steps on each side), pelvis pitch speed, speed of the centre of mass and the largest change of speed of any
segment origin (m/s). A clip that loops is checked against itself: joincheck.py whip.json whip.json."""
import sys, json
import numpy as np
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from tumble_body import Body, SEG
from clip import quat_pitch

D2R = np.pi / 180


def side(c, last, body):
    F = c['frames']; dt = c['dt']
    idx = [len(F) - 3, len(F) - 2, len(F) - 1] if last else [0, 1, 2]
    A = np.array([F[i]['a'] for i in idx], float)
    P = np.unwrap([quat_pitch(F[i]['q']) for i in idx])
    O, C = [], []
    for i in idx:
        R, o = body.fk(np.array(F[i]['p'], float), np.array(F[i]['q'], float), np.array(F[i]['a'], float))
        O.append(np.array(o)[:16]); C.append(body.com(R, o))
    O, C = np.array(O), np.array(C)
    d = (lambda x: (3 * x[2] - 4 * x[1] + x[0]) / (2 * dt)) if last else (lambda x: (-3 * x[0] + 4 * x[1] - x[2]) / (2 * dt))
    k = 2 if last else 0
    return dict(a=A[k], ra=d(A), pitch=P[k], rp=d(P), vo=d(O), vc=d(C), tw=F[idx[k]].get('tw', 0.0) or 0.0)


def check(pa, pb, body, quiet=False):
    a, b = json.load(open(pa)), json.load(open(pb))
    x, y = side(a, True, body), side(b, False, body)
    da = (x['a'] - y['a'] + np.pi) % (2 * np.pi) - np.pi
    dr = x['ra'] - y['ra']
    i, j = np.unravel_index(np.abs(dr).argmax(), dr.shape)
    dv = np.linalg.norm(x['vo'] - y['vo'], axis=1)
    res = dict(pose=float(np.abs(da).max() / D2R), rate=float(np.abs(dr).max() / D2R), rate_at='%s %s' % (SEG[i], 'flex abd rot'.split()[j]),
               pitch=float((((x['pitch'] - y['pitch']) + np.pi) % (2 * np.pi) - np.pi) / D2R), rp=(float(x['rp'] / D2R), float(y['rp'] / D2R)),
               vc=(x['vc'], y['vc']), limb=float(dv.max()), limb_at=SEG[int(dv.argmax())])
    if not quiet:
        nm = lambda p: p.split('/')[-1].replace('.json', '')
        print('%s -> %s' % (nm(pa), nm(pb)))
        print('   pose gap %.2f deg, pelvis pitch gap %.2f deg; joint speed gap max %.0f deg/s (%s)' % (res['pose'], res['pitch'], res['rate'], res['rate_at']))
        print('   pelvis pitch speed %.0f -> %.0f deg/s; COM speed (x, z) %s -> %s m/s; largest change of speed of a segment %.1f m/s (%s)' % (
            res['rp'][0], res['rp'][1], np.round(x['vc'][[0, 2]], 2), np.round(y['vc'][[0, 2]], 2), res['limb'], res['limb_at']))
    return res


if __name__ == '__main__':
    body = Body()
    for k in range(1, len(sys.argv) - 1, 2):
        check(sys.argv[k], sys.argv[k + 1], body)
