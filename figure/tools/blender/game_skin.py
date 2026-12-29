"""The game's skinning in numpy: the 28 bones of bone_pose.hpp, the arm turns and dual quaternions.

Mirrors game/src/scene.cpp; keep the two in step. World and bind space are the physics frame
(x travel, y left, z up, metres). Quaternions are (w, x, y, z).
"""
import json
import os
import struct

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SKELETON = os.environ.get('FIG_SKELETON', os.path.join(HERE, '../../out/skeleton.json'))
CLIPS = os.environ.get('TUMBLE_CLIPS', os.path.join(HERE, 'clips'))

# ---------------------------------------------------------------- body model (code/src/body.cpp)
SEG = ['pelvis', 'abdomen', 'thorax', 'head', 'upperarm_l', 'forearm_l', 'hand_l', 'upperarm_r', 'forearm_r',
       'hand_r', 'thigh_l', 'shank_l', 'foot_l', 'thigh_r', 'shank_r', 'foot_r']
S = {n: i for i, n in enumerate(SEG)}
SIGN = np.array([[0, 0, 0], [1, -1, 1], [1, -1, 1], [1, -1, 1], [-1, 1, 1], [-1, 0, 1], [-1, 0, 0], [-1, -1, -1],
                 [-1, 0, -1], [-1, 0, 0], [-1, 1, 1], [1, 0, 0], [1, 0, 0], [-1, -1, -1], [1, 0, 0], [1, 0, 0]], float)

with open(SKELETON) as _f:
    _segments = json.load(_f)['segments']
SEG_PARENT = [s['parent'] for s in _segments]
JOINT = np.array([s['jointPos'] for s in _segments])
BIND_R = np.array([np.array(s['R']).reshape(3, 3) for s in _segments])
BIND_O = np.array([s['origin'] for s in _segments])


def quat_mat(q):
    w, x, y, z = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                     [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                     [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


def mat_quat(m):
    t = np.trace(m)
    if t > 0:
        s = np.sqrt(t + 1) * 2
        q = [s / 4, (m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s]
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = np.sqrt(1 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        q = [(m[2, 1] - m[1, 2]) / s, s / 4, (m[0, 1] + m[1, 0]) / s, (m[0, 2] + m[2, 0]) / s]
    elif m[1, 1] > m[2, 2]:
        s = np.sqrt(1 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        q = [(m[0, 2] - m[2, 0]) / s, (m[0, 1] + m[1, 0]) / s, s / 4, (m[1, 2] + m[2, 1]) / s]
    else:
        s = np.sqrt(1 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
        q = [(m[1, 0] - m[0, 1]) / s, (m[0, 2] + m[2, 0]) / s, (m[1, 2] + m[2, 1]) / s, s / 4]
    return np.array(q)


def axis_quat(axis, angle):
    return np.r_[np.cos(angle / 2), np.asarray(axis) * np.sin(angle / 2)]


def axis_mat(axis, angle):
    return quat_mat(axis_quat(axis, angle))


def pose(p, q, a):
    """Segment frames R[16,3,3], o[16,3] from pelvis origin, pelvis quaternion and joint angles a[16,3]."""
    a = np.asarray(a, float).reshape(16, 3)
    R, o = np.zeros((16, 3, 3)), np.zeros((16, 3))
    R[0], o[0] = quat_mat(q), p
    for i in range(1, 16):
        parent, (flex, abd, rot) = SEG_PARENT[i], SIGN[i] * a[i]
        R[i] = R[parent] @ axis_mat([0, 1, 0], flex) @ axis_mat([1, 0, 0], abd) @ axis_mat([0, 0, 1], rot)
        o[i] = o[parent] + R[parent] @ JOINT[i]
    return R, o


def bind_angles():
    """A-pose: arms 60 deg out, hips 0.12 rad."""
    a = np.zeros((16, 3))
    a[[S['upperarm_l'], S['upperarm_r']], 1] = 1.0472
    a[[S['thigh_l'], S['thigh_r']], 1] = .12
    return a


def clip_frames(name):
    """[(R, o)] for every frame of a pose tool clip."""
    with open(os.path.join(CLIPS, name + '.json')) as f:
        return [pose(fr['p'], fr['q'], fr['a']) for fr in json.load(f)['frames']]


# ---------------------------------------------------------------- bones (figure/include/tumble_figure/bone_pose.hpp)
HELPERS = [(S[a], S[b]) for a, b in (
    ('thorax', 'upperarm_l'), ('thorax', 'upperarm_r'), ('upperarm_l', 'forearm_l'), ('upperarm_r', 'forearm_r'),
    ('pelvis', 'thigh_l'), ('pelvis', 'thigh_r'), ('thigh_l', 'shank_l'), ('thigh_r', 'shank_r'))]   # bones 16-23
TOES = [(S['foot_l'], np.array([.1239, .0139, -.0655]), np.array([.1872, .0257, -.0675])),
        (S['foot_r'], np.array([.1239, -.0139, -.0655]), np.array([.1872, -.0257, -.0675]))]         # bones 24-25
CLAVICLES = [(S['upperarm_l'], 1, np.array([-.0246, .0379, .1641])),
             (S['upperarm_r'], -1, np.array([-.0246, -.0379, .1641]))]                                # bones 26-27
BONE_PARENT = [-1, 0, 1, 2, 16, 18, 5, 17, 19, 8, 20, 22, 11, 21, 23, 14, 2, 2, 4, 7, 0, 0, 10, 13, 12, 15, 2, 2]
PARENT_FIRST = [0, 1, 2, 3, 16, 17, 4, 7, 18, 19, 5, 8, 6, 9, 20, 21, 10, 13, 22, 23, 11, 14, 12, 15, 24, 25, 26, 27]
TURNED = [S[n] for n in ('forearm_l', 'forearm_r', 'upperarm_l', 'upperarm_r')]
# The upper arm turns up to ~160 deg about its own axis with the arms overhead. ARM_TURN_SPREAD of that is taken
# off the bone and given back along the arm, from the shoulder (none) to ARM_TURN_REACH of the way to the elbow.
ARM_TURN_SPREAD, ARM_TURN_REACH = .55, .9
# Upper arm since the bind pose, held forward (flex 1.5, abd 0.3, rot -0.6), left and right: which way round the
# turn is counted is judged from here.
ARM_REF = np.array([[.77644886, m * -.09767681, -.58787811, m * .20490419] for m in (1, -1)])


def qmul(a, b):
    a, b = np.broadcast_arrays(a, b)
    aw, av, bw, bv = a[..., :1], a[..., 1:], b[..., :1], b[..., 1:]
    return np.concatenate([aw * bw - (av * bv).sum(-1, keepdims=True), aw * bv + bw * av + np.cross(av, bv)], -1)


def qrot(q, v):
    return v + 2 * np.cross(q[:, 1:], np.cross(q[:, 1:], v) + q[:, :1] * v)


def half_swing(D):
    """Half of the swing and all of the twist about z."""
    d = mat_quat(D)
    n = np.hypot(d[0], d[3])
    twist = np.array([d[0] / n, 0, 0, d[3] / n]) if n > 1e-12 else np.array([1., 0, 0, 0])
    h = qmul(d, twist * [1, 0, 0, -1])
    if h[0] < 0:
        h = -h
    h[0] += 1
    return quat_mat(qmul(h / np.linalg.norm(h), twist))


def arm_turn(k, R_thorax, R_arm):
    """Turn of the upper arm (0 left, 1 right) about its long axis since the bind pose."""
    rel = BIND_R[S['thorax']].T @ BIND_R[S[('upperarm_l', 'upperarm_r')[k]]]
    d = mat_quat(rel.T @ R_thorax.T @ R_arm)
    if d @ ARM_REF[k] < 0:
        d = -d
    return 2 * np.arctan2(d[3], d[0])


def toe_bend(ball, tip, R, o):
    """Angle that keeps the toes flat when the heel lifts (floor at z = 0)."""
    p, d = o + R @ ball, R @ (tip - ball)
    floor = min(0, p[2])
    if p[2] + d[2] >= floor - 1e-4:
        return 0.
    a = R[:, 1]
    sign = 1 if a[0] * d[1] - a[1] * d[0] >= 0 else -1
    height = lambda t: p[2] + (axis_mat(a, sign * t) @ d)[2]
    lo, hi = 0, 1.0472
    if height(hi) <= floor:
        return sign * hi
    for _ in range(20):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if height(mid) < floor else (lo, mid)
    return sign * hi


def clavicle(side, R_thorax, R_arm):
    u = R_thorax.T @ (R_arm @ [0, 0, -1.])
    lift = min(.55, .33 * max(0, np.arccos(np.clip(-u[2], -1, 1)) - .5))
    reach = np.clip(.25 * u[0], -.3, .3)
    return axis_mat([0, 0, 1], -side * reach) @ axis_mat([1, 0, 0], side * lift)


def bones(R, o):
    """Skin transforms: q[28,4], t[28,3] and the turns given back along the bones (TURNED)."""
    R, turn = R.copy(), []
    for side, inward in (('l', -1), ('r', 1)):
        fa = S['forearm_' + side]
        q = mat_quat(R[S['upperarm_' + side]].T @ R[fa])
        a = 2 * np.arctan2(q[3], q[0])
        while a * inward < -1.2:
            a += inward * 2 * np.pi
        while a * inward > 2 * np.pi - 1.2:
            a -= inward * 2 * np.pi
        R[fa] = R[fa] @ axis_mat([0, 0, 1], -a)
        turn.append(a)
    whole = [arm_turn(k, R[S['thorax']], R[S['upperarm_' + side]]) for k, side in enumerate('lr')]
    turn += [ARM_TURN_SPREAD * a for a in whole]

    rs, ts = [], []

    def add(r, at, bind_at):
        rs.append(r)
        ts.append(at - r @ bind_at)

    for i in range(16):
        Ri = R[i]
        if i in TURNED[2:]:
            Ri = Ri @ axis_mat([0, 0, 1], -turn[TURNED.index(i)])
        add(Ri @ BIND_R[i].T, o[i], BIND_O[i])
    for k, (p, c) in enumerate(HELPERS):
        rel = BIND_R[p].T @ BIND_R[c]
        H = R[p] @ rel @ half_swing(rel.T @ R[p].T @ R[c])
        if k < 2:                                        # the shoulder takes half of the turn left on the upper arm
            H = H @ axis_mat([0, 0, 1], -(1 - .5 * (1 - ARM_TURN_SPREAD)) * whole[k])
        add(H @ BIND_R[c].T, o[c], BIND_O[c])
    for s, ball, tip in TOES:
        add(axis_mat(R[s][:, 1], toe_bend(ball, tip, R[s], o[s])) @ R[s] @ BIND_R[s].T,
            o[s] + R[s] @ ball, BIND_O[s] + BIND_R[s] @ ball)
    for arm, side, joint in CLAVICLES:
        add(R[2] @ clavicle(side, R[2], R[arm]) @ clavicle(side, BIND_R[2], BIND_R[arm]).T @ BIND_R[2].T,
            o[2] + R[2] @ joint, BIND_O[2] + BIND_R[2] @ joint)

    q = np.array([mat_quat(r) for r in rs])
    for i in PARENT_FIRST:
        p = BONE_PARENT[i]
        if p < 0:
            continue
        ref = q[p]
        if p in TURNED:                                  # hands and elbows agree with the turned end of the bone above
            ref = qmul(ref, axis_quat(BIND_R[p][:, 2], turn[TURNED.index(p)]))
        if q[i] @ ref < 0:
            q[i] = -q[i]
    return q, np.array(ts), turn


TURN_LENGTH = [np.linalg.norm(BIND_O[b + 1] - BIND_O[b]) * r for b, r in zip(TURNED, (1, 1, ARM_TURN_REACH, ARM_TURN_REACH))]


def blend(V, J, W, bn):
    """Blended unit dual quaternion (real, dual) of every vertex."""
    q, t, turn = bn
    d = .5 * qmul(np.c_[np.zeros(len(t)), t], q)
    real, dual = np.zeros((len(V), 4)), np.zeros((len(V), 4))
    for k in range(4):
        rk, dk = q[J[:, k]].copy(), d[J[:, k]].copy()
        for n, f in enumerate(TURNED):
            m = (J[:, k] == f) & (W[:, k] > 0)
            if not m.any():
                continue
            ax = BIND_R[f][:, 2]                         # the turn grows down the bone
            h = .5 * turn[n] * np.clip((BIND_O[f] - V[m]) @ ax / TURN_LENGTH[n], 0, 1)
            tq = np.c_[np.cos(h), ax * np.sin(h)[:, None]]
            tt = BIND_O[f] - qrot(tq, np.broadcast_to(BIND_O[f], (m.sum(), 3)))
            td = .5 * qmul(np.c_[np.zeros(len(tt)), tt], tq)
            dk[m] = qmul(rk[m], td) + qmul(dk[m], tq)
            rk[m] = qmul(rk[m], tq)
        real += W[:, k:k + 1] * rk
        dual += W[:, k:k + 1] * dk
    n = np.linalg.norm(real, axis=1, keepdims=True)
    return real / n, dual / n


def _translation(r, e):
    return 2 * (r[:, :1] * e[:, 1:] - e[:, :1] * r[:, 1:] + np.cross(r[:, 1:], e[:, 1:]))


def skin(V, J, W, bn):
    r, e = blend(V, J, W, bn)
    return qrot(r, V) + _translation(r, e)


def unskin(V, J, W, bn, X):
    """Bind-space offset that puts the skinned vertices at X."""
    r, e = blend(V, J, W, bn)
    return qrot(r * [1, -1, -1, -1], X - _translation(r, e)) - V


def unrotate(V, J, W, bn, N):
    """Posed normals turned back into bind space."""
    return qrot(blend(V, J, W, bn)[0] * [1, -1, -1, -1], N)


def keep_chain(D):
    """Dual quaternions may only blend neighbours parent-helper-child: move parent+child overlap to the helper."""
    for k, (p, c) in enumerate(HELPERS):
        both = np.minimum(D[:, p], D[:, c])
        D[:, p] -= both
        D[:, c] -= both
        D[:, 16 + k] += 2 * both
    return D


def top4(D, smallest):
    J = np.argsort(-D, 1)[:, :4]
    W = np.take_along_axis(D, J, 1)
    W[W < smallest] = 0
    return J, W / W.sum(1, keepdims=True)


def dense(J, W):
    D = np.zeros((len(J), 28))
    for k in range(4):
        np.add.at(D, (np.arange(len(J)), J[:, k]), W[:, k])
    return D


# ---------------------------------------------------------------- glb
DTYPE = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTH = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


def read_glb(path):
    """(json, binary chunk)"""
    with open(path, 'rb') as f:
        b = f.read()
    n = struct.unpack('<I', b[12:16])[0]
    return json.loads(b[20:20 + n]), b[28 + n:]


def accessor(g, binary, i):
    a = g['accessors'][i]
    v = g['bufferViews'][a['bufferView']]
    dt, w = np.dtype(DTYPE[a['componentType']]), WIDTH[a['type']]
    size = w * dt.itemsize
    raw = np.frombuffer(binary, np.uint8, offset=v.get('byteOffset', 0) + a.get('byteOffset', 0))
    rows = np.lib.stride_tricks.as_strided(raw, (a['count'], size), (v.get('byteStride') or size, 1)).copy()
    return rows.view(dt).reshape(a['count'], w)


def primitives(g):
    return {g['materials'][p['material']]['name']: p for p in g['meshes'][0]['primitives']}


def load_part(path, name):
    """One primitive welded by position. inv: glb vertex -> welded vertex; F: visible + hidden faces."""
    g, binary = read_glb(path)
    p = primitives(g)[name]
    at = p['attributes']
    V = accessor(g, binary, at['POSITION']).astype(float)
    V = np.c_[V[:, 0], -V[:, 2], V[:, 1]]                # glTF Y-up -> Z-up
    _, first, inv = np.unique(np.round(V * 1e6).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    inv = inv.ravel()
    F = accessor(g, binary, p['indices']).reshape(-1, 3).astype(int)
    hidden = p.get('extras', {}).get('hidden_faces_accessor')
    if hidden is not None:
        F = np.r_[F, accessor(g, binary, hidden).reshape(-1, 3).astype(int)]
    return dict(V=V[first], F=inv[F], inv=inv, J=accessor(g, binary, at['JOINTS_0'])[first].astype(int),
                W=accessor(g, binary, at['WEIGHTS_0'])[first].astype(float))
