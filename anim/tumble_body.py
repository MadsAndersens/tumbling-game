"""Python mirror of the engine's body model (code/src/body.cpp, poser/web/core.js Body).

World: x = direction of travel, y = left, z = up, metres. Joint angles {flex, abd, rot} in radians per
segment in tumble::Seg order. R = rotY(s0*flex) * rotX(s1*abd) * rotZ(s2*rot) with the engine's kSign.
"""
import json
import numpy as np

SEG = ['pelvis', 'abdomen', 'thorax', 'head', 'upperarm_l', 'forearm_l', 'hand_l', 'upperarm_r', 'forearm_r',
       'hand_r', 'thigh_l', 'shank_l', 'foot_l', 'thigh_r', 'shank_r', 'foot_r']
S = {n: i for i, n in enumerate(SEG)}
# body.cpp kSign, with the forearm turn at the elbow (rot: 0 palm forward/up, -80 deg thumb up, -170 deg palm down)
SIGN = np.array([[0, 0, 0], [1, -1, 1], [1, -1, 1], [1, -1, 1], [-1, 1, 1], [-1, 0, 1], [-1, 0, 0], [-1, -1, -1],
                 [-1, 0, -1], [-1, 0, 0], [-1, 1, 1], [1, 0, 0], [1, 0, 0], [-1, -1, -1], [1, 0, 0], [1, 0, 0]], float)
from paths import SKELETON
G = 9.81


def rot_x(t):
    c, s = np.cos(t), np.sin(t)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def rot_y(t):
    c, s = np.cos(t), np.sin(t)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rot_z(t):
    c, s = np.cos(t), np.sin(t)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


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


class Body:
    def __init__(self, path=SKELETON):
        sk = json.load(open(path))
        self.seg = sk['segments']
        self.parent = [g['parent'] for g in self.seg]
        self.joint = np.array([g['jointPos'] for g in self.seg])
        self.comL = np.array([g['com'] for g in self.seg])
        self.m = np.array([g['mass'] for g in self.seg])
        self.I = np.array([g['inertia'] for g in self.seg])
        self.mass = self.m.sum()
        self.contacts = {c['name']: (c['seg'], np.array(c['local'])) for c in sk['contacts']}

    def fk(self, p, q, a):
        """Segment frames R[16,3,3], o[16,3] for pelvis origin p, pelvis quaternion q (w,x,y,z), angles a[16,3]."""
        a = np.asarray(a, float).reshape(16, 3)
        R = np.zeros((16, 3, 3))
        o = np.zeros((16, 3))
        R[0] = quat_mat(q)
        o[0] = p
        for i in range(1, 16):
            P = self.parent[i]
            s = SIGN[i]
            r = rot_y(s[0] * a[i, 0])
            if s[1]:
                r = r @ rot_x(s[1] * a[i, 1])
            if s[2]:
                r = r @ rot_z(s[2] * a[i, 2])
            R[i] = R[P] @ r
            o[i] = o[P] + R[P] @ self.joint[i]
        return R, o

    def com(self, R, o):
        c = o + np.einsum('nij,nj->ni', R, self.comL)
        return (self.m[:, None] * c).sum(0) / self.mass

    def seg_com(self, R, o):
        return o + np.einsum('nij,nj->ni', R, self.comL)

    def contact(self, R, o, name):
        s, l = self.contacts[name]
        return o[s] + R[s] @ l

    def inertia_y(self, R, o):
        """Moment of inertia about the y axis through the centre of mass (sagittal somersault inertia)."""
        c = self.seg_com(R, o)
        cm = (self.m[:, None] * c).sum(0) / self.mass
        d = c - cm
        Iy = (self.m * (d[:, 0] ** 2 + d[:, 2] ** 2)).sum()
        for i in range(16):
            Iw = R[i] @ np.diag(self.I[i]) @ R[i].T
            Iy += Iw[1, 1]
        return Iy

    def ang_momentum(self, fr0, fr1, dt):
        """Angular momentum about the centre of mass between two poses (R, o) dt apart (finite difference)."""
        (R0, o0), (R1, o1) = fr0, fr1
        c0, c1 = self.seg_com(R0, o0), self.seg_com(R1, o1)
        cm0 = (self.m[:, None] * c0).sum(0) / self.mass
        cm1 = (self.m[:, None] * c1).sum(0) / self.mass
        v = (c1 - c0) / dt
        vcm = (cm1 - cm0) / dt
        d = 0.5 * (c0 + c1) - 0.5 * (cm0 + cm1)
        L = (self.m[:, None] * np.cross(d, v - vcm)).sum(0)
        for i in range(16):
            dR = R1[i] @ R0[i].T
            w = np.array([dR[2, 1] - dR[1, 2], dR[0, 2] - dR[2, 0], dR[1, 0] - dR[0, 1]]) / (2 * dt)
            Rm = R0[i]
            L += Rm @ np.diag(self.I[i]) @ Rm.T @ w
        return L
