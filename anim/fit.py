"""Sample tables from the two estimators and robust smooth fits (periodic Fourier fits for looping skills,
smoothing splines for one-shot skills)."""
import json
import numpy as np
from sag import sam_points, rtm_points, pitches, view_cos, wrap

D2R = np.pi / 180
# neutral-stance offsets of the model's spine/head directions against the hip->shoulder chord (rad), measured on
# upright standing frames; subtracted so that a straight upright body gives zero spine and neck angles
NEUTRAL = dict(pelvis=-15 * D2R, abdomen=1 * D2R, thorax=26 * D2R, head_sam=10 * D2R, head_rtm=10 * D2R)


def samples(clip, frames, sam, track, times, mirror=False, neutral=NEUTRAL):
    """Rows of side-view features per frame and source. Angles in rad.
    trunk: hip->shoulder chord pitch (wrapped); hipT: thigh flexion against the chord; knee; sho: upper arm
    flexion against the chord; elb; headT; pelT/abdT/thxT: spine segment pitches against the chord (SAM only);
    ank; cosyaw."""
    rows = []
    for n in frames:
        e = sam.get('%s:%d' % (clip, n))
        t = float(times[n])
        srcs = []
        cy = None
        if e:
            ps = sam_points(e, mirror)
            cy = view_cos(ps['_lat'])
            srcs.append(('sam', ps, None))
        if track is not None and str(n) in track:
            pr, w = rtm_points(track[str(n)]['xy'], track[str(n)]['score'], mirror)
            srcs.append(('rtm', pr, w))
        for name, p, w in srcs:
            a, ww = pitches(p, 1.0, w, sides=True)
            r = dict(n=n, t=t, src=name, cosyaw=cy, raw=a, w=ww)
            rows.append(r)
    return rows


def features(rows, cosyaw=None, neutral=NEUTRAL):
    """Turn raw pitches into joint-like features. cosyaw: function t -> cos(view yaw) (None = 1). The
    horizontal stretch is applied to every direction before the angles are taken."""
    out = []
    for r in rows:
        c = 1.0 if cosyaw is None else float(cosyaw(r['t']))
        a = {k: stretch(v, c, k.startswith('foot')) for k, v in r['raw'].items()}
        w = r['w']
        f = dict(n=r['n'], t=r['t'], src=r['src'])
        f['trunk'] = a['trunk']
        f['hipT'] = -wrap(a['thigh'] - a['trunk'])
        f['knee'] = wrap(a['shank'] - a['thigh'])
        f['sho'] = -wrap(a['uparm'] - a['trunk'], -1.5 * np.pi)
        f['elb'] = -wrap(a['forearm'] - a['uparm'])
        f['ank'] = wrap(a['foot'] - a['shank'])
        f['headT'] = wrap(a['head'] - a['trunk']) - neutral['head_' + r['src']]
        f['w'] = dict(trunk=w['trunk'], hipT=min(w['thigh'], w['trunk']), knee=min(w['shank'], w['thigh']),
                      sho=min(w['uparm'], w['trunk']), elb=min(w['forearm'], w['uparm']),
                      ank=min(w['foot'], w['shank']), headT=min(w['head'], w['trunk']))
        for s in 'lr':
            f['hipT_' + s] = -wrap(a['thigh_' + s] - a['trunk'])
            f['knee_' + s] = wrap(a['shank_' + s] - a['thigh_' + s])
            f['sho_' + s] = -wrap(a['uparm_' + s] - a['trunk'], -1.5 * np.pi)
            f['elb_' + s] = -wrap(a['forearm_' + s] - a['uparm_' + s])
        if 'pelvis' in a:
            f['pelT'] = wrap(a['pelvis'] - a['trunk']) - neutral['pelvis']
            f['abdT'] = wrap(a['abdomen'] - a['trunk']) - neutral['abdomen']
            f['thxT'] = wrap(a['thorax'] - a['trunk']) - neutral['thorax']
            f['wri'] = -wrap(a['hand'] - a['forearm'])
            for k in ('pelT', 'abdT', 'thxT', 'wri'):
                f['w'][k] = 1.0
        out.append(f)
    return out


def stretch(beta, c, foot=False):
    """Pitch of a direction after dividing its horizontal component by c."""
    if c >= 0.999:
        return beta
    if foot:
        return float(np.arctan2(np.sin(beta), np.cos(beta) / c))
    return float(np.arctan2(np.sin(beta) / c, np.cos(beta)))


def fourier(phi, K):
    phi = np.asarray(phi, float)
    cols = [np.ones_like(phi)]
    for k in range(1, K + 1):
        cols += [np.cos(2 * np.pi * k * phi), np.sin(2 * np.pi * k * phi)]
    return np.stack(cols, 1)


def irls(A, y, w, c=8 * D2R, iters=12, ridge=None):
    """Weighted least squares with Huber reweighting (c = residual scale in the units of y)."""
    w = np.asarray(w, float).copy()
    u = np.ones_like(w)
    x = None
    for _ in range(iters):
        W = w * u
        AtA = A.T @ (A * W[:, None])
        if ridge is not None:
            AtA = AtA + ridge
        x = np.linalg.solve(AtA + 1e-9 * np.eye(A.shape[1]), A.T @ (W * y))
        r = np.abs(A @ x - y)
        u = np.where(r <= c, 1.0, c / np.maximum(r, 1e-12))
    return x, u


def fit_periodic(phi, y, w, K=5, c=8 * D2R, smooth=1e-3):
    """Robust periodic fit. Returns coefficient vector; evaluate with fourier(phi, K) @ coef."""
    A = fourier(phi, K)
    ridge = np.zeros((2 * K + 1, 2 * K + 1))
    for k in range(1, K + 1):
        ridge[2 * k - 1, 2 * k - 1] = ridge[2 * k, 2 * k] = smooth * k ** 4
    ridge *= np.sum(w)
    x, u = irls(A, np.asarray(y, float), np.asarray(w, float), c, ridge=ridge)
    return x, u
