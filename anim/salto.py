"""Straight back saltos from Mads's own videos: the plain layout (video f29b0cd5, 'laym' cut) and the layouts with
1/2, 1/1, 1 1/2 and 2/1 twist (video f3951872, 'twm' cut), same athlete, 25 fps real time.

Per video frame the 3D skeleton of the video-to-3D model gives the body's own shape (hips, knees, spine, each arm)
in the body frame, so it does not matter how far the athlete has turned. The twist angle per frame is the measured one
(twist/summary.py). One robust smooth curve per quantity over time -> joint angles on the engine skeleton -> root:
feet planted in the takeoff contact (the track gives), free-fall centre of mass and constant angular momentum in
flight (the sideways tilt that a twisting somersault needs comes out of that), landing on the mat.
Every clip starts in the first frame of double_back_tuck.json (the block that whip_to_salto lands in).

The bend of the body (arch or pike at the hips, the curve of the spine) is kept in the plane of the somersault while
the body twists inside it: measured in all four twisting passes, the arch of the lay-up stays where it is in space,
so in the body's own frame it is a side bend at a quarter twist and a pike at a half twist. The clip therefore
carries the bend as one signed angle per joint in that plane (- arch, + pike towards the side the chest faced at
takeoff) and turns it into flexion and side bend with the twist of each frame (conj)."""
import sys, json
import numpy as np
from paths import DATA as W, OUT, ANIM, CLIPS
sys.path.insert(0, ANIM + 'twist')
from fit import D2R
from clip import *
from skill import Curve, smooth, plot_curves
from tumble_body import S, G, Body, quat_mat, rot_x, SIGN
from pose3d import body3d, arm_solve, arm_dir, unit
from measure import PASSES
from summary import EV

TAU = 2 * np.pi
DT = 1 / 120
SAM_RNG = dict(layout=(80, 122), half=(57, 98), full=(240, 284), one_half=(408, 453), double=(570, 616))
SCAL = ['hipT', 'knee', 'pelT', 'abdT', 'thxT', 'headT', 'elb_l', 'elb_r', 'sho_twist', 'hipO', 'pelO', 'abdO', 'thxO']
VEC = ['ua_l', 'ua_r', 'fa_l', 'fa_r']


def twist_fn(name, T):
    """Measured twist (rad) as a function of the time from takeoff: the view-corrected twist of hips and shoulders,
    smoothed, never turning back, and exactly the target from the landing on."""
    target = EV[name][2] * D2R
    if target == 0:
        return lambda x: np.zeros(np.shape(x))
    Sm = json.load(open(W + 'twist/summary.json'))[name]['series']
    t, psi = np.array(Sm['t']), np.array(Sm['psi']) * D2R
    m = (t > -0.2) & (t < T + 0.25)
    c = Curve(t[m], psi[m], np.ones(m.sum()), -0.2, T + 0.25, h=0.05, lam=0.3, c=12 * D2R)
    g = np.linspace(-0.2, T + 0.25, 800)
    y = c(g)
    y = np.maximum.accumulate(np.maximum(y, 0))
    y = y + (target - y) * smooth((g - (T - 0.25)) / 0.25)
    y = np.where(g >= T, target, y)
    return lambda x: np.interp(x, g, y)


def measured(name):
    """Rows per video frame: tr = time from takeoff (s) and the body's shape (rad / unit vectors).
    hipT, pelT, abdT, thxT: bend in the plane of the somersault (thigh and spine pitches against the hip->shoulder
    chord; + = towards the side the chest faced before the twist). hipO, pelO, abdO, thxO: the same across that
    plane (+ = towards the side that was the athlete's left before the twist); it lies along the camera axis, so
    it is the weaker reading. hipB, hipL: the thighs in the body's own frame (forward, to the left).
    Arms and head: in the body's own frame."""
    clip, sf, tr = PASSES[name]
    Sm = json.load(open(W + sf))
    t0 = EV[name][0]
    psi_of = twist_fn(name, EV[name][1] - EV[name][0])
    rows = []
    for n in range(SAM_RNG[name][0], SAM_RNG[name][1] + 1):
        e = Sm.get('%s:%d' % (clip, n))
        if not e:
            continue
        b = body3d(e)
        r = dict(n=n, tr=n / 25.0 - t0, knee=0.5 * (b['knee_l'] + b['knee_r']))
        ps = float(psi_of(r['tr'])); r['psi'] = ps
        th = unit(b['th_l'] + b['th_r'])
        r['hipB'] = float(np.arctan2(th[0], -th[2])); r['hipL'] = float(np.arctan2(th[1], -th[2]))
        r['hipT'] = r['hipB'] * np.cos(ps) - r['hipL'] * np.sin(ps)
        r['hipO'] = r['hipB'] * np.sin(ps) + r['hipL'] * np.cos(ps)
        for k in ('pelT', 'abdT', 'thxT'):
            r[k + 'B'] = b[k]
            r[k] = b[k] * np.cos(ps) - b[k + '_side'] * np.sin(ps)
            r[k[:3] + 'O'] = b[k] * np.sin(ps) + b[k + '_side'] * np.cos(ps)
        for k in ('headT', 'elb_l', 'elb_r', 'sho_twist', 'ua_l', 'ua_r', 'fa_l', 'fa_r', 'hip_l', 'hip_r'):
            r[k] = b[k]
        rows.append(r)
    return rows


def rtm_hip(name):
    """The second estimator's hip bend in the image plane (2D keypoints): (tr, angle) per frame. The image plane is
    close to the plane of the somersault, so it counts as a second reading of hipT."""
    from contact_feats import feats
    out = [(f['tr'], f['hipT']) for f in feats(name) if f['src'].startswith('rtm') and f.get('hipT') is not None]
    return np.array(out) if out else np.zeros((0, 2))


def conj(i, th_p, psi, th_o=0.0):
    """Engine angles (flex, abd, rot) of joint i (a spine joint or a hip) for a body turned `psi` about its long
    axis, when the joint bends th_p in the plane of the somersault (the joint's own flexion sense: spine forward,
    thigh forward) and th_o across it (towards the side that was the athlete's left before the twist)."""
    sg = SIGN[i]
    M = rot_y(-th_p) @ rot_x(th_o) if i in (S['thigh_l'], S['thigh_r']) else rot_y(th_p) @ rot_x(-th_o)
    R = rot_z(-psi) @ M @ rot_z(psi)
    al = np.arctan2(R[0, 2], R[2, 2]); be = -np.arcsin(np.clip(R[1, 2], -1, 1)); ga = np.arctan2(R[1, 0], R[1, 1])
    return np.array([al / sg[0], be / sg[1] if sg[1] else 0.0, ga / sg[2] if sg[2] else 0.0])


def soft_clip(x, lo, hi, knee=0.6):
    """x unchanged within knee*limit, then bending smoothly into the limit (lo < 0 < hi)."""
    x = np.asarray(x, float)
    def one(v, L):
        a = knee * L
        return np.where(v <= a, v, a + (L - a) * np.tanh((v - a) / (L - a)))
    return np.where(x >= 0, one(x, hi), -one(-x, -lo))


def fit(rows, t0, t1, h=0.05, lam=0.3, per_key=None, extra=None):
    """One robust smooth curve per scalar and per vector component. Returns {key: function of tr}."""
    t = np.array([r['tr'] for r in rows]); w = np.ones(len(t))
    out, data = {}, {}
    for k in SCAL:
        kw = dict(h=h, lam=lam); kw.update((per_key or {}).get(k, {}))
        y = np.array([r[k] for r in rows]); tt = t; ww = w; src = np.array(['sam'] * len(t))
        if extra and k in extra and len(extra[k]):
            tt = np.r_[t, extra[k][:, 0]]; y = np.r_[y, extra[k][:, 1]]; ww = np.ones(len(tt)); src = np.r_[src, np.array(['rtm'] * len(extra[k]))]
            o = np.argsort(tt); tt, y, ww, src = tt[o], y[o], ww[o], src[o]
        out[k] = Curve(tt, y, ww, t0, t1, **kw); data[k] = (tt, y, src)
    for k in VEC:
        kw = dict(h=h, lam=lam, c=0.15); kw.update((per_key or {}).get(k, {}))
        cs = [Curve(t, np.array([r[k][i] for r in rows]), w, t0, t1, **kw) for i in range(3)]
        out[k] = (lambda cs_: (lambda x: np.stack([c(x) for c in cs_], -1)))(cs)
        for i, c in enumerate(cs):
            out['%s.%s' % (k, 'xyz'[i])] = c; data['%s.%s' % (k, 'xyz'[i])] = (t, np.array([r[k][i] for r in rows]), np.array(['sam'] * len(t)))
    return out, data


# ---------------------------------------------------------------------------------------------- builder
DBT = json.load(open(CLIPS + 'double_back_tuck.json'))
WHIP = json.load(open(CLIPS + 'whip.json'))
APPROACH = dict(whip=WHIP, link=json.load(open(CLIPS + 'whip_to_salto.json')))        # clips whose last part is the way down into those two poses
NC = 12                      # contact frames, as the double back's block
TC_M = 0.11                  # measured contact of these takeoffs (feet land from the flic -> feet leave), s
NT = 40                      # frames after the landing


def root_quat(pitch, tilt=0.0, tw=0.0):
    """Backward somersault (pitch falls) with the long axis tilted sideways by `tilt` and turned `tw` about itself
    (positive = to the athlete's own left). Same convention as anim/big/bigskill.py."""
    return mat_quat(rot_z(np.pi) @ rot_y(pitch) @ rot_x(tilt) @ rot_z(tw))


def solve_rotation(body, A, p0, p1, tw, dt=DT, iters=6, fade_t=0.12):
    """Pitch and sideways tilt per frame of a flight with joint angles A[0..n] and twist tw[0..n] (rad) so that the
    angular momentum about the centre of mass stays constant and across the track, from pitch p0 to p1. The tilt is
    what lets a somersaulting body twist: momentum along the body axis = L sin(tilt). (After bigskill.solve_rotation.)"""
    n = len(A) - 1
    z3 = np.zeros(3)
    tilt = np.zeros(n + 1)
    pitch = np.linspace(p0, p1, n + 1)
    k_ = np.arange(n + 1)
    fade = smooth(k_ * dt / fade_t) * smooth((n - k_) * dt / fade_t)
    L = 50.; off = np.zeros(n)
    for it in range(iters if np.ptp(tw) > 1e-6 else 2):
        c = np.zeros(n); k = np.zeros(n)
        e = 0.02
        for j in range(n):
            f0 = body.fk(z3, root_quat(pitch[j], tilt[j], tw[j]), A[j])
            c[j] = body.ang_momentum(f0, body.fk(z3, root_quat(pitch[j], tilt[j + 1], tw[j + 1]), A[j + 1]), dt)[1]
            k[j] = (body.ang_momentum(f0, body.fk(z3, root_quat(pitch[j] - e, tilt[j + 1], tw[j + 1]), A[j + 1]), dt)[1] - c[j]) / -e
        L = ((p1 - p0) + np.sum(c / k)) / np.sum(1 / k)
        pitch = np.r_[p0, p0 + np.cumsum((L - c) / k)]
        lz = np.zeros(n)
        for j in range(n):
            q0 = root_quat(pitch[j], tilt[j], tw[j]); q1 = root_quat(pitch[j + 1], tilt[j + 1], tw[j + 1])
            H = body.ang_momentum(body.fk(z3, q0, A[j]), body.fk(z3, q1, A[j + 1]), dt)
            lz[j] = H @ quat_mat(q0)[:, 2]; off[j] = np.hypot(H[0], H[2])
        s = np.clip(lz / L, -.35, .35)
        s = np.r_[s[0], .5 * (s[1:] + s[:-1]), s[-1]]
        g = np.exp(-.5 * (np.arange(-18, 19) / 6.) ** 2); g /= g.sum()
        s = np.convolve(np.pad(s, 18, mode='edge'), g, 'valid')
        tilt = .4 * tilt + .6 * np.arcsin(s) * fade
    return pitch, tilt, L, off


def heel_raise(B, a, q, s):
    R, o = B.body.fk(np.zeros(3), q, a)
    h, b = B.body.contact(R, o, 'heel_' + s), B.body.contact(R, o, 'ball_' + s)
    return np.arctan2(h[2] - b[2], np.hypot(b[0] - h[0], b[1] - h[1]))


def level_ankles(B, a, q, target, lim=(-35, 58)):
    """Set both ankle angles of a (in place) so that the soles are raised `target` rad at the heel for root q."""
    for s in 'lr':
        i = S['foot_' + s]

        def f(x):
            a[i, 0] = x
            return heel_raise(B, a, q, s) - target
        x0 = float(a[i, 0]); f0 = f(x0)
        x1 = x0 + 0.05; f1 = f(x1)
        for _ in range(8):
            if abs(f1) < 1e-5 or abs(f1 - f0) < 1e-10:
                break
            x2 = float(np.clip(x1 - f1 * (x1 - x0) / (f1 - f0), lim[0] * D2R, lim[1] * D2R))
            x0, f0 = x1, f1
            x1 = x2; f1 = f(x1)
        a[i, 0] = x1


def gauss(x, n=4):
    g = np.exp(-.5 * (np.arange(-3 * n, 3 * n + 1) / float(n)) ** 2); g /= g.sum()
    return np.convolve(np.pad(x, 3 * n, mode='edge'), g, 'valid')


def twist_curve(name, tr, T, nc=NC, k0=0.5, catch=0.30, nt=NT, early=0.0):
    """Twist (rad) at the clip instants tr (s from takeoff). In the air it is the measured one. The athlete in the
    video lands the flic already turned 15-25 deg and leaves the floor turned 32-52 deg; a clip starts square in
    the block pose, so it carries the share k0 of the measured twist at takeoff, begins to turn only after the
    first fifth of the contact, and has caught up with the measured twist `catch` s into the flight."""
    if EV[name][2] == 0:
        return np.zeros(len(tr))
    psi = twist_fn(name, T - early)(tr)                     # early: the twist is complete that long before the landing
    kap = np.where(tr >= 0, k0 + (1 - k0) * smooth(tr / catch), k0 * smooth((tr + 0.8 * TC_M) / (0.8 * TC_M)))
    y = psi * kap
    n0 = len(y) - nt
    y[:n0] = gauss(y[:n0], 2)                               # one pass over contact and flight: no kink at the takeoff
    j = np.arange(len(y))
    y = y * smooth((j - 1) / 3.0)                           # frames 0 and 1 are the block pose's own
    return y


def arm_events(name, T):
    """Arm timing after takeoff (s): first arm leaves overhead, arms in, arms start to open."""
    R = [r for r in measured(name)]
    t = np.array([r['tr'] for r in R])
    el = lambda k: np.array([np.arccos(np.clip(r[k][2], -1, 1)) for r in R]) / D2R            # from overhead
    hi, lo = np.maximum(el('ua_l'), el('ua_r')), np.minimum(el('ua_l'), el('ua_r'))
    g = np.linspace(0, T, 200)
    c_hi = Curve(t, hi * D2R, np.ones(len(t)), -0.1, T + 0.1, h=0.06, lam=0.5, c=15 * D2R)(g) / D2R
    c_lo = Curve(t, lo * D2R, np.ones(len(t)), -0.1, T + 0.1, h=0.06, lam=0.5, c=15 * D2R)(g) / D2R
    first = g[np.argmax(c_hi > 45)] if (c_hi > 45).any() else 0.15
    ip = int(np.argmax(c_lo)); top = c_lo[ip]
    done = g[np.argmax(c_lo > top - 20)]
    aft = np.where((g > g[ip]) & (c_lo < top - 20))[0]
    openi = g[aft[0]] if len(aft) else T - 0.3
    return float(first), float(done), float(openi), float(top)


def trunk_curve(name, t0, t1):
    """Pitch of the hip->shoulder chord in the plane of travel (rad, unwrapped, falls in a backward somersault),
    from both estimators' image positions; it does not depend on how far the body has twisted."""
    from contact_feats import feats
    from skill import fit_curves
    F = feats(name)
    for f in F:
        f['t'] = f['tr']
    cu, _ = fit_curves(F, ['trunkU'], t0, t1, h=0.04, lam=0.5)
    return cu['trunkU']


def chord_pitch(body, p, q, a):
    R, o = body.fk(np.asarray(p, float), q, a)
    d = 0.5 * (o[S['upperarm_l']] + o[S['upperarm_r']]) - 0.5 * (o[S['thigh_l']] + o[S['thigh_r']])
    return np.arctan2(-d[0], d[2])


def build(name, out=None, clipname=None, vx=2.5, v_in=(6.3, -1.7), sym_arms=False, pointed=48, verbose=True,
          land_pitch=None, hip_lim=(-32, 30), tail_blend=0.25, arm_lam=0.3, body_lam=1.0, roll=(0.5, 36.0), to_shift=0.0, out_gain=0.75, knee_air=0.0, k0=0.5, end='stand', join=0.36, tw_early=0.10, join_arm=0.20, speed=1.0, land_like=None, land_blend=0.20, feet_ahead=None):
    """Clip for one pass. sym_arms: both arms follow the mean of left and right (plain layout).
    land_pitch: chord pitch at the landing (deg, world) in place of the measured one.
    end: 'stand' (the landing and the frames after it), 'link' (the clip ends at the touchdown, in the first frame of
    double_back_tuck: the block for the next salto) or 'whip' (ends in the first frame of whip.json). For the last two
    the last `join` s of the flight (`join_arm` s for the arms, which stay stretched out longer) go over into the way
    a whip comes down into that pose (the end of whip.json or of whip_to_salto.json: the snap-down as traced from
    real whips), and the twist is complete tw_early s before the touchdown.
    speed: the flight lasts speed * the measured time and everything in it happens that much sooner (an exit needs
    less somersault than the standing landing: with speed < 1 it keeps the measured rotation and comes down earlier).
    land_like: a standing clip (file) whose touchdown this one takes over: the lean and the bend of legs, hips, spine and
    head of its landing frame, entered over the last land_blend s of the flight; the arms stay this skill's own.
    (The passes in the video come down on a soft mat, some of them nearly upright with the feet under the body; on a
    floor that landing would not hold. The plain layout's landing, feet 0.4 m ahead, is the one to copy.)
    feet_ahead: for a standing landing that keeps this skill's own pose (the forward-facing landings of the 1/2 and the
    1 1/2 twist): the lean at the touchdown is chosen so that the balls of the feet are that far (m) ahead of the centre
    of mass along the track, as in the layout's landing."""
    nt = NT if end == 'stand' else 0
    tgt = None if end == 'stand' else (DBT if end == 'link' else WHIP)['frames']
    B = Builder(); body = B.body
    T = EV[name][1] - EV[name][0]
    target = EV[name][2] * D2R
    sgn = float(np.round(np.cos(target)))                    # -1: lands facing the direction of travel
    NF = int(round(speed * T / DT)); N0 = NC + NF; N = N0 + nt
    jj = np.arange(N + 1)
    # contact: real time at the takeoff, a little compressed at the touchdown (0.11 s measured, 0.10 s in the block)
    rem = (NC - np.minimum(jj, NC)) * DT
    kq = (TC_M - NC * DT) / (NC * DT) ** 2
    tr = np.where(jj <= NC, to_shift - rem - kq * rem ** 2, to_shift + np.minimum(jj - NC, NF) * (T - to_shift) / NF)
    rows = measured(name)
    pk = {k: dict(lam=body_lam, h=0.06) for k in ('hipT', 'pelT', 'abdT', 'thxT', 'headT', 'pelO', 'abdO', 'thxO')}
    pk['hipO'] = dict(lam=0.4 * body_lam, h=0.05)      # in a fast twist this one swings with the twist
    cu, data = fit(rows, -0.16, T + 0.08, lam=arm_lam, per_key=pk, extra=dict(hipT=rtm_hip(name)))
    trunk = trunk_curve(name, -0.16, T + 0.2)
    tw = twist_curve(name, tr, T, k0=k0, nt=nt, early=tw_early if tgt else 0.0)
    # ---- joint angles from the curves
    fl = smooth(tr / 0.06) * (1 - smooth((tr - (T - 0.10)) / 0.10))          # 1 in the middle of the flight
    knee = debend(cu['knee'](tr), 12 * D2R, 50 * D2R)
    k_land = 10 * D2R
    knee = np.where(tr <= 0, knee, (1 - fl) * np.where(tr < 0.5 * T, knee, k_land) + fl * knee_air * knee)        # legs in the air: straight (0) or as read
    hip = cu['hipT'](tr)                               # bend in the plane of the somersault (- arch, + pike)
    wgt = smooth(tr / 0.10) * (1 - smooth((tr - (T - 0.15)) / 0.10))
    hip = (1 - wgt) * hip + wgt * soft_clip(hip, hip_lim[0] * D2R, hip_lim[1] * D2R)
    elb = {s: debend(cu['elb_' + s](tr), 15 * D2R, 60 * D2R) for s in 'lr'}
    mir = np.array([1, -1, 1.0])
    # the bend across the plane of the somersault: only in the air, and a little less than read (the reading lies in depth)
    ow = (0.0 if sym_arms else out_gain) * smooth(tr / 0.08) * (1 - smooth((tr - (T - 0.14)) / 0.10))
    A = np.zeros((N + 1, 16, 3)); REL = np.zeros(N + 1)
    for j in range(N0 + 1):
        t = tr[j]; ps = tw[j]
        hT = float(cu['headT'](t))
        f = dict(trunk=0.0, hipT=hip[j], knee=knee[j], sho=0.0, elb=0.0, headT=hT, pelT=float(cu['pelT'](t)),
                 abdT=float(cu['abdT'](t)), thxT=float(cu['thxT'](t)), ank=0.0, wri=0.0)
        a, rel = sagittal_pose(f, hip_abd=0.0)           # the pose as if untwisted: the bend in the plane of the somersault
        fo = dict(f, hipT=float(cu['hipO'](t)) * ow[j], pelT=float(cu['pelO'](t)) * ow[j], abdT=float(cu['abdO'](t)) * ow[j],
                  thxT=float(cu['thxO'](t)) * ow[j], knee=0.0, headT=0.0)
        ao, _ = sagittal_pose(fo, hip_abd=0.0)           # ... and the bend across that plane
        off, offo = a[S['upperarm_l'], 0], ao[S['upperarm_l'], 0]        # thorax pitch against the chord, in and across the plane
        for nm in ('abdomen', 'thorax', 'thigh_l', 'thigh_r'):
            a[S[nm]] = conj(S[nm], a[S[nm], 0], ps, ao[S[nm], 0])       # ... as the twisted body's own flexion and side bend
        a[S['thigh_l'], 1] += -0.04; a[S['thigh_r'], 1] += -0.04
        Rtc = rot_z(-ps) @ rot_y(off) @ rot_x(-offo) @ rot_z(ps)        # thorax in the (twisted) chord frame
        dh = Rtc.T @ np.array([np.sin(hT), 0.0, np.cos(hT)])       # the head keeps its own pitch against the chord
        a[S['head']] = [np.arctan2(dh[0], dh[2]), np.arcsin(np.clip(dh[1], -1, 1)), 0.0]
        ua = {s: unit(cu['ua_' + s](t)) for s in 'lr'}; fa = {s: unit(cu['fa_' + s](t)) for s in 'lr'}
        e = dict(elb_l=elb['l'][j], elb_r=elb['r'][j])
        if sym_arms:
            um = unit(ua['l'] + mir * ua['r']); fm = unit(fa['l'] + mir * fa['r'])
            ua = {'l': um, 'r': mir * um}; fa = {'l': fm, 'r': mir * fm}
            e['elb_l'] = e['elb_r'] = 0.5 * (e['elb_l'] + e['elb_r'])
        for s in 'lr':
            fx, ab, rot = arm_solve(Rtc.T @ ua[s], Rtc.T @ fa[s], e['elb_' + s], s)
            a[S['upperarm_' + s]] = [fx, ab, rot]
            a[S['forearm_' + s], 0] = e['elb_' + s]
        A[j] = a; REL[j] = rel
    for s in 'lr':                                     # the axial rotation comes from noisy directions: smooth it
        r_ = np.unwrap(A[:N0 + 1, S['upperarm_' + s], 2])
        r_ -= TAU * np.round(r_[NC] / TAU)
        A[:N0 + 1, S['upperarm_' + s], 2] = gauss(r_, 3)
    # ---- pelvis pitch where the feet are on the floor: chord pitch plus the pelvis' own pitch against the chord,
    #      both in the plane of the somersault
    BP = trunk(tr) + REL
    a0 = np.array(DBT['frames'][0]['a'], float); p0d = float(quat_pitch(DBT['frames'][0]['q']))
    BP += -TAU * np.round((BP[0] - p0d) / TAU)
    # the contact starts as the block of the double back and goes over into this takeoff
    for j in range(NC + 1):
        w = 1 - smooth((j / NC - .1) / .9)
        ad = np.array(DBT['frames'][j]['a'], float); pd = float(quat_pitch(DBT['frames'][j]['q']))
        A[j] = (1 - w) * A[j] + w * ad; BP[j] = (1 - w) * BP[j] + w * pd
    # ---- an exit: the end of the flight goes over into the way a whip comes down into the next clip's first frame
    if tgt:
        ap = APPROACH[end]['frames']; nl = len(ap) - 1
        at = np.array(tgt[0]['a'], float)
        assert np.abs(np.array(ap[nl]['a'], float) - at).max() < 1e-6, 'the approach clip does not end in the pose of the next clip'
        arm = [S[n_ + s_] for n_ in ('upperarm_', 'forearm_', 'hand_') for s_ in 'lr']
        for j in range(NC + 1, N0 + 1):
            k = N0 - j                                     # frames before the touchdown
            if k * DT < join and k < nl:
                d = np.array(ap[nl - k]['a'], float) - A[j]
                w = np.full((16, 1), smooth(1 - k * DT / join)); w[arm] = smooth(1 - k * DT / join_arm)
                A[j] = A[j] + w * ((d + np.pi) % TAU - np.pi)
        assert np.abs(A[N0] - at).max() < 1e-6, 'the exit pose is a whole turn off in some joint'
        A[N0] = at
    # ---- landing pose and the frames after it: the double back's landing, entered from this skill's own landing pose
    il = int(round(DBT['events']['land'] / DT))
    al = np.array(DBT['frames'][il]['a'], float)
    p_land = (trunk(T) if land_pitch is None else land_pitch * D2R) + REL[N0]
    if land_like and not tgt:
        rc = json.load(open(land_like)); ir = int(round(rc['events']['land'] / DT))
        d = np.array(rc['frames'][ir]['a'], float) - A[N0]
        d[[S[n_ + s_] for n_ in ('upperarm_', 'forearm_', 'hand_') for s_ in 'lr']] = 0
        d = (d + np.pi) % TAU - np.pi
        for j in range(NC + 1, N0 + 1):
            A[j] = A[j] + smooth(1 - (N0 - j) * DT / land_blend) * d
        p_land = float(quat_pitch(rc['frames'][ir]['q']))
    if tgt:
        p_land = float(quat_pitch(tgt[0]['q']))
    for k in range(1, nt + 1):
        w = 1 - smooth(k * DT / tail_blend)
        A[N0 + k] = np.array(DBT['frames'][il + k]['a'], float) + w * (A[N0] - al)
    # ---- feet: on the balls at touchdown as in the block, heels rising to the takeoff, pointed in the air [GUESS: how far, see README], flat to land
    fc0 = heel_raise(B, a0, root_quat(p0d), 'l')
    s_ = np.arange(NC + 1) / NC
    u_ = np.clip((s_ - roll[0]) / (1 - roll[0]), 0, 1)
    foot_c = fc0 * (1 - smooth(s_ / .35)) + 3 * D2R * smooth(s_ / .35) + (roll[1] - 3) * D2R * (3 * u_ ** 2 - u_ ** 3) / 2      # the foot rolls up onto the toes
    for j in range(4):                                 # the first frames keep the double back's own feet
        fd = heel_raise(B, np.array(DBT['frames'][j]['a'], float), root_quat(float(quat_pitch(DBT['frames'][j]['q']))), 'l')
        u = smooth((j - 1) / 3.0)
        foot_c[j] = (1 - u) * fd + u * foot_c[j]
    fix_c = lambda i, a, P: level_ankles(B, a, root_quat(P, 0, tw[i]), foot_c[i])
    fix_l = lambda i, a, P: level_ankles(B, a, root_quat(P, 0, tw[i]), 0.0, lim=(-40, 40))
    if feet_ahead is not None and not tgt:
        def ahead(p):
            a_ = A[N0].copy(); level_ankles(B, a_, root_quat(p, 0, target), 0.0, lim=(-40, 40))
            return (B.plant_feet(a_, p, 0.0, target, None, 0.0) + B.com_rel(a_, p, target))[0] + feet_ahead
        x0_, x1_ = p_land, p_land + 0.05
        f0_, f1_ = ahead(x0_), ahead(x1_)
        for _ in range(12):
            if abs(f1_) < 1e-5 or abs(f1_ - f0_) < 1e-12:
                break
            x0_, x1_, f0_ = x1_, x1_ - f1_ * (x1_ - x0_) / (f1_ - f0_), f1_
            f1_ = ahead(x1_)
        p_land = float(x1_)
    # ---- flight ends, contact, rotation
    Tf = NF * DT
    p1 = p_land - TAU * np.round((p_land - (BP[NC] - TAU)) / TAU)
    for _ in range(2):
        c_to = B.plant_feet(A[NC], BP[NC], 0.0, tw[NC], None, 0.0) + B.com_rel(A[NC], BP[NC], tw[NC])
        a_l = A[N0].copy()
        if not tgt:
            level_ankles(B, a_l, root_quat(p1, 0, target), 0.0, lim=(-40, 40)); A[N0] = a_l
        rel = B.plant_feet(a_l, p1, 0.0, target, None, 0.0) + B.com_rel(a_l, p1, target)
        x_land = c_to[0] + vx * Tf - rel[0]
        cb, v0 = ballistic(c_to, rel + np.array([x_land, 0, 0]), Tf, NF)
        Pc, dz, BP, s1 = settle_contact(B, A, BP, 0.0, 0, NC, np.array(v_in), v0[[0, 2]], DT, fix=fix_c, twist=tw, y=0.0)
        p1 = p_land - TAU * np.round((p_land - (BP[NC] - TAU)) / TAU)
    # ankles in the air
    ft, fl_ = A[NC][S['foot_l'], 0], A[N0][S['foot_l'], 0]
    rate = (3 * A[NC][S['foot_l'], 0] - 4 * A[NC - 1][S['foot_l'], 0] + A[NC - 2][S['foot_l'], 0]) / (2 * DT)      # keep the ankle's speed through takeoff
    Tp = 0.07
    for j in range(1, NF):
        u = min(1.0, j * DT / Tp); wo = smooth((NF - j) * DT / .14)
        h = (2 * u ** 3 - 3 * u ** 2 + 1) * ft + (u ** 3 - 2 * u ** 2 + u) * Tp * rate + (-2 * u ** 3 + 3 * u ** 2) * pointed * D2R
        A[NC + j][S['foot_l'], 0] = A[NC + j][S['foot_r'], 0] = wo * min(h, 58 * D2R) + (1 - wo) * fl_
    pit, tilt, L, off = solve_rotation(body, A[NC:N0 + 1], BP[NC], p1, tw[NC:N0 + 1])
    P = np.zeros((N + 1, 3)); COM = np.zeros((N + 1, 3)); floor = np.zeros(N + 1); TL = np.zeros(N + 1)
    P[:NC + 1] = Pc; COM[:NC + 1] = s1['com']; floor[:NC + 1] = dz
    BP[NC:N0 + 1] = pit; TL[NC:N0 + 1] = tilt
    for j in range(1, NF + 1):
        R, o = body.fk(np.zeros(3), root_quat(pit[j], tilt[j], tw[NC + j]), A[NC + j])
        COM[NC + j] = cb[j]; P[NC + j] = cb[j] - body.com(R, o)
    # ---- after the landing
    pl = np.array([float(quat_pitch(DBT['frames'][il + k]['q'])) for k in range(nt + 1)])
    base = sgn * pl
    d0 = p1 - base[0]; d0w = d0 - TAU * np.round(d0 / TAU)
    for k in range(1, nt + 1):
        BP[N0 + k] = base[k] + (p1 - d0w - base[0]) + d0w * (1 - smooth(k * DT / tail_blend))
    v_land = np.array([v0[0], v0[2] - G * Tf])
    s2 = None
    if nt:
        Pt, dz2, BP, s2 = settle_contact(B, A, BP, x_land, N0, N, v_land, None, DT, fix=fix_l, twist=tw, y=0.0, tau=0.05)
        P[N0:] = Pt; COM[N0:] = s2['com']; floor[N0:] = dz2
    for j in range(N + 1):
        for s in 'lr':
            fx, ab = A[j][S['upperarm_' + s], 0], A[j][S['upperarm_' + s], 1]
            elev = np.arccos(np.clip(np.cos(fx) * np.cos(ab), -1, 1))        # the arm's angle from hanging: the forearm turns with it
            A[j][S['forearm_' + s], 2] = forearm_turn(elev if fx < np.pi else np.pi)
    Q = [root_quat(BP[j], TL[j], tw[j]) for j in range(N + 1)]
    # ---- events
    sc = Tf / T
    ev = dict(feetDown=0.0, takeoff=NC * DT, shapeIn=NC * DT + 0.15, shapeOut=N0 * DT - (0.8 * join if tgt else 0.15), land=N0 * DT)
    if nt:
        ev['end'] = N * DT
    arms = arm_events(name, T)
    if target:
        ev.update(twistStart=NC * DT + max(0.0, arms[0]) * sc, wrapDone=NC * DT + arms[1] * sc, unwrapStart=NC * DT + arms[2] * sc)
    ev = dict(sorted(ev.items(), key=lambda x: x[1]))
    info = dict(BP=BP, tilt=TL, tw=tw, L=L, v0=v0, COM=COM, tr=tr, floor=floor, arms=arms, NF=NF, N0=N0, P=P, Q=Q, A=A, trunk=trunk, cu=cu, data=data, hip=hip, rows=rows)
    if verbose:
        print('== %s: frames %d, flight %.3f s, events %s' % (clipname or name, N + 1, Tf, {k: round(v, 3) for k, v in ev.items()}))
        print('   takeoff contact: rigid-floor COM velocity %s -> %s, set %s -> %s; track gives %.3f m; lean changed by max %.1f deg' % (
            np.round(s1['v_rigid'][0][[0, 2]], 2), np.round(s1['v_rigid'][1][[0, 2]], 2), np.round(s1['v_set'][0][[0, 2]], 2), np.round(s1['v_set'][1][[0, 2]], 2), -s1['dip'], 0))
        print('   flight: v0 %s, landing vz %.2f, peak COM %.2f m (rise %.2f), length %.2f m; angular momentum %.1f, sideways left over mean %.1f max %.1f; tilt max %.1f deg' % (
            np.round(v0, 2), v0[2] - G * Tf, COM[:, 2].max(), COM[:, 2].max() - COM[NC, 2], COM[N0, 0] - COM[NC, 0], L, off.mean(), off.max(), np.abs(TL).max() / D2R))
        if s2:
            print('   landing: rigid %s, set %s; mat gives %.3f m' % (np.round(s2['v_rigid'][0][[0, 2]], 2), np.round(s2['v_set'][0][[0, 2]], 2), -s2['dip']))
        else:
            print('   ends at the touchdown in the first frame of %s: pelvis %s (that frame: %s), COM velocity %s' % ('double_back_tuck' if end == 'link' else 'whip', np.round(P[N0] - [x_land, 0, 0], 3), np.round(tgt[0]['p'], 3), np.round(v_land, 2)))
        cp = np.unwrap([chord_pitch(body, P[j], Q[j], A[j]) for j in range(N0 + 1)])
        mp = trunk(tr[:N0 + 1]); mp = mp - TAU * np.round((mp[NC] - cp[NC]) / TAU)
        idx = list(range(NC, N0 + 1, 12))
        print('   chord pitch, clip    (deg) every 0.1 s of flight:', np.round(cp[idx] / D2R, 0))
        print('   chord pitch, measured(deg)                      :', np.round(mp[idx] / D2R, 0))
        print('   twist (deg) every 0.1 s of flight:', np.round(tw[idx] / D2R, 0), ' at feetDown/takeoff/land: %.0f %.0f %.0f' % (tw[0] / D2R, tw[NC] / D2R, tw[N0] / D2R))
        low = []
        for j in range(NC + 4, N0 - 3):
            R, o = body.fk(P[j], Q[j], A[j]); low.append(min(body.contact(R, o, n)[2] for n in ('heel_l', 'ball_l', 'heel_r', 'ball_r')))
        dq = np.array([2 * np.arccos(min(1, abs(np.dot(Q[i], Q[i + 1])))) / D2R / DT for i in range(N)])
        da = np.abs(np.diff(A, axis=0)).max((1, 2)) / D2R / DT
        print('   lowest foot in flight %.2f m; root turn max %.0f deg/s, at takeoff %.0f -> %.0f, at landing %.0f -> %.0f; fastest joint %.0f deg/s at t=%.3f (seg %s)' % (
            min(low), dq.max(), dq[NC - 1], dq[NC], dq[N0 - 1], dq[min(N0, N - 1)], da.max(), da.argmax() * DT, np.unravel_index(np.abs(np.diff(A, axis=0))[da.argmax()].argmax(), (16, 3))))
        for nm, sg, c_ in (('hip', 'thigh_l', 0), ('knee', 'shank_l', 0), ('ankle', 'foot_l', 0), ('sho L', 'upperarm_l', 0), ('abd L', 'upperarm_l', 1), ('rot L', 'upperarm_l', 2), ('elb L', 'forearm_l', 0),
                           ('sho R', 'upperarm_r', 0), ('abd R', 'upperarm_r', 1), ('rot R', 'upperarm_r', 2), ('elb R', 'forearm_r', 0), ('lumbar', 'abdomen', 0), ('thoracic', 'thorax', 0), ('neck', 'head', 0)):
            print('   %-8s' % nm, np.round(A[::12, S[sg], c_] / D2R, 0).astype(int))
        print('   pelvis pitch', np.round(BP[::12] / D2R, 0).astype(int))
        print('   tilt        ', np.round(TL[::12] / D2R, 0).astype(int))
    if out:
        write_clip(out, clipname or name, DT, ev, P, Q, A, extra=dict(floor=floor, tw=tw / TAU),
                   meta=dict(source=SRC[name], flight_v0=[round(float(v), 3) for v in v0], angular_momentum=round(float(L), 2),
                             length=round(float(COM[N0, 0] - COM[NC, 0]), 3), twist_at_takeoff_deg=round(float(tw[NC] / D2R), 1)))
    return P, Q, A, ev, info


SRC = dict(layout="Mads's video 'Rondat whip flikflak', 3.40-4.80 s: plain back layout after a flic; SAM 3D Body + RTMPose; arms = mean of left and right",
           half="Mads's video with 1/2, 1/1, 1 1/2, 2/1 twist, 2.28-3.92 s: layout with half twist; SAM 3D Body + RTMPose",
           full="Mads's video with 1/2, 1/1, 1 1/2, 2/1 twist, 9.60-11.36 s: layout with full twist; SAM 3D Body + RTMPose",
           one_half="Mads's video with 1/2, 1/1, 1 1/2, 2/1 twist, 16.32-18.12 s: layout with 1 1/2 twist; SAM 3D Body + RTMPose",
           double="Mads's video with 1/2, 1/1, 1 1/2, 2/1 twist, 22.80-24.64 s: layout with double twist; SAM 3D Body + RTMPose")
NAMES = dict(layout='back_layout', half='half_twist', full='full_twist', one_half='one_half_twist', double='double_full')

if __name__ == '__main__':
    for name in sys.argv[1:] or ['layout']:
        build(name, out=OUT + '%s_v1.json' % NAMES[name], clipname=NAMES[name], sym_arms=(name == 'layout'))
