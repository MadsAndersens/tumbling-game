"""Back tuck and back pike from Mads's video 'Baglaens salto - Udfoerelse' (25 fps, real speed: a free-fall fit of
the whole-body centre of mass gives g = 8.4-8.6 m/s2 at 249 px per metre). The video shows three standing back
saltos on a sprung track: tucked (frames 26-80), piked (200-252) and stretched (315-368).

What the video gives is the shape in the air: how fast the knees come up, how tight the tuck or pike is and for how
long, the kick-out, the arms. What it cannot give is the takeoff, because in the game a salto is punched out of a
handspring or whip and not jumped from standing. So the clip starts as every salto of the game does, in the block of
double_back_tuck.json (its contact frames as they are), and goes over into the filmed shape during the first
tenth of a second in the air. The standing version lands like back_layout (feet 0.4 m ahead of the centre of mass),
the exits come down into the next clip's first frame the way a whip does (see salto.py).

Side-view features of every frame from both estimators -> one robust smooth curve per feature over the time from
takeoff -> joint angles -> root: planted feet in the contact, free-fall centre of mass and constant angular momentum
in the air."""
import sys, json
import numpy as np
from paths import DATA as W, OUT, ANIM, CLIPS
sys.path.insert(0, ANIM + 'scripts'); sys.path.insert(0, ANIM + 'twist')
from fit import D2R
from clip import *
from skill import load_features, unwrap_sources, Curve, smooth, plot_curves, arm_to_point, shin_point
from tumble_body import S, G
from salto import DBT, WHIP, APPROACH, NC, NT, DT, TAU, root_quat, solve_rotation, heel_raise, level_ankles, chord_pitch

# shape: (number in the video, tracked frames, (takeoff, landing) in video frames, read off zoomed stills of the feet)
REPS = dict(tuck=(1, (26, 80), (47.2, 70.1)), pike=(2, (200, 252), (214.7, 235.8)), stretched=(3, (315, 368), (334.8, 355.6)))
SAM_FILES = [W + f for f in ('sf_m_B.json', 'sf_m_C.json', 'sf_Crem.json')]
KEYS = ['hipT', 'knee', 'sho', 'elb', 'headT', 'pelT', 'abdT', 'thxT']
FIT = dict(hipT=dict(lam=0.2), knee=dict(lam=0.2), sho=dict(lam=0.2), elb=dict(lam=0.6), headT=dict(lam=0.8), pelT=dict(lam=0.8), abdT=dict(lam=0.8), thxT=dict(lam=0.8),
           trunkP=dict(lam=0.3, c=12 * D2R))


def measured(shape, yaw=None):
    """Feature rows of one salto ('tr' = time from takeoff, s; 'trunkP' = unwrapped pitch of the hip->shoulder chord,
    within half a turn of 0 at the takeoff) and its flight time."""
    r, (a, b), (to, ld) = REPS[shape]
    F, yw = load_features('tuckm', range(a, b + 1), SAM_FILES, W + 'tuckm_r%d.json' % r, np.arange(700) / 25.0, mirror=True, yaw_deg=yaw)
    tu = unwrap_sources(F)
    i0 = int(np.argmin([abs(f['t'] - to / 25.0) for f in F]))
    tu = tu - 2 * np.pi * np.round(tu[i0] / (2 * np.pi))
    for f, x in zip(F, tu):
        f['tr'] = f['t'] - to / 25.0; f['trunkP'] = float(x)
    return F, (ld - to) / 25.0


def curves(shape, t0=-0.24, pad=0.32, h=0.04):
    """{key: function of the time from takeoff}, the samples behind each curve, the flight time."""
    F, T = measured(shape)
    tt = np.array([f['tr'] for f in F]); src = np.array([f['src'] for f in F])
    out, data = {}, {}
    for k in KEYS + ['trunkP']:
        wk = 'trunk' if k == 'trunkP' else k
        m = np.array([k in f for f in F])
        y = np.array([f.get(k, 0.0) for f in F])
        w = np.clip(np.array([f['w'].get(wk, 0.0) if k in f else 0.0 for f in F]), 0.05, 1)
        out[k] = Curve(tt[m], y[m], w[m], t0, T + pad, **dict(dict(h=h, lam=0.5), **FIT.get(k, {})))
        data[k] = (tt[m], y[m], src[m])
    return out, data, T



# hands: start to reach for the legs / are on them / start to let go / are off (s from takeoff, read off the stills)
HOLD = dict(tuck=(0.15, 0.23, 0.39, 0.47), pike=(0.30, 0.40, 0.52, 0.60))


def pike_grip(t):
    """In the pike the hands come onto the lower shins and slide up to the back of the knees as the body opens
    (both estimators, and the stills)."""
    u = float(smooth((t - 0.40) / 0.14))
    return (0.62 - 0.52 * u, 0.06, 0.03 - 0.07 * u)


# where the palms sit on the shank: fraction from knee to ankle, m to the outside, m to the front (or a function of
# the time from takeoff that returns the three)
GRIP = dict(tuck=(0.20, 0.055, 0.03), pike=pike_grip)
NAMES = dict(tuck='back_tuck', pike='back_pike')
SRC = dict(tuck="Mads's video 'Baglaens salto - Udfoerelse', 1.04-3.20 s: standing back tuck; SAM 3D Body + RTMPose, side view. Shape in the air as filmed; takeoff = the block of double_back_tuck; hands placed on the shins",
           pike="Mads's video 'Baglaens salto - Udfoerelse', 8.00-10.08 s: standing back pike; SAM 3D Body + RTMPose, side view. Shape in the air as filmed; takeoff = the block of double_back_tuck; hands placed on the calves")


def build(shape='tuck', out=None, clipname=None, vx=2.7, v_in=(6.3, -1.7), pointed=48, verbose=True, end='stand', join=0.36, join_arm=0.20, speed=1.0,
          land_like=OUT + 'back_layout_v1.json', land_blend=0.20, tail_blend=0.25, start_blend=0.12, knee_apart=7.0, elbow_out=0.10, roll=(0.5, 38.0),
          lean=0.0, hold=None, grip=None, block_rate=1.0, block=OUT + 'back_layout_v1.json'):
    """Clip for the tucked or the piked salto.
    end: 'stand' (landing and the frames after it), 'link' (ends at the touchdown in the first frame of
    double_back_tuck, the block of the next salto) or 'whip' (ends in the first frame of whip.json); for the last two
    the last `join` s of the flight (`join_arm` s for the arms) go over into the way a whip comes down into that pose.
    speed: the flight lasts speed * the filmed time and everything in it happens that much sooner.
    land_like: standing clip whose touchdown is taken over (lean and the bend of legs, hips, spine, head; the arms stay
    this skill's own); None = the filmed landing.
    start_blend: time after the takeoff over which the block's own early flight goes over into the filmed shape.
    lean: extra forward lean of the whole body at the takeoff (deg), growing through the contact.
    block: the clip whose takeoff contact is used (it starts in the first frame of double_back_tuck, as every salto of
    the game). Default: the plain layout's, filmed out of a handspring: straight and upright with the arms by the ears,
    the set that a tuck is taught with.
    block_rate: how fast the block's own motion (trunk coming up, arms swinging up) still runs as the feet leave, as a
    share of the filmed one. A layout leaves the floor with more angular momentum than a tuck needs; with a share
    below 1 the same block is finished earlier and held, so the body leaves with less."""
    nt = NT if end == 'stand' else 0
    tgt = None if end == 'stand' else (DBT if end == 'link' else WHIP)['frames']
    hold = hold or HOLD[shape]; grip = grip or GRIP[shape]
    B = Builder(); body = B.body
    cu, data, T = curves(shape)
    NF = int(round(speed * T / DT)); N0 = NC + NF; N = N0 + nt
    tr = np.r_[np.zeros(NC), np.arange(NF + 1) * (T / NF), np.full(nt, T)]      # the video's time from takeoff per frame
    dA = np.array([f['a'] for f in DBT['frames']], float); dP = np.unwrap([quat_pitch(f['q']) for f in DBT['frames']])
    A = np.zeros((N + 1, 16, 3)); BP = np.zeros(N + 1); REL = np.zeros(N + 1)
    # ---- contact: the block of the double back
    bk = json.load(open(block))['frames']
    assert abs(json.load(open(block))['events']['takeoff'] - NC * DT) < 1e-9
    bA = np.array([f['a'] for f in bk], float); bP = np.unwrap([quat_pitch(f['q']) for f in bk])
    assert np.abs(bA[0] - dA[0]).max() < 1e-6 and abs(bP[0] - dP[0]) < 1e-6, 'the block does not start in the first frame of double_back_tuck'
    u_ = np.clip((np.arange(NC + 1) - 1) / (NC - 1.0), 0, 1)
    wj = (NC - 1.0) * (u_ + (1 - block_rate) * (u_ ** 2 - u_ ** 3)) + np.minimum(np.arange(NC + 1), 1)      # the block's own frame shown at each frame
    for j in range(NC + 1):
        i0 = min(int(np.floor(wj[j])), NC - 1); fr = wj[j] - i0
        A[j] = (1 - fr) * bA[i0] + fr * bA[i0 + 1]; BP[j] = (1 - fr) * bP[i0] + fr * bP[i0 + 1] + lean * D2R * u_[j] ** 2
    rate0 = block_rate * (3 * bA[NC] - 4 * bA[NC - 1] + bA[NC - 2]) / (2 * DT)       # joint speeds as the feet leave
    rate0[[S['foot_l'], S['foot_r']]] = 0
    # ---- flight: the filmed shape
    knee = debend(cu['knee'](tr), 12 * D2R, 50 * D2R)
    elb = debend(cu['elb'](tr), 15 * D2R, 60 * D2R)
    wt = smooth((knee - 50 * D2R) / (50 * D2R))                 # knees apart with the knee bend
    for j in range(NC + 1, N0 + 1):
        t = tr[j]
        f = dict(trunk=0.0, hipT=float(cu['hipT'](t)), knee=knee[j], sho=float(cu['sho'](t)), elb=elb[j], headT=float(cu['headT'](t)),
                 pelT=float(cu['pelT'](t)), abdT=float(cu['abdT'](t)), thxT=float(cu['thxT'](t)), ank=0.0, wri=0.0)
        a, REL[j] = sagittal_pose(f, hip_abd=-0.04 + wt[j] * (knee_apart * D2R + 0.04))
        w = smooth(t / start_blend)
        if w < 1:                                          # out of the takeoff pose, with the speeds the joints leave the floor with
            a = (1 - w) * (bA[NC] + rate0 * 0.06 * np.tanh(t / 0.06)) + w * a
        A[j] = a
    arm = [S[n_ + s_] for n_ in ('upperarm_', 'forearm_', 'hand_') for s_ in 'lr']
    # ---- an exit: the end of the flight goes over into the way a whip comes down into the next clip's first frame
    if tgt:
        ap = APPROACH[end]['frames']; nl = len(ap) - 1
        at = np.array(tgt[0]['a'], float)
        assert np.abs(np.array(ap[nl]['a'], float) - at).max() < 1e-6, 'the approach clip does not end in the pose of the next clip'
        for j in range(NC + 1, N0 + 1):
            k = N0 - j
            if k * DT < join and k < nl:
                d = np.array(ap[nl - k]['a'], float) - A[j]
                w = np.full((16, 1), smooth(1 - k * DT / join)); w[arm] = smooth(1 - k * DT / join_arm)
                A[j] = A[j] + w * ((d + np.pi) % TAU - np.pi)
        assert np.abs(A[N0] - at).max() < 1e-6, 'the exit pose is a whole turn off in some joint'
        A[N0] = at
        p_land = float(quat_pitch(tgt[0]['q']))
    elif land_like:
        rc = json.load(open(land_like)); ir = int(round(rc['events']['land'] / DT))
        d = np.array(rc['frames'][ir]['a'], float) - A[N0]; d[arm] = 0
        d = (d + np.pi) % TAU - np.pi
        for j in range(NC + 1, N0 + 1):
            A[j] = A[j] + smooth(1 - (N0 - j) * DT / land_blend) * d
        p_land = float(quat_pitch(rc['frames'][ir]['q']))
    else:
        p_land = float(cu['trunkP'](T)) + REL[N0]
    # ---- hands on the legs while the shape is held (after the blends above, so that they stay on the legs as placed there)
    h = smooth((tr - hold[0]) / (hold[1] - hold[0])) * (1 - smooth((tr - hold[2]) / (hold[3] - hold[2])))
    h[:NC + 1] = 0; h[N0 + 1:] = 0
    x = None; miss = []
    for j in range(NC + 1, N0 + 1):
        if h[j] <= 0:
            x = None
            continue
        point = shin_point(body, *(grip(tr[j]) if callable(grip) else grip))
        b, d = arm_to_point(body, A[j], point, elbow_out=elbow_out, x0=x)
        x = np.array([b[S['upperarm_l'], 0], b[S['upperarm_l'], 1], b[S['upperarm_l'], 2], b[S['forearm_l'], 0]])
        miss.append((h[j], d))
        for s_ in 'lr':
            for sg in ('upperarm_', 'forearm_'):
                A[j][S[sg + s_]] = (1 - h[j]) * A[j][S[sg + s_]] + h[j] * b[S[sg + s_]]
    # ---- the frames after the landing: the double back's, entered from this landing pose
    il = int(round(DBT['events']['land'] / DT))
    for k in range(1, nt + 1):
        A[N0 + k] = dA[il + k] + (1 - smooth(k * DT / tail_blend)) * (A[N0] - dA[il])
    # ---- feet: on the balls at touchdown as in the block, heels rising to the takeoff, pointed in the air [GUESS: how far, see README], flat to land
    fc0 = heel_raise(B, dA[0], root_quat(float(dP[0])), 'l')
    s_ = np.arange(NC + 1) / NC
    r_ = np.clip((s_ - roll[0]) / (1 - roll[0]), 0, 1)
    kr = roll[2] if len(roll) > 2 else 1.0             # how fast the heel still rises as the toes leave (1 = fastest at the very end, 0 = at rest)
    foot_c = fc0 * (1 - smooth(s_ / .35)) + 3 * D2R * smooth(s_ / .35) + (roll[1] - 3) * D2R * (kr * (3 * r_ ** 2 - r_ ** 3) / 2 + (1 - kr) * smooth(r_))
    for j in range(4):                                 # the first frames keep the double back's own feet
        fd = heel_raise(B, dA[j], root_quat(float(dP[j])), 'l'); u = smooth((j - 1) / 3.0)
        foot_c[j] = (1 - u) * fd + u * foot_c[j]
    fix_c = lambda i, a, P: level_ankles(B, a, root_quat(P), foot_c[i])
    fix_l = lambda i, a, P: level_ankles(B, a, root_quat(P), 0.0, lim=(-40, 40))
    # ---- flight ends, contact, rotation
    Tf = NF * DT; zero = np.zeros(N + 1)
    p1 = p_land - TAU * np.round((p_land - (BP[NC] - TAU)) / TAU)
    for _ in range(2):
        c_to = B.plant_feet(A[NC], BP[NC], 0.0, 0.0, None, 0.0) + B.com_rel(A[NC], BP[NC], 0.0)
        a_l = A[N0].copy()
        if not tgt:
            level_ankles(B, a_l, root_quat(p1), 0.0, lim=(-40, 40)); A[N0] = a_l
        rel = B.plant_feet(a_l, p1, 0.0, 0.0, None, 0.0) + B.com_rel(a_l, p1, 0.0)
        x_land = c_to[0] + vx * Tf - rel[0]
        cb, v0 = ballistic(c_to, rel + np.array([x_land, 0, 0]), Tf, NF)
        Pc, dz, BP, s1 = settle_contact(B, A, BP, 0.0, 0, NC, np.array(v_in), v0[[0, 2]], DT, fix=fix_c, twist=zero, y=0.0)
        p1 = p_land - TAU * np.round((p_land - (BP[NC] - TAU)) / TAU)
    ft, fl_ = A[NC][S['foot_l'], 0], A[N0][S['foot_l'], 0]
    rate = (3 * A[NC][S['foot_l'], 0] - 4 * A[NC - 1][S['foot_l'], 0] + A[NC - 2][S['foot_l'], 0]) / (2 * DT)      # keep the ankle's speed through takeoff
    Tp = 0.07
    for j in range(1, NF):
        u = min(1.0, j * DT / Tp); wo = smooth((NF - j) * DT / .14)
        hm = (2 * u ** 3 - 3 * u ** 2 + 1) * ft + (u ** 3 - 2 * u ** 2 + u) * Tp * rate + (-2 * u ** 3 + 3 * u ** 2) * pointed * D2R
        A[NC + j][S['foot_l'], 0] = A[NC + j][S['foot_r'], 0] = wo * min(hm, 58 * D2R) + (1 - wo) * fl_
    pit, tilt, L, off = solve_rotation(body, A[NC:N0 + 1], BP[NC], p1, np.zeros(NF + 1))
    P = np.zeros((N + 1, 3)); COM = np.zeros((N + 1, 3)); floor = np.zeros(N + 1)
    P[:NC + 1] = Pc; COM[:NC + 1] = s1['com']; floor[:NC + 1] = dz
    BP[NC:N0 + 1] = pit
    for j in range(1, NF + 1):
        R, o = body.fk(np.zeros(3), root_quat(pit[j]), A[NC + j])
        COM[NC + j] = cb[j]; P[NC + j] = cb[j] - body.com(R, o)
    # ---- after the landing
    base = np.array([float(dP[il + k]) for k in range(nt + 1)])
    d0 = p1 - base[0]; d0w = d0 - TAU * np.round(d0 / TAU)
    for k in range(1, nt + 1):
        BP[N0 + k] = base[k] + (p1 - d0w - base[0]) + d0w * (1 - smooth(k * DT / tail_blend))
    v_land = np.array([v0[0], v0[2] - G * Tf])
    s2 = None
    if nt:
        Pt, dz2, BP, s2 = settle_contact(B, A, BP, x_land, N0, N, v_land, None, DT, fix=fix_l, twist=zero, y=0.0, tau=0.05)
        P[N0:] = Pt; COM[N0:] = s2['com']; floor[N0:] = dz2
    for j in range(N + 1):
        for s in 'lr':
            fx, ab = A[j][S['upperarm_' + s], 0], A[j][S['upperarm_' + s], 1]
            elev = np.arccos(np.clip(np.cos(fx) * np.cos(ab), -1, 1))
            A[j][S['forearm_' + s], 2] = forearm_turn(elev if fx < np.pi else np.pi)
    Q = [root_quat(BP[j]) for j in range(N + 1)]
    sc = Tf / T
    ev = dict(feetDown=0.0, takeoff=NC * DT, shapeIn=NC * DT + hold[1] * sc, shapeOut=NC * DT + hold[2] * sc, land=N0 * DT)
    if nt:
        ev['end'] = N * DT
    # angular momentum that the body has about its centre of mass as the feet leave (from the last contact frames)
    fk = lambda j: body.fk(P[j], Q[j], A[j])
    L_to = float(np.mean([body.ang_momentum(fk(j), fk(j + 1), DT)[1] for j in (NC - 2, NC - 1)]))
    info = dict(BP=BP, L=L, L_to=L_to, v0=v0, COM=COM, tr=tr, floor=floor, NF=NF, N0=N0, P=P, Q=Q, A=A, cu=cu, data=data, T=T, miss=miss, h=h)
    if verbose:
        print('== %s: frames %d, flight %.3f s (filmed %.3f), events %s' % (clipname or shape, N + 1, Tf, T, {k: round(v, 3) for k, v in ev.items()}))
        print('   takeoff contact: rigid-floor COM velocity %s -> %s, set %s -> %s; track gives %.3f m' % (
            np.round(s1['v_rigid'][0][[0, 2]], 2), np.round(s1['v_rigid'][1][[0, 2]], 2), np.round(s1['v_set'][0][[0, 2]], 2), np.round(s1['v_set'][1][[0, 2]], 2), -s1['dip']))
        print('   flight: v0 %s, landing vz %.2f, peak COM %.2f m (rise %.2f), length %.2f m; angular momentum %.1f in the air, %.1f as the feet leave' % (
            np.round(v0, 2), v0[2] - G * Tf, COM[:, 2].max(), COM[:, 2].max() - COM[NC, 2], COM[N0, 0] - COM[NC, 0], L, L_to))
        if s2:
            print('   landing: rigid %s, set %s; mat gives %.3f m' % (np.round(s2['v_rigid'][0][[0, 2]], 2), np.round(s2['v_set'][0][[0, 2]], 2), -s2['dip']))
        else:
            print('   ends at the touchdown in the first frame of %s: pelvis %s (that frame: %s), COM velocity %s' % ('double_back_tuck' if end == 'link' else 'whip', np.round(P[N0] - [x_land, 0, 0], 3), np.round(tgt[0]['p'], 3), np.round(v_land, 2)))
        cp = np.unwrap([chord_pitch(body, P[j], Q[j], A[j]) for j in range(N0 + 1)])
        idx = list(range(NC, N0 + 1, 12))
        mp = cu['trunkP'](tr[idx])
        print('   chord pitch, clip  (deg) every 0.1 s of flight:', np.round(cp[idx] / D2R, 0))
        print('   chord pitch, filmed (deg), standing takeoff    :', np.round(mp / D2R, 0))
        print('   chord turn per 0.1 s, clip  :', np.round(np.diff(cp[idx]) / D2R, 0))
        print('   chord turn per 0.1 s, filmed:', np.round(np.diff(mp) / D2R, 0))
        low = []
        for j in range(NC + 4, N0 - 3):
            R, o = body.fk(P[j], Q[j], A[j]); low.append(min(body.contact(R, o, n)[2] for n in ('heel_l', 'ball_l', 'heel_r', 'ball_r')))
        dq = np.array([2 * np.arccos(min(1, abs(np.dot(Q[i], Q[i + 1])))) / D2R / DT for i in range(N)])
        da = np.abs(np.diff(A, axis=0)).max((1, 2)) / D2R / DT
        print('   lowest foot in flight %.2f m; root turn max %.0f deg/s, at takeoff %.0f -> %.0f, at landing %.0f -> %.0f; fastest joint %.0f deg/s at t=%.3f (seg %s)' % (
            min(low), dq.max(), dq[NC - 1], dq[NC], dq[N0 - 1], dq[min(N0, N - 1)], da.max(), da.argmax() * DT, np.unravel_index(np.abs(np.diff(A, axis=0))[da.argmax()].argmax(), (16, 3))))
        full = [d_ for w_, d_ in miss if w_ > 0.99]
        print('   hand to leg miss while held: max %.3f m (%d frames)' % (max(full or [0]), len(full)))
        for nm, sg, c_ in (('hip', 'thigh_l', 0), ('hip abd', 'thigh_l', 1), ('knee', 'shank_l', 0), ('ankle', 'foot_l', 0), ('shoulder', 'upperarm_l', 0), ('sho abd', 'upperarm_l', 1),
                           ('sho rot', 'upperarm_l', 2), ('elbow', 'forearm_l', 0), ('lumbar', 'abdomen', 0), ('thoracic', 'thorax', 0), ('neck', 'head', 0)):
            print('   %-9s' % nm, np.round(A[::6, S[sg], c_] / D2R, 0).astype(int))
        print('   pelvis pitch', np.round(BP[::6] / D2R, 0).astype(int))
    if out:
        write_clip(out, clipname or NAMES[shape], DT, ev, P, Q, A, extra=dict(floor=floor, tw=np.zeros(N + 1)),
                   meta=dict(source=SRC[shape], flight_v0=[round(float(v), 3) for v in v0], angular_momentum=round(float(L), 2), length=round(float(COM[N0, 0] - COM[NC, 0]), 3)))
    return P, Q, A, ev, info


# the set of a single: the layout's block finished early and held (block_rate), a little more upright (lean), heels still
# rising as the toes leave but not at their fastest (roll[2]); with these the body leaves the floor with the angular
# momentum that the filmed shape needs for one somersault (within 12 %)
COMMON = dict(vx=2.7, block_rate=0.3, lean=4.0, roll=(0.5, 38.0, 0.3))
if __name__ == '__main__' and '--fit' not in sys.argv:
    shapes = [a for a in sys.argv[1:] if not a.startswith('--')] or ['tuck', 'pike']
    for shape in shapes:
        if '--ends' in sys.argv:
            L0 = build(shape, verbose=False, **COMMON)[4]['L']            # the standing version's angular momentum
            for end in ('link', 'whip'):
                nm = '%s_to_%s' % (NAMES[shape], end)
                sp = 1.0
                for _ in range(6):                                       # the flight time that needs the same angular momentum
                    Lx = build(shape, verbose=False, end=end, speed=sp, **COMMON)[4]['L']
                    if abs(Lx / L0 - 1) < 0.004: break
                    sp *= Lx / L0
                print('%s: flight %.3f of the filmed time, angular momentum %.1f (standing %.1f)' % (nm, sp, Lx, L0))
                build(shape, out=OUT + '%s.json' % nm, clipname=nm, end=end, speed=sp, **COMMON)
        else:
            build(shape, out=OUT + '%s_v1.json' % NAMES[shape], clipname=NAMES[shape], **COMMON)


if __name__ == '__main__' and '--fit' in sys.argv:
    for shape in [a for a in sys.argv[1:] if not a.startswith('--')] or ['tuck', 'pike']:
        cu, data, T = curves(shape)
        plot_curves(cu, data, OUT + 'sheets/%s_fit.png' % shape, marks=(0, T), cols=3)
        g = np.arange(-0.2, T + 0.3, 0.05)
        print(shape, 'flight %.3f s' % T)
        print('t      ', ' '.join('%5.2f' % x for x in g))
        for k in ['trunkP'] + KEYS:
            tt, y, src = data[k]
            m = (tt > -0.2) & (tt < T + 0.3)
            res = (y - cu[k](tt))[m]
            print('%-7s' % k, ' '.join('%5.0f' % (v / D2R) for v in cu[k](g)), '  residual sd %.1f deg' % (res.std() / D2R))
