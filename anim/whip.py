"""Whip clip (loops into itself) from the three real whips of the 2026 Worlds pass (video 205.6-207.7 s).

Steps: side-view features of every frame from both estimators -> the whips are laid over each other by phase
(touchdown to touchdown) and each feature gets one robust periodic curve -> joint angles on the engine skeleton
-> root from planted feet in contact and a ballistic centre of mass in flight.
"""
import sys, json
import numpy as np
from paths import ANIM, DATA, OUT, CLIPS
sys.path.insert(0, ANIM + 'scripts')
from sag import load_sam
from fit import samples, features, fit_periodic, fourier, irls, D2R
from clip import *
from tumble_body import S, G
import world

W = DATA
# touchdown instants of the three whips' landings in clip time (s), from the foot heights in the frames:
# feet reach the unloaded track level at these times; the feet leave it about 0.10 s later
TD = np.array([0.975, 1.505, 2.035])
CONTACT = 0.100
PERIOD = float(np.mean(np.diff(TD)))
KEYS = ['trunkP', 'hipT', 'knee', 'sho', 'elb', 'headT', 'pelT', 'abdT', 'thxT', 'ank', 'wri']
HARM = dict(trunkP=6, hipT=6, knee=6, sho=6, headT=5, pelT=5, thxT=5, abdT=3, elb=3, ank=3, wri=2)

# The arms through the contact, read by hand. Where the trunk passes upright, about 0.07 s after the touchdown, the
# arms swing up so fast that the broadcast frames show them as a blur above the head: SAM reads them 20 to 40 deg
# low there and RTMPose often puts the wrists on the chest. Upper arm against the hip->shoulder chord in deg, read
# from the frames enlarged twelve times with a pixel grid (tools/armgrid.py draws them and lists every reading). The
# third whip's contact (frames 52 and 53, not in the fit) shows the same: 120 with the trunk 30 deg forward, 156
# with it upright.
ARMS_BY_HAND = {26: 168, 39: 155, 40: 131}
HAND_WEIGHT = 3.0               # a frame read by hand against one row of an estimator
SWING = (0.01, 0.10, 0.14)      # s after the touchdown: the curve with the hand-read frames comes in over the first,
                                # holds to the second and is back on the pooled curve at the third


def load():
    S_ = load_sam([W + 'sf_wd_%d.json' % i for i in range(3)])
    T = json.load(open(W + 'whip.json'))
    t = world.times('whip', 69)
    rows = samples('whip', range(15, 52), S_, T, t)
    ty = np.array([r['t'] for r in rows if r['src'] == 'sam'])
    yy = np.arccos(np.array([r['cosyaw'] for r in rows if r['src'] == 'sam']))
    cf, _ = irls(np.stack([np.ones_like(ty), ty], 1), yy, np.ones_like(ty), c=5 * D2R)
    F = features(rows, lambda tt: np.cos(np.clip(cf[0] + cf[1] * tt, 0, 0.6)))
    return F


def phases(F, td=TD):
    """Cycle index and phase (0 = touchdown) of every sample; the whip before the first touchdown gets the
    mean period."""
    L = np.r_[td[0] - PERIOD, td]
    tt = np.array([f['t'] for f in F])
    c = np.clip(np.searchsorted(L, tt, side='right') - 1, 0, len(L) - 2)
    return c, (tt - L[c]) / (L[c + 1] - L[c])


def unwrap_trunk(F):
    out = np.zeros(len(F))
    for src in ('sam', 'rtm'):
        idx = [i for i, f in enumerate(F) if f['src'] == src]
        for i, v in zip(idx, np.unwrap([F[i]['trunk'] for i in idx])):
            out[i] = v
    samt = {f['n']: out[i] for i, f in enumerate(F) if f['src'] == 'sam'}
    for i, f in enumerate(F):
        if f['src'] == 'rtm' and f['n'] in samt:
            out[i] += 2 * np.pi * np.round((samt[f['n']] - out[i]) / (2 * np.pi))
    return out


def fit_all(F, td=TD, plot=None):
    c, ph = phases(F, td)
    tr = unwrap_trunk(F)
    fits = {}
    data = {}
    for k in KEYS:
        if k == 'trunkP':
            y = tr + 2 * np.pi * (c + ph)
            y -= 2 * np.pi * np.round(np.median(y) / (2 * np.pi))
            m = np.ones(len(F), bool)
            w = np.array([f['w']['trunk'] for f in F])
        else:
            m = np.array([k in f for f in F])
            y = np.array([f.get(k, 0.) for f in F])
            w = np.array([f['w'].get(k, 0.) if k in f else 0. for f in F])
        w = np.clip(w, 0.05, 1)
        # the first whip's contact follows a double salto: keep only its flight
        m &= ~((c == 0) & (ph < 0.3))
        x, u = fit_periodic(ph[m], y[m], w[m], HARM[k], c=8 * D2R)
        fits[k] = x
        if k == 'sho':
            hand = np.array([f['n'] in ARMS_BY_HAND for f in F])
            yh = np.where(hand, np.array([ARMS_BY_HAND.get(f['n'], 0.) for f in F]) * D2R, y)
            fits['sho_hand'], _ = fit_periodic(ph[m], yh[m], np.where(hand, HAND_WEIGHT, w)[m], HARM[k], c=8 * D2R)
        data[k] = (ph[m], y[m], c[m], np.array([f['src'] for f in F])[m])
    if plot:
        import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
        fig, ax = plt.subplots(6, 2, figsize=(16, 22)); ax = ax.flat
        g = np.linspace(0, 1, 200)
        for i, k in enumerate(KEYS):
            p_, y_, c_, s_ = data[k]
            for src, mk in (('sam', 'o'), ('rtm', 's')):
                for cyc in range(3):
                    mm = (s_ == src) & (c_ == cyc)
                    ax[i].plot(p_[mm], np.degrees(y_[mm]), mk, color='C%d' % cyc, ms=5, mfc='C%d' % cyc if src == 'sam' else 'none')
            ax[i].plot(g, np.degrees(fourier(g, HARM[k]) @ fits[k]), 'k-'); ax[i].set_title(k); ax[i].grid(True)
            if k == 'sho':
                ax[i].plot(g, np.degrees(shoulder(fits, g)), 'r-')
                for n, v in ARMS_BY_HAND.items():
                    j = [q for q, f in enumerate(F) if f['n'] == n][0]
                    ax[i].plot(ph[j], v, 'r*', ms=12)
            ax[i].axvline(CONTACT / PERIOD, color='gray')
        plt.tight_layout(); plt.savefig(plot, dpi=65)
    return fits


LEGS = ('thigh_l', 'shank_l', 'foot_l', 'thigh_r', 'shank_r', 'foot_r')


def shoulder(fits, phase):
    """Upper arm against the trunk chord at each phase: the pooled curve, with the curve fitted through the
    hand-read frames in its place while the arms swing up through the contact (SWING)."""
    phase = np.asarray(phase, float)
    base = fourier(phase, HARM['sho']) @ fits['sho']
    if 'sho_hand' not in fits:
        return base
    sm = lambda x: 3 * np.clip(x, 0, 1) ** 2 - 2 * np.clip(x, 0, 1) ** 3
    t = (phase % 1.0) * PERIOD
    w = sm(t / SWING[0]) * (1 - sm((t - SWING[1]) / (SWING[2] - SWING[1])))
    return base + w * (fourier(phase, HARM['sho']) @ fits['sho_hand'] - base)


def build(fits, N=64, NC=12, out=None, verbose=True, momentum=True, knee_bias=10, pointed=48, foot_td=4, foot_to=16, settle=True,
          start=None, end=None, name='whip', meta_extra=None, fade=0.095, xmode='bump', vx=None):
    """One whip from feet down to the next feet down.
    start: dict(a=[16,3] rad, q=wxyz, v=(vx, vz)): the pose and speed the whip is entered with (e.g. the round-off's
           last frame); the difference to the whip's own touchdown fades out during the contact, the left/right
           difference of the legs after takeoff (planted feet stay where they are).
    end:   dict(a=[16,3], pitch=rad, [rate=[16,3] rad/s, join=s]): the pose to land in instead of the whip's own
           (e.g. the block for a salto); the last `join` s (0.16) of the flight blend into it, arriving with the joint
           speeds `rate` (those the next clip starts with), and the flight lasts as long as that landing needs."""
    dt = 1 / 120
    ev = lambda k, ph: fourier(ph, HARM[k]) @ fits[k]
    ph_to = CONTACT / PERIOD
    sm = lambda x: 3 * np.clip(x, 0, 1) ** 2 - 2 * np.clip(x, 0, 1) ** 3
    B = Builder()

    def shapes(N):
        i = np.arange(N + 1)
        phase = np.where(i <= NC, i / NC * ph_to, ph_to + (i - NC) / (N - NC) * (1 - ph_to))
        trunk = ev('trunkP', phase) - 2 * np.pi * phase
        trunk -= 2 * np.pi * np.round(trunk[0] / (2 * np.pi))
        Fq = dict(trunk=trunk, hipT=ev('hipT', phase), knee=debend(ev('knee', phase), knee_bias * D2R, 60 * D2R),
                  sho=shoulder(fits, phase), elb=np.maximum(0, ev('elb', phase) - 15 * D2R) * 0.6, headT=ev('headT', phase),
                  pelT=ev('pelT', phase), abdT=ev('abdT', phase), thxT=ev('thxT', phase), wri=np.zeros(N + 1), ank=np.zeros(N + 1))
        A = np.zeros((N + 1, 16, 3)); BP = np.zeros(N + 1)
        for j in range(N + 1):
            A[j], BP[j] = sagittal_pose({k: v[j] for k, v in Fq.items()})
        return A, BP

    def feet(A, BP, N, land_ank=None):
        """Foot pitch in contact (nearly flat at touchdown, heel rising towards takeoff) and ankles in flight
        (pointed [GUESS: how far, see README], set for the landing at the end)."""
        bsh = np.array([shank_pitch(A[j], BP[j]) for j in range(N + 1)])
        s = np.arange(NC + 1) / NC
        foot_c = (foot_td * (1 - sm(s / 0.4)) + foot_to * sm((s - 0.4) / 0.6)) * D2R
        ank_c = np.clip(foot_c - bsh[:NC + 1], -30 * D2R, 58 * D2R)
        ank = np.zeros(N + 1); ank[:NC + 1] = ank_c
        nf = N - NC
        a_land = ank_c[0] if land_ank is None else land_ank
        for j in range(1, nf + 1):
            w_in = np.clip(j * dt / 0.07, 0, 1); w_out = np.clip((nf - j) * dt / 0.10, 0, 1)
            a = (1 - sm(w_in)) * ank_c[-1] + sm(w_in) * pointed * D2R
            ank[NC + j] = sm(w_out) * a + (1 - sm(w_out)) * a_land
        for j in range(N + 1):
            A[j][S['foot_l'], 0] = A[j][S['foot_r'], 0] = ank[j]
        return foot_c

    A, BP = shapes(N)
    foot_c = feet(A, BP, N)
    # the loop's own flight: speed along the track from the contact, landing = first frame further along
    P0 = [B.plant_feet(A[j], BP[j], 0.0) for j in range(NC + 1)]
    COM0 = np.array([P0[j] + B.com_rel(A[j], BP[j]) for j in range(NC + 1)])
    if vx is None:
        vx = np.polyfit(np.arange(NC + 1) * dt, COM0[:, 0], 1)[0]
    Tf0 = (N - NC) * dt
    _, v0_loop = ballistic(COM0[NC], COM0[0] + np.array([COM0[NC, 0] - COM0[0, 0] + vx * Tf0, 0, 0]), Tf0, N - NC)
    v_land_loop = np.array([v0_loop[0], v0_loop[2] - G * Tf0])
    if end is not None:
        # land in another pose: flight time from the same takeoff speed and that pose's height
        bp_e = end['pitch'] + 2 * np.pi * np.round((BP[N] - end['pitch']) / (2 * np.pi))
        c_e = B.plant_feet(end['a'], bp_e, 0.0) + B.com_rel(end['a'], bp_e)
        dz = COM0[NC, 2] - c_e[2]
        Tf = (v0_loop[2] + np.sqrt(v0_loop[2] ** 2 + 2 * G * dz)) / G
        N = NC + int(round(Tf / dt))
        A, BP = shapes(N)
        bp_e = end['pitch'] + 2 * np.pi * np.round((BP[N] - end['pitch']) / (2 * np.pi))
        foot_c = feet(A, BP, N, land_ank=end['a'][S['foot_l'], 0])
        # ... arriving with the joint speeds the next clip starts with (end['rate']), so the hand-over has no kink
        rate = np.asarray(end.get('rate', np.zeros((16, 3))), float); join = end.get('join', 0.16); tau = 0.07
        for j in range(NC + 1, N + 1):
            back = (N - j) * dt
            w = 1 - sm(back / join)
            A[j] = (1 - w) * A[j] + w * (np.asarray(end['a']) - rate * tau * np.tanh(back / tau))
            BP[j] = (1 - w) * BP[j] + w * bp_e
    pre = None; ank_start = None; v_in = v_land_loop; y0 = None; vx_set = None
    if start is not None:
        a_s = np.asarray(start['a'], float)
        p_s = quat_pitch(start['q'])
        E = quat_mul(quat_inv(pelvis_quat(p_s)), start['q'])        # residual side tilt / twist of the entered pose (body frame)
        off = a_s - A[0]
        leg = [S[n] for n in LEGS]
        # legs: what both legs share in flexion fades during the contact (the legs straighten for the takeoff as
        # in the whip); everything that would move one planted foot against the other stays until the feet have left
        slow = np.zeros_like(off); fast = np.zeros_like(off)
        for l, r in (('thigh_l', 'thigh_r'), ('shank_l', 'shank_r')):
            m = 0.5 * (off[S[l], 0] + off[S[r], 0])
            fast[S[l], 0] = fast[S[r], 0] = m
            slow[S[l]] = off[S[l]]; slow[S[r]] = off[S[r]]
            slow[S[l], 0] -= m; slow[S[r], 0] -= m
        dP = p_s - BP[0]
        pre = []
        for j in range(N + 1):
            sc = 1 - sm(j * dt / fade)
            sf = 1.0 if j <= NC else 1 - sm((j - NC) * dt / 0.12)
            for i in range(1, 16):
                if i in leg:
                    A[j][i] = A[j][i] + fast[i] * sc + slow[i] * sf
                else:
                    A[j][i] = A[j][i] + off[i] * sc
            BP[j] += dP * sc
            pre.append(quat_pow(E, sf))
        ank_start = (a_s[S['foot_l'], 0], a_s[S['foot_r'], 0])
        v_in = np.asarray(start['v'], float)
    # contact on the planted feet; the flight follows from where and how fast the body leaves
    Tf = (N - NC) * dt
    c_to = B.plant_feet(A[NC], BP[NC], 0.0, pre=None if pre is None else pre[NC], y=y0) + B.com_rel(A[NC], BP[NC], pre=None if pre is None else pre[NC])
    c_land_rel = B.plant_feet(A[N], BP[N], 0.0) + B.com_rel(A[N], BP[N])
    x_land = c_to[0] + vx * Tf - c_land_rel[0]
    cb, v0 = ballistic(c_to, c_land_rel + np.array([x_land, 0, 0]), Tf, N - NC)
    P = np.zeros((N + 1, 3)); COM = np.zeros((N + 1, 3)); floor = np.zeros(N + 1)
    si = None
    if settle:
        # the track gives under the feet: the body rides down and up with it, so the centre of mass velocity
        # joins the flight before and after without a jump
        Pc, dz_, BP, si = settle_contact(B, A, BP, 0.0, 0, NC, v_in, v0[[0, 2]], dt, foot_c=foot_c, pre=pre, ank_start=ank_start, ank_fade=fade, xmode=xmode, y=y0)
        P[:NC + 1] = Pc; COM[:NC + 1] = si['com']; floor[:NC + 1] = dz_
    else:
        for j in range(NC + 1):
            P[j] = B.plant_feet(A[j], BP[j], 0.0)
            COM[j] = P[j] + B.com_rel(A[j], BP[j])
    prj = lambda j: None if pre is None else pre[j]
    for j in range(1, N - NC + 1):
        COM[NC + j] = cb[j]
        P[NC + j] = cb[j] - B.com_rel(A[NC + j], BP[NC + j], pre=prj(NC + j))
    BP_meas = BP.copy()
    Lc = None
    if momentum:
        BP, Lc, Lm = momentum_pitch(B, A, BP, NC, N, dt)
        for j in range(1, N - NC + 1):
            P[NC + j] = cb[j] - B.com_rel(A[NC + j], BP[NC + j], pre=prj(NC + j))
    for j in range(N + 1):
        for s_ in 'lr':
            ft = forearm_turn(A[j][S['upperarm_' + s_], 0])
            if start is not None:      # keep the entered forearm turn at the first frame
                sc = 1 - sm(j * dt / fade)
                ft = ft + (a_s[S['forearm_' + s_], 2] - forearm_turn(a_s[S['upperarm_' + s_], 0])) * sc
            A[j][S['forearm_' + s_], 2] = ft
    Q = [pelvis_quat(BP[j]) if pre is None else quat_mul(pelvis_quat(BP[j]), pre[j]) for j in range(N + 1)]
    D = x_land
    info = dict(vx=vx, D=D, v0=v0, peak=COM[:, 2].max(), com=COM, BP=BP, floor=floor, N=N, L=Lc)
    if verbose:
        if si:
            print('contact: rigid-floor end velocities %s %s -> %s %s; track gives %.3f m' % (
                np.round(si['v_rigid'][0][[0, 2]], 2), np.round(si['v_rigid'][1][[0, 2]], 2), np.round(si['v_set'][0][[0, 2]], 2), np.round(si['v_set'][1][[0, 2]], 2), -si['dip']))
        if momentum:
            print('flight angular momentum: constant %.1f (measured path: mean %.1f sd %.1f); pitch change max %.1f deg' % (Lc, Lm.mean(), Lm.std(), np.abs(BP - BP_meas).max() / D2R))
        print('frames %d, flight %.3f s, vx %.2f, stride %.2f m, flight v0 %s, landing vz %.2f, peak COM %.3f' % (N + 1, Tf, vx, D, np.round(v0, 2), v0[2] - G * Tf, COM[:, 2].max()))
        mf, mh = [], []
        for j in range(N + 1):
            q, R, o = B.frame(A[j], BP[j], P[j]); h, b, t = B.foot_pts(R, o); mf.append(min(h[2], b[2])); mh.append(B.hand_pts(R, o)[2])
        print('min foot z in flight %.3f at %d; min hand z %.3f at %d' % (min(mf[NC + 1:N]), NC + 1 + int(np.argmin(mf[NC + 1:N])), min(mh), int(np.argmin(mh))))
        print('pelvis pitch deg', np.round(BP[::4] / D2R, 0))
        for nm, sg in (('hip', 'thigh_l'), ('knee', 'shank_l'), ('ankle', 'foot_l'), ('shoulder', 'upperarm_l'), ('elbow', 'forearm_l'),
                       ('lumbar', 'abdomen'), ('thoracic', 'thorax'), ('neck', 'head')):
            print('%-9s' % nm, np.round(A[::4, S[sg], 0] / D2R, 0))
    if out:
        meta = dict(source='2026 Worlds men final, video 206.6-207.7 s (two whips pooled, third whip flight), SAM 3D Body + RTMPose, side-view reconstruction',
                    loops=start is None and end is None, stride=round(float(D), 3), flight_v0=[round(float(v), 3) for v in v0])
        meta.update(meta_extra or {})
        write_clip(out, name, dt, dict(feetDown=0.0, takeoff=NC * dt, land=N * dt), P, Q, A, extra=dict(floor=floor), meta=meta)
    return P, Q, A, info


def load_fits():
    return {k: np.array(v) for k, v in json.load(open(OUT + 'whip_fits.json')).items()}


if __name__ == '__main__':
    F = load()
    fits = fit_all(F, plot=OUT + 'sheets/whip_fit2.png')
    json.dump({k: v.tolist() for k, v in fits.items()}, open(OUT + 'whip_fits.json', 'w'))
    build(fits, out=sys.argv[1] if len(sys.argv) > 1 else OUT + 'whip_v3.json')
