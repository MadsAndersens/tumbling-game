"""Double back tuck clip from the 2026 Worlds final (video 223.6-225.5 s): takeoff out of a flic, two tucked
saltos, kick-out, landing.

Side-view features of every frame from both estimators -> one robust smooth curve per feature over time ->
joint angles on the engine skeleton -> root from planted feet in contact, free-fall centre of mass and constant
angular momentum in flight. Hands are put on the shins by inverse kinematics while the tuck is held.

    python3 dbt.py [out.json]     the clip as filmed: lands and stands (out/dbt_v3.json)
    python3 dbt.py --ends         the four ways it goes on in the middle of a pass (out/double_back_tuck_<end>.json)

The video only has this double back as the last skill of a pass. The exits keep its takeoff and flight and come
down in the first frame of the clip that follows (END), as the other doubles do."""
import sys, json
import numpy as np
from paths import ANIM, DATA, OUT, CLIPS
sys.path.insert(0, ANIM + 'scripts')
from fit import D2R
from clip import *
from skill import *
from tumble_body import S, G
import world

# instants in the clip's own clock (s; frame n of the 223.6 s cut is at world.times('dbt')[n]):
# feet reach the track 0.233, leave it 0.333 (free-fall fit of the centre of mass: 0.331), land 1.608
T_TD, T_TO, T_LAND, T_END = 0.233, 0.333, 1.608, 1.94
# what the clip ends in when he goes on: the first frame of the clip that follows
END = dict(link='double_back_tuck',            # the block for the next salto
           whip='whip_after_double_layout',    # the more upright landing of a double that goes on into a whip
           short='whip_after_short',           # too little rotation: chest low, feet ahead; a high, unsteady whip follows
           over='handspring_after_over')       # too much rotation: leaning back; a low back handspring follows
# ... and a clip that already comes down into that frame: the way down is taken from its last frames
# (whip_to_salto: the snap-down traced from real whips; the double straight's endings: its traced landing into a whip)
APPROACH = dict(link='whip_to_salto', whip='double_layout_to_whip', short='double_layout_short', over='double_layout_over')
VX_ON = 3.2      # speed along the track when he goes on (m/s): the filmed one, a last skill, has 2.25; the traced doubles that go on have 3.2-3.5
KEYS = ['trunkU', 'hipT', 'knee', 'sho', 'elb', 'headT', 'pelT', 'abdT', 'thxT', 'ank', 'wri']


def load():
    t = world.times('dbt', 50)
    F, yaw = load_features('dbt', range(3, 50), [W + 'sf_wd_%d.json' % i for i in range(3)], W + 'dbt.json', t)
    return F, yaw


if __name__ == '__main__' and '--ends' not in sys.argv:
    F, yaw = load()
    ty, yy, cf = yaw
    print('view yaw deg per SAM frame:', np.round(np.degrees(yy), 0))
    print('yaw trend deg at t=0.2, 1.0, 1.9:', [round(float(np.degrees(cf[0] + cf[1] * x)), 1) for x in (0.2, 1.0, 1.9)])
    curves, data = fit_curves(F, KEYS, 0.12, 1.96, h=0.04, lam=0.5)
    plot_curves(curves, data, OUT + 'sheets/dbt_fit.png', marks=(T_TD, T_TO, T_LAND))


def build(curves, out=None, verbose=True, vx=2.25, v_in=(6.3, -1.7), knee_apart=7.0, pointed=48, grip=(0.20, 0.055, 0.03),
          hold=(0.52, 0.61, 1.13, 1.25), elbow_out=0.10, sho_gain=1.0, arms_up=28.0, elbow_in=8.0, name='double_back_tuck', tail=True,
          end='stand', join=0.24, join_arm=0.20):
    """end: 'stand' (the landing as filmed and the frames after it) or a key of END: the clip then stops at the
    touchdown, in the first frame of the clip that follows. Takeoff, tuck and kick-out stay as filmed; over the last
    `join` s of the flight (`join_arm` s for the arms) the body goes over into the way the APPROACH clip comes down
    into that frame, so it arrives with that clip's joint speeds, and the somersault ends at its lean."""
    dt = 1 / 120
    nxt = None
    if end != 'stand':
        fr = json.load(open(CLIPS + END[end] + '.json'))['frames'][0]
        nxt = (np.array(fr['a'], float), float(quat_pitch(fr['q'])))
        tail = False
    NC = int(round((T_TO - T_TD) / dt))
    NF = int(round((T_LAND - T_TO) / dt))
    NT = int(round((T_END - T_LAND) / dt)) if tail else 0
    N = NC + NF + NT
    i1, i2 = NC, NC + NF
    tt = T_TD + dt * np.arange(N + 1)
    ev = lambda k: curves[k](tt)
    knee = ev('knee')
    # straight legs where the frames show them straight (takeoff and the reach for the floor): the estimators
    # keep 15-25 deg of bend there
    kb = 10 + 12 * np.exp(-0.5 * ((tt - 0.36) / 0.05) ** 2) + 8 * np.exp(-0.5 * ((tt - 1.54) / 0.05) ** 2)
    knee = np.array([debend(knee[j], kb[j] * D2R, 60 * D2R) for j in range(N + 1)])
    # arms: both estimators read 125-130 deg at takeoff where the frames show the arms nearly overhead
    sho = ev('sho') * sho_gain + arms_up * D2R * np.exp(-0.5 * ((tt - 0.345) / 0.045) ** 2)
    # elbows: straight-ish at touchdown as in the landing of the element before (the blurred frames read 40 deg)
    elb = debend(ev('elb'), 15 * D2R, 60 * D2R)
    w0 = smooth((tt - T_TD) / 0.09)
    elb = w0 * elb + (1 - w0) * np.minimum(elb, elbow_in * D2R)
    Fq = dict(trunk=ev('trunkU'), hipT=ev('hipT'), knee=knee, sho=sho, elb=elb,
              headT=ev('headT'), pelT=ev('pelT'), abdT=ev('abdT'), thxT=ev('thxT'), wri=np.zeros(N + 1), ank=np.zeros(N + 1))
    Fq['trunk'] = Fq['trunk'] - 2 * np.pi * np.round(Fq['trunk'][0] / (2 * np.pi))
    B = Builder()
    A = np.zeros((N + 1, 16, 3)); BP = np.zeros(N + 1)
    wt = smooth((knee - 50 * D2R) / (50 * D2R))                 # knees apart with the knee bend
    for j in range(N + 1):
        A[j], BP[j] = sagittal_pose({k: v[j] for k, v in Fq.items()}, hip_abd=-0.04 + wt[j] * (knee_apart * D2R + 0.04))
    BP0 = BP.copy()
    # hands on the shins while the tuck is held
    h = smooth((tt - hold[0]) / (hold[1] - hold[0])) * (1 - smooth((tt - hold[2]) / (hold[3] - hold[2])))
    tgt = shin_point(B.body, *grip)
    x = None
    miss = []
    for j in range(N + 1):
        if h[j] <= 0:
            x = None
            continue
        b, d = arm_to_point(B.body, A[j], tgt, elbow_out=elbow_out, x0=x)
        x = np.array([b[S['upperarm_l'], 0], b[S['upperarm_l'], 1], b[S['upperarm_l'], 2], b[S['forearm_l'], 0]])
        miss.append(d)
        for s_ in 'lr':
            for sg in ('upperarm_', 'forearm_'):
                A[j][S[sg + s_]] = (1 - h[j]) * A[j][S[sg + s_]] + h[j] * b[S[sg + s_]]
    wj = np.zeros((N + 1, 16, 1)); AP = np.zeros((N + 1, 16, 3))
    if nxt:
        # going on: the last part of the flight goes over into the way the approach clip comes down into the next pose
        ap = json.load(open(CLIPS + APPROACH[end] + '.json'))
        assert abs(ap['dt'] - dt) < 1e-9
        il = int(round(ap['events']['land'] / dt))
        assert np.abs(np.array(ap['frames'][il]['a'], float) - nxt[0]).max() < 1e-6, 'the approach clip does not end in the pose of the next clip'
        arm = [S[n_ + s_] for n_ in ('upperarm_', 'forearm_', 'hand_') for s_ in 'lr']
        nj = int(np.ceil(max(join, join_arm) / dt))
        assert h[i2 - nj:].max() <= 0, 'the hands are still on the shins when the way into the next pose starts'
        for k in range(nj + 1):                               # frames before the touchdown
            j = i2 - k
            AP[j] = np.array(ap['frames'][il - k]['a'], float)
            wj[j] = smooth(1 - k * dt / join); wj[j][arm] = smooth(1 - k * dt / join_arm)
            A[j] = A[j] + wj[j] * ((AP[j] - A[j] + np.pi) % (2 * np.pi) - np.pi)
        assert np.abs(A[i2] - nxt[0]).max() < 1e-9, 'a joint of the exit pose is a whole turn off'
        BP[i2] = nxt[1] + 2 * np.pi * np.round((BP[i2] - nxt[1]) / (2 * np.pi))
    # feet: flat at touchdown, heel rising to takeoff, pointed in flight [GUESS: how far, see README], flat for the landing and after it
    bsh = np.array([shank_pitch(A[j], BP[j]) for j in range(N + 1)])
    s = np.arange(NC + 1) / NC
    foot_c = (4 * (1 - smooth(s / 0.4)) + 18 * smooth((s - 0.4) / 0.6)) * D2R
    ank = np.zeros(N + 1)
    ank[:NC + 1] = np.clip(foot_c - bsh[:NC + 1], -30 * D2R, 58 * D2R)
    land_a = np.clip(0 * D2R - bsh[i2], -30 * D2R, 40 * D2R)
    for j in range(1, NF + 1):
        w_in = smooth(j * dt / 0.08); w_out = smooth((NF - j) * dt / 0.14)
        a_ = (1 - w_in) * ank[NC] + w_in * pointed * D2R
        ank[NC + j] = w_out * a_ + (1 - w_out) * land_a
        if nxt:                                               # ... or as the approach clip sets them down
            ank[NC + j] = a_ + wj[NC + j][S['foot_l'], 0] * (AP[NC + j][S['foot_l'], 0] - a_)
    for j in range(i2 + 1, N + 1):
        ank[j] = np.clip(-bsh[j], -35 * D2R, 40 * D2R)
    for j in range(N + 1):
        A[j][S['foot_l'], 0] = A[j][S['foot_r'], 0] = ank[j]
    # root: feet contact, free fall, feet contact. Both contacts are joined to the flight without a jump in the
    # centre of mass velocity (the track and the landing mat give under the feet).
    P = np.zeros((N + 1, 3)); COM = np.zeros((N + 1, 3)); floor = np.zeros(N + 1)
    c_to = B.plant_feet(A[NC], BP[NC], 0.0) + B.com_rel(A[NC], BP[NC])
    Tf = NF * dt
    c_land_rel = B.plant_feet(A[i2], BP[i2], 0.0) + B.com_rel(A[i2], BP[i2])
    x_land = c_to[0] + vx * Tf - c_land_rel[0]
    cb, v0 = ballistic(c_to, c_land_rel + np.array([x_land, 0, 0]), Tf, NF)
    v_land = np.array([v0[0], v0[2] - G * Tf])
    foot_all = np.zeros(N + 1); foot_all[:NC + 1] = foot_c
    Pc, dz, BP, s1 = settle_contact(B, A, BP, 0.0, 0, NC, np.array(v_in), v0[[0, 2]], dt, foot_c=foot_c)
    P[:NC + 1] = Pc; COM[:NC + 1] = s1['com']; floor[:NC + 1] = dz
    BP_meas = BP.copy()
    BP, Lc, Lm = momentum_pitch(B, A, BP, i1, i2, dt)
    for j in range(1, NF + 1):
        COM[NC + j] = cb[j]
        P[NC + j] = cb[j] - B.com_rel(A[NC + j], BP[NC + j])
    s2 = None
    if NT:
        Pt, dz2, BP, s2 = settle_contact(B, A, BP, x_land, i2, N, v_land, None, dt, foot_c=np.zeros(NT + 1), ank_lim=(-40, 40), tau=0.05)
        P[i2:] = Pt; COM[i2:] = s2['com']; floor[i2:] = dz2
    for j in range(N + 1):
        for s_ in 'lr':
            ft = forearm_turn(A[j][S['upperarm_' + s_], 0])
            A[j][S['forearm_' + s_], 2] = ft
    if nxt:
        for s_ in 'lr':                                  # the forearm's turn goes over into the approach clip's as well
            k = S['forearm_' + s_]
            for j in range(i2 - nj, i2 + 1):
                A[j][k, 2] += wj[j][k, 0] * ((AP[j][k, 2] - A[j][k, 2] + np.pi) % (2 * np.pi) - np.pi)
        assert np.abs(A[i2] - nxt[0]).max() < 1e-9
        A[i2] = nxt[0].copy()
    Q = [pelvis_quat(BP[j]) for j in range(N + 1)]
    events = dict(feetDown=0.0, takeoff=NC * dt, shapeIn=round(hold[1] - T_TD, 3), shapeOut=round(hold[2] - T_TD, 3), land=i2 * dt)
    if tail:
        events['end'] = N * dt
    info = dict(BP=BP, BP_meas=BP_meas, L=Lc, Lm=Lm, v0=v0, COM=COM, x_land=x_land, tt=tt, miss=miss, h=h, floor=floor)
    if verbose:
        print('frames', N + 1, 'events', events)
        print('takeoff contact: on a rigid floor the centre of mass would start at %s and end at %s m/s; set to %s and %s; track gives %.3f m' % (
            np.round(s1['v_rigid'][0][[0, 2]], 2), np.round(s1['v_rigid'][1][[0, 2]], 2), np.round(s1['v_set'][0][[0, 2]], 2), np.round(s1['v_set'][1][[0, 2]], 2), -s1['dip']))
        if s2:
            print('landing: rigid floor start %s; set to %s; mat gives %.3f m' % (np.round(s2['v_rigid'][0][[0, 2]], 2), np.round(s2['v_set'][0][[0, 2]], 2), -s2['dip']))
        print('lean change in the contacts (deg): takeoff max %.1f, landing max %.1f' % (np.abs(BP - BP0)[:NC + 1].max() / D2R, np.abs(BP - BP0)[i2:].max() / D2R if NT else 0))
        print('flight: v0 %s  landing vz %.2f  peak COM %.2f m  length %.2f m' % (np.round(v0, 2), v0[2] - G * Tf, COM[:, 2].max(), COM[i2, 0] - COM[NC, 0]))
        print('angular momentum: constant %.1f; along the measured pitch mean %.1f sd %.1f (min %.1f max %.1f)' % (Lc, Lm.mean(), Lm.std(), Lm.min(), Lm.max()))
        d = (BP - BP_meas)[i1:i2 + 1] / D2R
        print('consistent minus measured pitch (deg) every 0.1 s:', np.round(d[::12], 0))
        print('hand to shin miss (m) while the tuck is held: max %.3f' % (max([m_ for m_, w_ in zip(miss, h[h > 0]) if w_ > 0.99] or [0])))
        mf = []
        for j in range(N + 1):
            q, R, o = B.frame(A[j], BP[j], P[j]); hh, bb, t_ = B.foot_pts(R, o); mf.append(min(hh[2], bb[2]))
        print('lowest foot point in flight %.3f m at frame %d' % (min(mf[NC + 1:i2]), NC + 1 + int(np.argmin(mf[NC + 1:i2]))))
        print('pelvis pitch deg every 0.1 s', np.round(BP[::12] / D2R, 0))
        for nm, sg, c_ in (('hip', 'thigh_l', 0), ('hip abd', 'thigh_l', 1), ('knee', 'shank_l', 0), ('ankle', 'foot_l', 0), ('shoulder', 'upperarm_l', 0),
                           ('sho abd', 'upperarm_l', 1), ('sho rot', 'upperarm_l', 2), ('elbow', 'forearm_l', 0), ('lumbar', 'abdomen', 0), ('thoracic', 'thorax', 0), ('neck', 'head', 0)):
            print('%-9s' % nm, np.round(A[::12, S[sg], c_] / D2R, 0))
    if out:
        src = '2026 Worlds men final, video 223.8-225.5 s, SAM 3D Body + RTMPose, side-view reconstruction; hands placed on the shins'
        if nxt:
            src += '; the last %.2f s go over into the way %s comes down into the first frame of %s (made by hand: the video has no double back tuck that goes on)' % (join, APPROACH[end], END[end])
        write_clip(out, name, dt, events, P, Q, A, extra=dict(floor=floor),
                   meta=dict(source=src, flight_v0=[round(float(v), 3) for v in v0], angular_momentum=round(float(Lc), 2), length=round(float(COM[i2, 0] - COM[NC, 0]), 3)))
    return P, Q, A, info


if __name__ == '__main__':
    F, yaw = load()
    curves, data = fit_curves(F, KEYS, 0.12, 1.96, h=0.04, lam=0.5, per_key=dict(sho=dict(lam=0.15), knee=dict(lam=0.25), hipT=dict(lam=0.25)))
    if '--ends' in sys.argv:
        for e in END:
            nm = 'double_back_tuck_' + ('to_' + e if e in ('link', 'whip') else e)
            print('\n==', nm)
            build(curves, out=OUT + '%s.json' % nm, name=nm, end=e, vx=VX_ON)
    else:
        plot_curves(curves, data, OUT + 'sheets/dbt_fit.png', marks=(T_TD, T_TO, T_LAND))
        build(curves, out=sys.argv[1] if len(sys.argv) > 1 else OUT + 'dbt_v3.json')
