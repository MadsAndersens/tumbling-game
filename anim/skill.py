import os
"""Shared pieces for one-shot (non-looping) skill clips: robust smoothing curves over time, sample loading with the
view-yaw trend, arm placement by inverse kinematics (hands on the shins in a tuck), blending helpers."""
import json
import numpy as np
from scipy.interpolate import BSpline
from scipy.optimize import least_squares
from fit import samples, features, irls, D2R
from sag import load_sam
from clip import pelvis_quat
from tumble_body import S

from paths import DATA as W, OUT, ANIM, CLIPS      # W: the folder with the tracks and 3D results


def smooth(x):
    x = np.clip(x, 0, 1)
    return 3 * x ** 2 - 2 * x ** 3


class Curve:
    """Robust penalised cubic B-spline through weighted samples (t, y)."""

    def __init__(self, t, y, w, t0, t1, h=0.04, lam=0.5, c=8 * D2R):
        n = int(np.ceil((t1 - t0) / h))
        self.kn = t0 + h * np.arange(-3, n + 4)
        self.t0, self.t1 = t0, t0 + n * h
        t = np.asarray(t, float)
        m = (t >= self.t0) & (t <= self.t1)
        A = BSpline.design_matrix(t[m], self.kn, 3).toarray()
        nb = A.shape[1]
        D = np.diff(np.eye(nb), 2, axis=0)
        ridge = lam * np.sum(np.asarray(w)[m]) / nb * (D.T @ D)
        self.coef, self.u = irls(A, np.asarray(y, float)[m], np.asarray(w, float)[m], c, ridge=ridge)
        self.spl = BSpline(self.kn, self.coef, 3)

    def __call__(self, t):
        return self.spl(np.clip(t, self.t0, self.t1))


def unwrap_sources(F, key='trunk'):
    """Unwrap an angle per source over time and put both sources on the same branch."""
    out = np.zeros(len(F))
    for src in ('sam', 'rtm'):
        idx = [i for i, f in enumerate(F) if f['src'] == src]
        if idx:
            out[idx] = np.unwrap([F[i][key] for i in idx])
    samt = {f['n']: out[i] for i, f in enumerate(F) if f['src'] == 'sam'}
    for i, f in enumerate(F):
        if f['src'] == 'rtm' and f['n'] in samt:
            out[i] += 2 * np.pi * np.round((samt[f['n']] - out[i]) / (2 * np.pi))
    return out


def load_features(clip, frames, sam_files, track_file, times, mirror=False, yaw_deg=None, yaw_order=1):
    """Feature rows for a clip, with the horizontal stretch from a smooth view-yaw trend (or a fixed yaw)."""
    sam = load_sam(sam_files)
    T = json.load(open(track_file)) if track_file else None
    rows = samples(clip, frames, sam, T, times, mirror)
    if yaw_deg is None:
        ty = np.array([r['t'] for r in rows if r['src'] == 'sam'])
        yy = np.arccos(np.clip([r['cosyaw'] for r in rows if r['src'] == 'sam'], 0, 1))
        A = np.stack([ty ** k for k in range(yaw_order + 1)], 1)
        cf, _ = irls(A, yy, np.ones_like(ty), c=5 * D2R)
        cosyaw = lambda tt: np.cos(np.clip(sum(cf[k] * tt ** k for k in range(yaw_order + 1)), 0, 0.7))
        yaw = (ty, yy, cf)
    else:
        cosyaw = lambda tt: np.cos(yaw_deg * D2R)
        yaw = None
    return features(rows, cosyaw), yaw


def fit_curves(F, keys, t0, t1, h=0.04, lam=0.5, c=8 * D2R, per_key=None, drop=None):
    """One Curve per feature. `trunkU` = unwrapped trunk pitch. drop: {key: [(ta, tb, src or None), ...]} samples to ignore."""
    tt = np.array([f['t'] for f in F])
    src = np.array([f['src'] for f in F])
    tr = unwrap_sources(F)
    curves, data = {}, {}
    for k in keys:
        if k == 'trunkU':
            y = tr
            m = np.ones(len(F), bool)
            w = np.array([f['w']['trunk'] for f in F])
        else:
            m = np.array([k in f for f in F])
            y = np.array([f.get(k, 0.) for f in F])
            w = np.array([f['w'].get(k, 0.) if k in f else 0. for f in F])
        w = np.clip(w, 0.05, 1)
        for (ta, tb, s) in (drop or {}).get(k, []):
            m &= ~((tt >= ta) & (tt <= tb) & ((src == s) if s else True))
        kw = dict(h=h, lam=lam, c=c)
        kw.update((per_key or {}).get(k, {}))
        curves[k] = Curve(tt[m], y[m], w[m], t0, t1, **kw)
        data[k] = (tt[m], y[m], src[m])
    return curves, data


def plot_curves(curves, data, path, marks=(), cols=2):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    keys = list(curves)
    rows = int(np.ceil(len(keys) / cols))
    fig, ax = plt.subplots(rows, cols, figsize=(8 * cols, 3.4 * rows))
    ax = np.atleast_1d(ax).flat
    for i, k in enumerate(keys):
        t, y, s = data[k]
        ax[i].plot(t[s == 'sam'], np.degrees(y[s == 'sam']), 'o', ms=4, color='C0', label='3D model')
        ax[i].plot(t[s == 'rtm'], np.degrees(y[s == 'rtm']), 's', ms=4, mfc='none', color='C1', label='2D tracker')
        g = np.linspace(curves[k].t0, curves[k].t1, 400)
        ax[i].plot(g, np.degrees(curves[k](g)), 'k-')
        for m in marks:
            ax[i].axvline(m, color='gray', lw=0.8)
        ax[i].set_title(k)
        ax[i].grid(True)
    ax[0].legend()
    plt.tight_layout()
    plt.savefig(path, dpi=60)
    plt.close(fig)


def arm_to_point(body, a, target_fn, elbow_out=0.10, x0=None, w_elbow=0.3, w_reg=0.02, rot_pref=None):
    """Left-arm angles (shoulder flex, abd, rot, elbow flex) that put the left palm on target_fn(R, o) (a point in the
    pelvis frame, recomputed from the body pose), with the elbow `elbow_out` m outside the shoulder. The right arm
    mirrors the left. Returns the new a (copy) and the remaining distance (m)."""
    a = np.array(a, float).copy()
    q0 = pelvis_quat(0.0)
    iu, ie, ih = S['upperarm_l'], S['forearm_l'], S['hand_l']
    x0 = np.array([a[iu, 0], a[iu, 1], a[iu, 2], a[ie, 0]]) if x0 is None else np.asarray(x0, float)

    def put(x):
        b = a.copy()
        b[iu] = x[:3]
        b[ie, 0] = x[3]
        b[S['upperarm_r']] = x[:3]
        b[S['forearm_r'], 0] = x[3]
        return b

    def res(x):
        b = put(x)
        R, o = body.fk(np.zeros(3), q0, b)
        tgt = target_fn(R, o)
        palm = body.contact(R, o, 'palm_l')
        lat = R[0][:, 1]                      # pelvis left axis in world
        e_out = np.dot(o[ie] - o[iu], lat)
        r = list(palm - tgt) + [w_elbow * (e_out - elbow_out)] + list(w_reg * (x - x0))
        if rot_pref is not None:
            r.append(0.05 * (x[2] - rot_pref))
        return np.array(r)

    lo = np.array([-60, -10, -100, 0]) * D2R
    hi = np.array([200, 120, 100, 150]) * D2R
    s = least_squares(res, np.clip(x0, lo + 1e-3, hi - 1e-3), bounds=(lo, hi))
    b = put(s.x)
    R, o = body.fk(np.zeros(3), q0, b)
    return b, float(np.linalg.norm(body.contact(R, o, 'palm_l') - target_fn(R, o)))


def shin_point(body, s=0.20, out=0.055, front=0.03):
    """Target on the left shin: fraction s from knee to ankle, `out` m to the outside, `front` m to the front."""
    ik, ia = S['shank_l'], S['foot_l']

    def f(R, o):
        return o[ik] + s * (o[ia] - o[ik]) + out * R[ik][:, 1] + front * R[ik][:, 0]
    return f
