"""World-pixel trajectory (camera motion taken out) of the body's centre of mass proxy and the feet for a pass.
usage: traj.py name first last [fit_first fit_last]   -> prints table; fits a free-fall parabola over fit range"""
import json, sys, numpy as np
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from sag import H26
from measure import PASSES, W
SEGM = [('head', 17, 18, 0.0694, 0.5), ('trunk', 'sho', 'hip', 0.4346, 0.45), ('ual', 5, 7, 0.0271, 0.577), ('uar', 6, 8, 0.0271, 0.577),
        ('fal', 7, 9, 0.0223, 0.6), ('far', 8, 10, 0.0223, 0.6), ('thl', 11, 13, 0.1416, 0.41), ('thr', 12, 14, 0.1416, 0.41),
        ('shl', 13, 15, 0.0433, 0.446), ('shr', 14, 16, 0.0433, 0.446), ('ftl', 15, 20, 0.0137, 0.5), ('ftr', 16, 21, 0.0137, 0.5)]


def com2d(xy):
    pt = lambda k: (xy[5] + xy[6]) / 2 if k == 'sho' else (xy[11] + xy[12]) / 2 if k == 'hip' else xy[k]
    c = np.zeros(2); m = 0
    for _, a, b, w, f in SEGM:
        c += w * (pt(a) + f * (pt(b) - pt(a))); m += w
    return c / m


def world(name, a, b):
    clip, sf, tr = PASSES[name]
    T = json.load(open(W + tr)); P = json.load(open(W + 'twist/pan_%s.json' % name))
    H = {a: np.eye(3)}
    for n in range(a + 1, b + 1):
        A = np.vstack([P[str(n)]['A'], [0, 0, 1]])        # frame n-1 -> frame n
        H[n] = H[n - 1] @ np.linalg.inv(A)                 # frame n -> frame a
    rows = []
    for n in range(a, b + 1):
        if str(n) not in T: continue
        xy = np.array(T[str(n)]['xy']); xw = (np.c_[xy, np.ones(len(xy))] @ H[n].T)[:, :2]
        sc = np.hypot(H[n][0, 0], H[n][1, 0])
        rows.append(dict(n=n, t=n / 25.0, com=com2d(xw), hip=(xw[11] + xw[12]) / 2, sho=(xw[5] + xw[6]) / 2, ank=(xw[15] + xw[16]) / 2,
                         toe=xw[[20, 21, 22, 23]].mean(0), heel=xw[[24, 25]].mean(0), foot_low=xw[[20, 21, 22, 23, 24, 25], 1].max(), scale=sc,
                         leg=(np.linalg.norm(xw[11] - xw[13]) + np.linalg.norm(xw[13] - xw[15]) + np.linalg.norm(xw[12] - xw[14]) + np.linalg.norm(xw[14] - xw[16])) / 2,
                         torso=np.linalg.norm((xw[5] + xw[6]) / 2 - (xw[11] + xw[12]) / 2), inl=P.get(str(n), {}).get('inl', 0)))
    return rows


if __name__ == '__main__':
    name, a, b = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    rows = world(name, a, b)
    print('   n     t |  com x   com y |  ank x  ank y  toe y heel y | leg px torso px | pan scale inliers')
    for r in rows:
        print('%4d %5.2f | %6.0f %6.0f | %6.0f %6.0f %6.0f %6.0f | %5.0f %5.0f | %.3f %4d' % (r['n'], r['t'], *r['com'], *r['ank'], r['toe'][1], r['heel'][1], r['leg'], r['torso'], r['scale'], r['inl']))
    if len(sys.argv) > 5:
        f0, f1 = int(sys.argv[4]), int(sys.argv[5])
        m = [r for r in rows if f0 <= r['n'] <= f1]
        t = np.array([r['t'] for r in m]); y = np.array([r['com'][1] for r in m]); x = np.array([r['com'][0] for r in m])
        c = np.polyfit(t, y, 2); res = y - np.polyval(c, t)
        cx = np.polyfit(t, x, 1)
        gpx = 2 * c[0]
        print('free fall fit n=%d..%d: g = %.0f px/s2 -> %.1f px/m; residual rms %.1f px; vx = %.0f px/s = %.2f m/s' % (f0, f1, gpx, gpx / 9.81, np.sqrt(np.mean(res ** 2)), cx[0], cx[0] / (gpx / 9.81)))
        tp = -c[1] / (2 * c[0]); print('apex at t=%.3f, y=%.0f px; leg (hip-knee-ankle) median %.0f px = %.2f m, torso %.0f px = %.2f m' % (tp, np.polyval(c, tp), np.median([r['leg'] for r in m]), np.median([r['leg'] for r in m]) / (gpx / 9.81), np.median([r['torso'] for r in m]), np.median([r['torso'] for r in m]) / (gpx / 9.81)))
