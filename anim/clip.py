"""Build clip frames on the engine skeleton from side-view feature curves: joint angles, pelvis pitch,
root from planted feet in contact and a ballistic centre of mass in flight, export and self-checks."""
import json, os
import numpy as np
from tumble_body import Body, S, G, rot_y, rot_z, mat_quat, quat_mat

D2R = np.pi / 180
L_PEL, L_ABD, L_THX = 0.140595, 0.2079, 0.1358   # hip->lumbar, lumbar->thoracic, thoracic->shoulder line (m)


def u(beta):
    return np.array([-np.sin(beta), np.cos(beta)])


def chord_offset(d_pel, d_abd, d_thx):
    """Common pitch offset c so that our hip->shoulder chord keeps the measured chord pitch."""
    v = L_PEL * u(d_pel) + L_ABD * u(d_abd) + L_THX * u(d_thx)
    return -np.arctan2(-v[0], v[1])


def debend(x, bias, full):
    """Remove an estimator's false bend: subtract `bias` at 0, fading to nothing at `full`; never below 0."""
    x = np.asarray(x, float)
    return np.maximum(0.0, x - bias * np.clip(1 - x / full, 0, 1))


def sagittal_pose(f, hip_abd=-0.04, sho_abd=0.0):
    """Joint angles a[16,3] and pelvis pitch from one set of side-view features (rad):
    trunk, hipT, knee, sho, elb, headT, pelT, abdT, thxT, ank, wri."""
    c = chord_offset(f['pelT'], f['abdT'], f['thxT'])
    b_pel = f['trunk'] + f['pelT'] + c
    a = np.zeros((16, 3))
    a[S['abdomen'], 0] = f['abdT'] - f['pelT']
    a[S['thorax'], 0] = f['thxT'] - f['abdT']
    a[S['head'], 0] = f['headT'] - f['thxT'] - c
    for s in 'lr':
        a[S['upperarm_' + s], 0] = f['sho'] + f['thxT'] + c
        a[S['upperarm_' + s], 1] = sho_abd
        a[S['forearm_' + s], 0] = f['elb']
        a[S['hand_' + s], 0] = f.get('wri', 0.0)
        a[S['thigh_' + s], 0] = f['hipT'] + f['pelT'] + c
        a[S['thigh_' + s], 1] = hip_abd
        a[S['shank_' + s], 0] = f['knee']
        a[S['foot_' + s], 0] = f['ank']
    return a, b_pel


def quat_mul(a, b):
    w1, x1, y1, z1 = a; w2, x2, y2, z2 = b
    return np.array([w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2, w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2,
                     w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2, w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2])


def quat_inv(q):
    return np.array([q[0], -q[1], -q[2], -q[3]])


def quat_pow(q, s):
    """Rotation q scaled by s (slerp from the identity)."""
    q = np.array(q, float)
    if q[0] < 0:
        q = -q
    sn = np.linalg.norm(q[1:])
    if sn < 1e-12:
        return np.array([1.0, 0, 0, 0])
    ang = 2 * np.arctan2(sn, q[0]) * s
    return np.r_[np.cos(ang / 2), np.sin(ang / 2) * q[1:] / sn]


def quat_pitch(q):
    """Pitch of the pelvis long axis in the x-z plane (forward lean positive), as used for the clip root."""
    z = quat_mat(q)[:, 2]
    return np.arctan2(-z[0], z[2])


def pelvis_quat(pitch, twist=0.0):
    """q = Rz(pi) * Ry(pitch) * Rz(twist): backward tumbling along +x, body facing -x."""
    return mat_quat(rot_z(np.pi) @ rot_y(pitch) @ rot_z(twist))


def shank_pitch(a, b_pel):
    """Absolute pitch of the shank (mean of both legs), wrapped to (-pi, pi]."""
    x = b_pel - 0.5 * (a[S['thigh_l'], 0] + a[S['thigh_r'], 0]) + 0.5 * (a[S['shank_l'], 0] + a[S['shank_r'], 0])
    return (x + np.pi) % (2 * np.pi) - np.pi


class Builder:
    def __init__(self, body=None):
        self.body = body or Body()

    def frame(self, a, b_pel, p=(0, 0, 0), twist=0.0, pre=None):
        # pre: residual rotation of the pelvis against the sagittal frame (side tilt / twist of a joined pose),
        # applied in the body frame so that the somersault axis stays across the track
        q = pelvis_quat(b_pel, twist)
        if pre is not None:
            q = quat_mul(q, pre)
        R, o = self.body.fk(np.asarray(p, float), q, a)
        return q, R, o

    def foot_pts(self, R, o):
        b = self.body
        g = lambda n: 0.5 * (b.contact(R, o, n + '_l') + b.contact(R, o, n + '_r'))
        return g('heel'), g('ball'), g('toe')

    def hand_pts(self, R, o):
        b = self.body
        return 0.5 * (b.contact(R, o, 'palm_l') + b.contact(R, o, 'palm_r'))

    def plant_feet(self, a, b_pel, x_ball, twist=0.0, pre=None, y=None):
        """Pelvis position with the balls of the feet (their mean) at x_ball and the lowest heel/ball point of
        either foot on the floor. y: where the mean of the balls should be sideways (None: pelvis at y=0)."""
        q, R, o = self.frame(a, b_pel, (0, 0, 0), twist, pre)
        b = self.body
        pts = {n: b.contact(R, o, n) for n in ('heel_l', 'heel_r', 'ball_l', 'ball_r')}
        ball = 0.5 * (pts['ball_l'] + pts['ball_r'])
        z = -min(v[2] for v in pts.values())
        return np.array([x_ball - ball[0], 0.0 if y is None else y - ball[1], z])

    def plant_hands(self, a, b_pel, x_palm, twist=0.0, pre=None):
        """Pelvis position with the palms (their mean) at x_palm and the lower palm on the floor."""
        q, R, o = self.frame(a, b_pel, (0, 0, 0), twist, pre)
        b = self.body
        pl, pr = b.contact(R, o, 'palm_l'), b.contact(R, o, 'palm_r')
        return np.array([x_palm - 0.5 * (pl[0] + pr[0]), 0.0, -min(pl[2], pr[2])])

    def com_rel(self, a, b_pel, twist=0.0, pre=None):
        q, R, o = self.frame(a, b_pel, (0, 0, 0), twist, pre)
        return self.body.com(R, o)


def ballistic(c0, c1, T, n):
    """COM positions at n+1 instants from c0 to c1 in time T under gravity; also the start velocity."""
    v = (c1 - c0) / T + np.array([0, 0, 0.5 * G * T])
    ts = np.linspace(0, T, n + 1)
    return c0[None] + v[None] * ts[:, None] - 0.5 * G * (ts ** 2)[:, None] * np.array([0, 0, 1.0]), v


def write_clip(path, name, dt, events, P, Q, A, extra=None, meta=None):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    Q = np.array(Q, float)
    for i in range(1, len(Q)):
        if np.dot(Q[i], Q[i - 1]) < 0:
            Q[i] = -Q[i]
    frames = []
    for i in range(len(P)):
        fr = dict(t=round(i * dt, 5), p=[round(float(v), 5) for v in P[i]], q=[round(float(v), 6) for v in Q[i]],
                  a=[[round(float(v), 5) for v in r] for r in np.asarray(A[i]).reshape(16, 3)])
        if extra:
            for k, v in extra.items():
                fr[k] = round(float(v[i]), 5)
        frames.append(fr)
    d = dict(name=name, skill=name, clip=name, format='tumble-skill-clip/1', dt=dt, events={k: round(float(v), 5) for k, v in events.items()},
             units='m, rad; x travel, y left, z up; q = w,x,y,z; a = tumble::Pose {flex, abd, rot} in Seg order')
    if meta:
        d['meta'] = meta
    d['frames'] = frames
    json.dump(d, open(path, 'w'))
    return d


def momentum_pitch(B, A, BP, i0, i1, dt, twist=None):
    """Pelvis pitch over the flight frames i0..i1 that keeps the angular momentum about the centre of mass
    constant for the given body shapes, starting and ending at the measured pitch. Returns (pitch, L, L_before)."""
    b = B.body
    n = i1 - i0
    tw = np.zeros(len(BP)) if twist is None else twist
    FK = [b.fk(np.zeros(3), pelvis_quat(BP[i], tw[i]), A[i]) for i in range(i0, i1 + 1)]
    Lm = np.array([b.ang_momentum(FK[j], FK[j + 1], dt)[1] for j in range(n)])
    I = np.array([b.inertia_y(*f) for f in FK])
    Im = 0.5 * (I[:-1] + I[1:])
    # shape-change part: same pelvis pitch in both frames
    h = np.zeros(n)
    for j in range(n):
        f0 = b.fk(np.zeros(3), pelvis_quat(BP[i0 + j], tw[i0 + j]), A[i0 + j])
        f1 = b.fk(np.zeros(3), pelvis_quat(BP[i0 + j], tw[i0 + j]), A[i0 + j + 1])
        h[j] = b.ang_momentum(f0, f1, dt)[1]
    # sign: momentum of a rigid pitch step
    e = 1e-3
    f0 = b.fk(np.zeros(3), pelvis_quat(BP[i0]), A[i0]); f1 = b.fk(np.zeros(3), pelvis_quat(BP[i0] + e), A[i0])
    s = np.sign(b.ang_momentum(f0, f1, 1.0)[1])
    total = BP[i1] - BP[i0]
    # sum((L - h_j) / (s Im_j)) dt = total  ->  L
    L = (total / dt + np.sum(h / (s * Im))) / np.sum(1.0 / (s * Im))
    out = np.array(BP, float).copy()
    for j in range(n):
        out[i0 + j + 1] = out[i0 + j] + (L - h[j]) / (s * Im[j]) * dt
    return out, L, Lm


def forearm_turn(sho_flex):
    """Forearm rotation (elbow rot, engine convention: about -80 deg thumb up, -170 palm down/forward) as the arm
    goes from hanging/forward to overhead."""
    w = np.clip((np.asarray(sho_flex) - 60 * D2R) / (90 * D2R), 0, 1)
    w = 3 * w ** 2 - 2 * w ** 3
    return (-80 - 90 * w) * D2R


def hermite_bump(n, T, a, b):
    """Offset over n steps of a contact lasting T that is 0 at both ends and has end slopes a and b."""
    s = np.arange(n + 1) / n
    return T * ((s ** 3 - 2 * s ** 2 + s) * a + (s ** 3 - s ** 2) * b)


def end_vel(C, dt):
    """One-sided velocities at the first and last sample."""
    return (-3 * C[0] + 4 * C[1] - C[2]) / (2 * dt), (3 * C[-1] - 4 * C[-2] + C[-3]) / (2 * dt)


def settle_contact(B, A, BP, x_ball, i0, i1, v_in, v_out, dt, foot_c=None, iters=3, ank_lim=(-35, 58), tau=None,
                   pre=None, twist=None, ank_start=None, ank_fade=0.085, hands=False, y=None, xmode='bump', fix=None):
    """Make a floor contact join its neighbouring flights without a jump in the centre of mass velocity.

    The joint angles relative to the feet (or hands) are the measured ones (rigid floor). What is missing on a
    rigid floor is the give of the track or mat: vertically the whole body rides down and up with the surface, so
    the root gets a vertical offset (<= 0) that is zero at both ends and has the end slopes that the velocity
    change needs. Horizontally the small mismatch is taken up by the lean about the contact (no sliding).
    v_in / v_out: COM velocity (x, z) just before touchdown / just after takeoff; None keeps the kinematic value.
    foot_c: prescribed foot pitch per contact frame (rad), so the ankle follows the lean change.
    tau: for a landing that ends at rest give a time constant (s): the offset is then a * t * exp(-t / tau), which
    starts with the missing velocity and dies away (a soft mat), instead of the two-ended bump.
    pre: per-frame residual rotation of the pelvis against the sagittal root, in the body frame (joined poses);
    twist: per-frame twist angle; ank_start: (left, right) ankle angles of the first frame, faded out over
    ank_fade s; hands: the contact is on the palms instead of the feet.
    xmode: 'bump' = lean change that is zero at both ends with the end slopes of the speed mismatch; 'cubic' = centre
    of mass along the track on one cubic from the entry to the exit speed, end positions kept; 'fit' = the same
    cubic with free end positions, fitted to the measured path (the lean at both ends may change).
    fix: callback fix(i, a, pitch) that may change the joint angles of frame i for the current lean (for example
    to lay the hands flat). A z velocity of None in v_in / v_out leaves the vertical give out (see add_give).
    Returns P (root positions), floor (surface height under the contact per frame), BP, info."""
    n = i1 - i0
    T = n * dt
    BP = np.array(BP, float)
    if tau is not None:
        tt_ = np.arange(n + 1) * dt
        bump = lambda a, b: a * tt_ * np.exp(-tt_ / tau)
    else:
        bump = lambda a, b: hermite_bump(n, T, a, b)
    pr_ = lambda j: None if pre is None else pre[j]
    tw_ = lambda j: 0.0 if twist is None else twist[i0 + j]
    sm = lambda x: 3 * np.clip(x, 0, 1) ** 2 - 2 * np.clip(x, 0, 1) ** 3

    def place():
        P = np.zeros((n + 1, 3)); C = np.zeros((n + 1, 3))
        a0 = None
        for j in range(n + 1):
            if foot_c is not None and not hands:
                a_ = np.clip(foot_c[j] - shank_pitch(A[i0 + j], BP[i0 + j]), ank_lim[0] * D2R, ank_lim[1] * D2R)
                if j == 0:
                    a0 = a_
                al = ar = a_
                if ank_start is not None:
                    f = 1 - sm(j * dt / ank_fade)
                    al = a_ + (ank_start[0] - a0) * f
                    ar = a_ + (ank_start[1] - a0) * f
                A[i0 + j][S['foot_l'], 0] = al
                A[i0 + j][S['foot_r'], 0] = ar
            if fix is not None:
                fix(i0 + j, A[i0 + j], BP[i0 + j])
            if hands:
                P[j] = B.plant_hands(A[i0 + j], BP[i0 + j], x_ball, tw_(j), pr_(j))
            else:
                P[j] = B.plant_feet(A[i0 + j], BP[i0 + j], x_ball, tw_(j), pr_(j), y)
            C[j] = P[j] + B.com_rel(A[i0 + j], BP[i0 + j], tw_(j), pr_(j))
        return P, C
    v_rigid = None
    for _ in range(iters):
        P, C = place()
        v0, v1 = end_vel(C, dt)
        if v_rigid is None:
            v_rigid = (v0.copy(), v1.copy())
        if xmode in ('cubic', 'fit') and tau is None:
            # centre of mass along the track: one smooth cubic from the entry speed to the exit speed
            va = v0[0] if v_in is None else v_in[0]
            vb = v1[0] if v_out is None else v_out[0]
            s_ = np.arange(n + 1) / n
            h00 = 2 * s_ ** 3 - 3 * s_ ** 2 + 1; h10 = s_ ** 3 - 2 * s_ ** 2 + s_; h01 = -2 * s_ ** 3 + 3 * s_ ** 2; h11 = s_ ** 3 - s_ ** 2
            p0, p1 = C[0, 0], C[-1, 0]
            if xmode == 'fit':
                M = np.stack([h00, h01], 1)
                (p0, p1), *_ = np.linalg.lstsq(M, C[:, 0] - T * (h10 * va + h11 * vb), rcond=None)
            dx = h00 * p0 + h10 * T * va + h01 * p1 + h11 * T * vb - C[:, 0]
        else:
            ax = 0.0 if v_in is None else v_in[0] - v0[0]
            bx = 0.0 if v_out is None else v_out[0] - v1[0]
            dx = bump(ax, bx)
        BP[i0:i1 + 1] -= dx / np.maximum(C[:, 2], 0.3)
    P, C = place()
    v0, v1 = end_vel(C, dt)
    az = 0.0 if v_in is None or v_in[1] is None else v_in[1] - v0[2]
    bz = 0.0 if v_out is None or v_out[1] is None else v_out[1] - v1[2]
    dz = bump(az, bz)
    P[:, 2] += dz
    C[:, 2] += dz
    w0, w1 = end_vel(C, dt)
    return P, dz, BP, dict(com=C, v_kin=(v0, v1), v_rigid=v_rigid, v_set=(w0, w1), dip=float(dz.min()))


def add_give(P, C, n, T, v_kin, vz_in, vz_out):
    """Vertical give of the surface for a contact already placed by settle_contact (with z velocities left out):
    shifts P and C in place and returns the offset per frame (the `floor` values)."""
    dz = hermite_bump(n, T, vz_in - v_kin[0][2], vz_out - v_kin[1][2])
    P[:, 2] += dz
    C[:, 2] += dz
    return dz


def flat_hand(R_fore):
    """Wrist flexion (engine sign) that lays the hand flat, palm down, for a forearm frame R_fore in the world."""
    return float(np.arctan2(-R_fore[2, 2], -R_fore[2, 0]))
