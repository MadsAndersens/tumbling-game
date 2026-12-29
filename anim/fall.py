"""The over-rotated last landing: python3 fall.py [--out DIR] [--sheet]

For a kick-out that comes too late on the last skill. He comes down 25 deg further over than in the engine's
double_layout__landing clip, feet nearly under him, still travelling backward. He cannot stop it: his seat is
on the mat 0.15 s after his feet, he rolls back onto his shoulders with the legs up and the arms slapping out,
rocks forward again and stays sitting there, forearms on his knees.

Timed after a real one (Worlds 2025 team final, 8.40 s of that film, seen from behind: feet at 8.40, seat at
8.53, arms out and down beside the hips to catch himself), the rest keyed by hand: curves for the pelvis,
spine, head and arms; the legs are solved so that the feet stay where they are while they stand on the mat
(until LIFT and from DOWN on), in between they are keyed; the pelvis height is what rests the skin on the mat
(surface.py), so nothing but the feet is under the floor. Writes fall_over.json (clip JSON) and
exit_over__landing.clip (tumble-clip/2, one feet phase).
"""
import sys, os, json
import numpy as np
from scipy.interpolate import PchipInterpolator, CubicHermiteSpline
from scipy.ndimage import gaussian_filter1d
from scipy.optimize import least_squares, brentq
from paths import OUT, DATA
from tumble_body import Body, S, SEG, quat_mat
from clip import Builder, pelvis_quat, quat_pitch, write_clip, flat_hand
from surface import Surface

D2R = np.pi / 180
FIRST = DATA + 'ref/double_layout__landing.json'      # the engine's landing after a double layout (round-off thread)
OVER = 25.0                                        # deg further over than that clip's first pose
DT, T_END = 1 / 120, 2.0
T_SEAT = 0.15                                      # the seat reaches the mat
LIFT, DOWN = 0.20, 1.16                            # his feet come off it and down again
ARM_CLEAR, SKIN_CLEAR = 0.012, 0.004               # m above the mat for the arms / the resting body
BODY = [S[n] for n in ('pelvis', 'abdomen', 'thorax', 'head', 'thigh_l', 'thigh_r')]
ARM = {0: [S[n] for n in ('upperarm_l', 'forearm_l', 'hand_l')], 1: [S[n] for n in ('upperarm_r', 'forearm_r', 'hand_r')]}


def curve(keys, v0=None, scale=1.0):
    """Smooth curve through (t, value) keys without overshoot; v0: slope at the first key."""
    t, y = np.array(keys, float).T
    d = PchipInterpolator(t, y).derivative()(t)
    if v0 is not None: d[0] = v0                          # (in the keys' own unit per second)
    d[-1] = 0.0
    c = CubicHermiteSpline(t, y, d)
    return lambda x: scale * c(np.clip(x, t[0], t[-1]))


def first_pose(B, bd):
    """The landing clip's first pose turned OVER deg further about its centre of mass, heels on the mat."""
    f = json.load(open(FIRST))['frames'][0]
    a = np.array(f['a'], float); beta = quat_pitch(np.array(f['q'])) - OVER * D2R
    return a, beta


def build(verbose=True):
    bd = Body(); B = Builder(bd); sf = Surface()
    a0, b0 = first_pose(B, bd)
    N = int(round(T_END / DT)); t = np.arange(N + 1) * DT
    g = lambda arr: gaussian_filter1d(arr, 1.5, mode='nearest')

    # --- keyed curves (deg unless noted) -------------------------------------------------------------
    deg = lambda keys, v0=None: curve(keys, v0, D2R)
    beta = deg([(0, b0 / D2R), (0.07, 6), (T_SEAT, -13), (0.24, -36), (0.34, -66), (0.45, -94), (0.55, -107), (0.64, -109),
                (0.76, -101), (0.92, -78), (1.06, -53), (1.18, -34), (1.36, -17), (1.60, -9), (2.0, -8)], v0=-330)(t)
    lum = deg([(0, a0[S['abdomen'], 0] / D2R), (0.07, 11), (T_SEAT, 22), (0.30, 26), (0.45, 25), (0.60, 28), (0.80, 24), (1.10, 24), (1.40, 20), (2.0, 20)])(t)
    thx = deg([(0, a0[S['thorax'], 0] / D2R), (0.07, 6), (T_SEAT, 13), (0.30, 18), (0.45, 18), (0.60, 20), (0.80, 18), (1.10, 18), (1.40, 17), (2.0, 19)])(t)
    neck = deg([(0, a0[S['head'], 0] / D2R), (0.10, 22), (0.22, 32), (0.40, 40), (0.64, 42), (0.90, 34), (1.15, 22), (1.45, 24), (2.0, 32)])(t)
    # feet: how far the mat gives under the heels (m), and the toes-up angle of the feet
    sink = curve([(0, 0.0), (0.04, -0.085), (0.10, -0.06), (T_SEAT, -0.02), (LIFT, 0.0), (DOWN, 0.0), (DOWN + 0.05, -0.015), (DOWN + 0.2, 0.0), (2.0, 0.0)], v0=-5.0)(t)
    toes = deg([(0, 10), (0.03, 2), (0.09, 2), (0.20, 16), (0.30, 25), (1.0, 14), (DOWN, 10), (DOWN + 0.1, 1), (1.4, 0), (2.0, 0)])(t)
    # ... and under his seat and back
    give = curve([(0, 0), (T_SEAT, 0), (0.19, 0.055), (0.27, 0.03), (0.40, 0.02), (0.60, 0.015), (0.9, 0.01), (1.2, 0.0), (2.0, 0.0)])(t)
    # legs in the air: hip, knee, ankle
    air = [deg(k)(t) for k in ([(0, 124), (0.16, 124), (0.25, 127), (0.36, 123), (0.48, 124), (0.60, 125), (0.72, 121), (0.88, 109), (1.02, 97), (1.16, 91), (2.0, 91)],
                               [(0, 118), (0.16, 118), (0.25, 98), (0.36, 72), (0.48, 53), (0.60, 48), (0.72, 54), (0.88, 68), (1.02, 80), (1.16, 85), (2.0, 85)],
                               [(0, 5), (0.16, 8), (0.30, 20), (0.50, 32), (0.80, 28), (1.0, 14), (1.16, 6), (2.0, 6)])]
    APART = [(0, 0, 0), (-9, 11, 4)]                         # (his right leg goes its own way a little)
    # arms: shoulder flex / abd, elbow, forearm turn; the right arm a little behind the left
    sh_f = deg([(0, 90), (0.06, 84), (0.12, 52), (0.19, 8), (0.28, -18), (0.40, -24), (0.90, -22), (1.10, -18), (1.28, 14), (1.48, 52), (1.70, 60), (2.0, 60)])
    sh_a = deg([(0, 0), (0.06, 26), (0.12, 46), (0.19, 46), (0.28, 52), (0.40, 63), (0.90, 60), (1.10, 34), (1.28, 24), (1.48, 14), (1.70, 10), (2.0, 10)])
    elb = deg([(0, 0), (0.06, 12), (0.12, 22), (0.19, 24), (0.28, 16), (0.40, 9), (0.90, 10), (1.10, 40), (1.28, 46), (1.48, 34), (1.70, 30), (2.0, 30)])
    f_rot = deg([(0, a0[S['forearm_l'], 2] / D2R), (0.16, -130), (0.32, -170), (1.05, -170), (1.45, -95), (2.0, -90)])
    # pelvis: distance behind the balls of the feet (m) and, until he sits, height above where it will rest (m)
    A = np.tile(a0, (N + 1, 1, 1))
    A[:, S['abdomen'], 0], A[:, S['thorax'], 0], A[:, S['head'], 0] = lum, thx, neck
    for side, (ua, fa, ha) in enumerate((('upperarm_l', 'forearm_l', 'hand_l'), ('upperarm_r', 'forearm_r', 'hand_r'))):
        ts = t - 0.03 * side
        A[:, S[ua], 0], A[:, S[ua], 1], A[:, S[ua], 2] = sh_f(ts), sh_a(ts) * (1.0 if side == 0 else 0.93), 0.0
        A[:, S[fa], 0], A[:, S[fa], 2] = elb(ts), f_rot(ts)
        A[:, S[ha], 0] = 0.0
    q0, R0, o0 = B.frame(a0, b0)
    heel0 = 0.5 * (bd.contact(R0, o0, 'heel_l') + bd.contact(R0, o0, 'heel_r'))
    ball0 = 0.5 * (bd.contact(R0, o0, 'ball_l') + bd.contact(R0, o0, 'ball_r'))
    u0 = -ball0[0]                                           # pelvis x - ball x in the first pose
    u = curve([(0, u0), (0.07, u0 + 0.20), (T_SEAT, u0 + 0.41), (0.25, 0.66), (0.38, 0.74), (0.55, 0.79), (0.70, 0.79), (0.95, 0.75), (1.20, 0.72), (2.0, 0.715)], v0=2.9)(t)
    AWAY = (0.0, -0.09)                                      # where they come down again (left, right): from where they stood

    def legs(i, p, guess, side, x0=0.0):
        """Hip, knee and ankle of one leg for pelvis position p: heel sink[i] under the mat's top, toes up toes[i], ball at x0."""
        sd = 'lr'[side]
        def res(x):
            a = A[i].copy(); a[S['thigh_' + sd], 0], a[S['shank_' + sd], 0], a[S['foot_' + sd], 0] = x
            q, R, o = B.frame(a, beta[i], p)
            heel, ball = bd.contact(R, o, 'heel_' + sd), bd.contact(R, o, 'ball_' + sd)
            return [ball[0] - x0, heel[2] - sink[i], (ball[2] - heel[2]) - 0.182 * np.sin(toes[i])]   # (ball x is 0 in this frame)
        return least_squares(res, guess, xtol=1e-10, ftol=1e-10, bounds=([-40 * D2R, 2 * D2R, -60 * D2R], [150 * D2R, 160 * D2R, 60 * D2R])).x

    def rest_height(i, a):
        """Pelvis height that rests pelvis, trunk, head and thighs on the mat."""
        q, R, o = B.frame(a, beta[i], (0, 0, 0))
        return SKIN_CLEAR - min((sf.pts[s] @ R[s, 2]).min() + o[s, 2] for s in BODY)

    # first pose: its own legs, turned with the body; then the pelvis height that puts the heels on the mat
    first = np.array([a0[S['thigh_l'], 0], a0[S['shank_l'], 0], a0[S['foot_l'], 0]])
    z0 = -heel0[2]
    # pelvis height: a fall from z0 onto the resting height at T_SEAT, the resting height after it
    P = np.zeros((N + 1, 3)); P[:, 0] = u                    # ball at x = 0 while building; shifted at the end
    zr = np.zeros(N + 1); X = np.zeros((2, N + 1, 3))
    up = np.clip((t - LIFT) / 0.08, 0, 1); up = up * up * (3 - 2 * up)          # 1: his legs go their own way
    dn = np.clip((t - (DOWN - 0.14)) / 0.14, 0, 1); dn = dn * dn * (3 - 2 * dn)   # 1: they stand again
    own = up * (1 - dn)
    def put(a, i):
        for sd in (0, 1): a[S['thigh_' + 'lr'[sd]], 0], a[S['shank_' + 'lr'[sd]], 0], a[S['foot_' + 'lr'[sd]], 0] = X[sd, i]
        return a
    for sd in (0, 1):
        for i in range(N + 1): X[sd, i] = [air[c][i] + own[i] * APART[sd][c] * D2R for c in range(3)]
    i_s = int(round(T_SEAT / DT))
    for it in range(3):
        for i in range(N + 1): zr[i] = rest_height(i, put(A[i].copy(), i))
        zr[:i_s + 1] = zr[i_s]                               # (before he sits the resting height means nothing)
        zs = g(zr) - give
        zk = curve([(0, z0), (0.05, z0 - 0.29), (0.10, z0 - 0.54), (T_SEAT, zs[i_s])], v0=-6.0)(t)
        P[:, 2] = np.where(t < T_SEAT, zk, zs)
        P[:, 2] = np.where(t < 0.3, gaussian_filter1d(P[:, 2], 1.0, mode='nearest'), P[:, 2]); P[0, 2] = z0
        for sd in (0, 1):
            x = first
            for i in range(N + 1):
                key = np.array([air[c][i] + own[i] * APART[sd][c] * D2R for c in range(3)])
                if own[i] < 1:
                    x = legs(i, P[i], x if t[i] < LIFT + 0.1 else key, sd, AWAY[sd] if t[i] > 0.6 else 0.0)
                    X[sd, i] = x + own[i] * (key - x)
                else: X[sd, i] = key
    for sd in (0, 1):
        for c, n in enumerate(('thigh_', 'shank_', 'foot_')):
            y = g(X[sd, :, c]); y[:3] = X[sd, :3, c]; A[:, S[n + 'lr'[sd]], 0] = y

    # arms on the mat: shoulder and elbow solved so that the palm is where it slaps down beside him (on his
    # back) and where it leans on the mat behind the hip (sitting at the end); hand flat on the mat
    w_mat = curve([(0, 0), (0.13, 0), (0.24, 1), (0.98, 1), (1.20, 0), (2.0, 0)])   # 1: the palm is on the mat
    step = curve([(0, 0), (2.0, 0)])                                    # 0: slapped out beside him, 1: behind the hip
    REACH, PALM_Z = 0.585, 0.045

    def arm_ik(i, side, target, ref):
        ua, fa, ha = ARM[side]
        def res(x):
            a = A[i].copy(); a[ua, 0], a[ua, 1], a[fa, 0] = x
            q, R, o = B.frame(a, beta[i], P[i])
            return list(bd.contact(R, o, 'palm_' + 'lr'[side]) - target) + list(0.03 * (x - ref))
        return least_squares(res, ref, bounds=([-70 * D2R, 0, 0], [170 * D2R, 110 * D2R, 120 * D2R])).x

    for side in (0, 1):
        ua, fa, ha = ARM[side]
        ws, st = w_mat(t - 0.03 * side), step(t - 0.03 * side)
        for i in range(N + 1):
            if ws[i] < 1e-3: continue
            key = np.array([A[i, ua, 0], A[i, ua, 1], A[i, fa, 0]])
            q, R, o = B.frame(A[i], beta[i], P[i]); sh = o[ua]; sgn = np.sign(sh[1])   # (his left is the world's -y)
            # out to the side, 65 deg from the line of the body, as far as the arm reaches; later behind the hip
            r = np.sqrt(max(REACH ** 2 - (sh[2] - PALM_Z) ** 2, 0.05 ** 2))
            out = np.array([sh[0] - r * np.cos(65 * D2R), sh[1] + sgn * r * np.sin(65 * D2R), PALM_Z])
            hip = np.array([P[i, 0] + 0.13, sgn * 0.27, PALM_Z])
            tgt = out + st[i] * (hip - out) + np.array([0, 0, 0.06 * np.sin(np.pi * st[i]) ** 2])   # (lifted while it moves)
            ref = np.array([-20 * D2R, 62 * D2R, 8 * D2R]) * (1 - st[i]) + np.array([-25 * D2R, 16 * D2R, 12 * D2R]) * st[i]
            for _ in range(2):                               # (again, higher, if the hand or forearm would be in the mat)
                x = key + ws[i] * (arm_ik(i, side, tgt, ref) - key)
                a = A[i].copy(); a[ua, 0], a[ua, 1], a[fa, 0] = x
                q, R, o = B.frame(a, beta[i], P[i])
                a[ha, 0] = ws[i] * (1 - np.sin(np.pi * st[i]) ** 2) * flat_hand(R[fa]); q, R, o = B.frame(a, beta[i], P[i])
                low = min((sf.pts[k] @ R[k, 2]).min() + o[k, 2] for k in ARM[side])
                if low >= ARM_CLEAR: break
                tgt = tgt + np.array([0, 0, ARM_CLEAR - low + 0.003])
            A[i, ua, 0], A[i, ua, 1], A[i, fa, 0] = x
        for c in ((ua, 0), (ua, 1), (fa, 0)): A[:, c[0], c[1]] = g(A[:, c[0], c[1]])
        for i in range(N + 1):
            q, R, o = B.frame(A[i], beta[i], P[i])
            A[i, ha, 0] = ws[i] * (1 - np.sin(np.pi * st[i]) ** 2) * flat_hand(R[fa])
        A[:, ha, 0] = g(A[:, ha, 0])

    Q = [pelvis_quat(b) for b in beta]
    P[:, 0] -= P[0, 0]                                       # the clip starts with the pelvis at x = 0
    return t, P, Q, A, beta, dict(body=bd, B=B, sf=sf, u0=u0)


def report(t, P, Q, A, beta, ctx):
    bd, B, sf = ctx['body'], ctx['B'], ctx['sf']
    N = len(t) - 1
    com = np.zeros((N + 1, 3)); low = np.zeros(N + 1); lowseg = [0] * (N + 1); feet = np.zeros(N + 1); ball = np.zeros((N + 1, 3)); armlow = np.zeros(N + 1)
    for i in range(N + 1):
        R, o = bd.fk(P[i], Q[i], A[i]); com[i] = bd.com(R, o)
        z, s = sf.lowest(R, o, segs=[k for k in range(16) if 'foot' not in SEG[k] and 'shank' not in SEG[k]]); low[i], lowseg[i] = z, s
        feet[i] = min(bd.contact(R, o, n)[2] for n in ('heel_l', 'heel_r', 'ball_l', 'ball_r', 'toe_l', 'toe_r'))
        ball[i] = 0.5 * (bd.contact(R, o, 'ball_l') + bd.contact(R, o, 'ball_r'))
        armlow[i] = min((sf.pts[s] @ R[s, 2]).min() + o[s, 2] for s in ARM[0] + ARM[1])
    v = np.gradient(com, DT, axis=0); acc = np.gradient(v, DT, axis=0)
    i = int(np.argmin(low))
    print('first pose: pelvis pitch %.1f deg, pelvis height %.3f, COM %.3f m behind the balls of the feet (+ = further along the track)' % (beta[0] / D2R, P[0, 2], com[0, 0] - ball[0, 0]))
    print('COM velocity at touchdown (%.2f, %.2f) m/s; after 0.1 s (%.2f, %.2f); at the seat (%.2f, %.2f)' % (v[1, 0], v[1, 2], v[12, 0], v[12, 2], v[int(T_SEAT / DT), 0], v[int(T_SEAT / DT), 2]))
    print('COM acceleration: up to %.0f m/s2 upward, %.0f downward (free fall is -9.8), %.0f against the travel' % (acc[2:-2, 2].max(), acc[2:-2, 2].min(), acc[2:-2, 0].min()))
    print('lowest skin point except feet and shanks: %.3f m at %.2f s (%s); arms %.3f; soles down to %.3f m' % (low[i], t[i], SEG[lowseg[i]], armlow.min(), feet.min()))
    print('u0 %.3f' % ctx['u0'])
    print('arms under 0:', ' '.join('%.2f:%.3f' % (t[k], armlow[k]) for k in range(0, N + 1, 3) if armlow[k] < 0.002))
    print('balls of the feet move %.4f m along the track; pelvis ends %.3f m behind them, %.3f high' % (np.ptp(ball[:, 0]), P[-1, 0] - ball[-1, 0], P[-1, 2]))
    for nm, sg in (('hip', 'thigh_l'), ('knee', 'shank_l'), ('ankle', 'foot_l'), ('lumbar', 'abdomen'), ('shoulder', 'upperarm_l'), ('sho abd', 'upperarm_l'), ('elbow', 'forearm_l'), ('wrist', 'hand_l')):
        c = 1 if nm == 'sho abd' else 0
        print('  %-8s' % nm, ' '.join('%4.0f' % (A[k, S[sg], c] / D2R) for k in range(0, N + 1, 12)))
    print('  %-8s' % 'pitch', ' '.join('%4.0f' % (beta[k] / D2R) for k in range(0, N + 1, 12)))
    print('  %-8s' % 'pelvis z', ' '.join('%4.2f' % P[k, 2] for k in range(0, N + 1, 12)))
    if '--debug' in sys.argv:
        for k in range(0, N + 1, 6):
            print('   t %.2f  COM v (%5.2f %5.2f)  a (%6.1f %6.1f)  pelvis v (%5.2f %5.2f)  low %.3f %s' % (t[k], v[k, 0], v[k, 2], acc[k, 0], acc[k, 2], *np.gradient(P, DT, axis=0)[k, [0, 2]], low[k], SEG[lowseg[k]]))
    rate = np.abs(np.gradient(A, DT, axis=0)).max(axis=(0, 2)) / D2R
    print('fastest joints (deg/s):', ', '.join('%s %.0f' % (SEG[k], rate[k]) for k in np.argsort(-rate)[:5]))


def write_tab(path, name, P, Q, A, T):
    with open(path, 'w') as f:
        f.write('tumble-clip/2 %s\nphase feet %.5f %d\n' % (name, T, len(P)))
        for p, q, a in zip(P, Q, A):
            f.write(' '.join('%.6f' % v for v in list(p) + list(q) + list(np.asarray(a).reshape(-1))) + '\n')


if __name__ == '__main__':
    out = sys.argv[sys.argv.index('--out') + 1] if '--out' in sys.argv else OUT
    os.makedirs(out, exist_ok=True)
    t, P, Q, A, beta, ctx = build()
    report(t, P, Q, A, beta, ctx)
    Qa = np.array(Q)
    for i in range(1, len(Qa)):
        if np.dot(Qa[i], Qa[i - 1]) < 0: Qa[i] = -Qa[i]
    write_clip(out + 'fall_over.json', 'fall_over', DT, dict(feetDown=0.0, seat=T_SEAT, end=T_END), P, Qa, A, extra=dict(floor=np.zeros(len(t))),
               meta=dict(source='made by hand, no video example: the first pose is the engine\'s double_layout__landing turned %g deg further over; '
                                'he sits down behind his feet, rocks back with the arms out and sits up; the balls of the feet stay where they came down' % OVER))
    write_tab(out + 'exit_over__landing.clip', 'fall_over', P, Qa, A, T_END)
    print('wrote', out + 'fall_over.json', 'and', out + 'exit_over__landing.clip')
