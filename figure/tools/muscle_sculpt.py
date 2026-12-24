"""Muscle volume on the Rocketbox body (a world-class tumbler has round deltoids and full upper arms;
the source man is fit but slim there). Smooth bumps along the vertex normal, placed in each upper
arm's own frame in the bind pose, so they ride with the arm's skin weights:

  deltoid  cap over the top, front and back of the shoulder, not the inner (armpit) side
  biceps   front of the upper arm, mid to lower half
  triceps  back of the upper arm, upper to mid half (long head bulges towards the inside)

Heights are in metres (MUSCLE_SCULPT env scales all of them; 0 turns it off)."""
import os

import numpy as np

SCALE = float(os.environ.get("MUSCLE_SCULPT", 1.4))
# name: (height m, centre t along shoulder->elbow, length sigma in t, direction (front, outer), angular width)
BUMPS = {
    "deltoid": (0.0075, 0.10, 0.17, (0.0, 1.0), 1.55),
    "deltoid_front": (0.0045, 0.14, 0.13, (1.0, 0.45), 0.7),
    "deltoid_back": (0.0040, 0.14, 0.13, (-1.0, 0.45), 0.7),
    "biceps": (0.0050, 0.58, 0.17, (1.0, 0.1), 0.75),
    "triceps": (0.0045, 0.45, 0.20, (-1.0, -0.2), 0.85),
}


def displacement(V, N, w_arm, shoulder, elbow, side):
    """Per-vertex outward offset (m) for one arm. w_arm: the vertex's upper-arm skin weight (0..1)."""
    a = elbow - shoulder
    L = np.linalg.norm(a); a = a / L
    P = V - shoulder
    t = P @ a / L
    r = P - np.outer(P @ a, a)
    rn = r / np.maximum(np.linalg.norm(r, axis=1, keepdims=True), 1e-9)
    up = np.array([0, 0, 1.0]) - a[2] * a; up /= np.linalg.norm(up)          # outer side of an A-pose arm
    fwd = np.array([1.0, 0, 0]) - a[0] * a; fwd /= np.linalg.norm(fwd)
    d = np.zeros(len(V))
    for h, tc, ts, (cf, co), width in BUMPS.values():
        u = cf * fwd + co * up; u /= np.linalg.norm(u)
        ang = np.arccos(np.clip(rn @ u, -1, 1))
        d += h * np.exp(-0.5 * ((t - tc) / ts) ** 2) * np.exp(-0.5 * (ang / width) ** 2)
    # only on the arm's own skin, and only where the normal faces away from the arm axis
    facing = np.clip((N * rn).sum(1), 0, 1)
    return SCALE * d * np.clip(w_arm, 0, 1) ** 0.5 * facing


def _smooth(d, F, passes):
    """Neighbour-mean smoothing of a per-vertex scalar over the mesh (no seams from weight steps)."""
    from scipy import sparse
    n = len(d)
    E = np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]])
    A = sparse.coo_matrix((np.ones(2 * len(E)), (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), shape=(n, n)).tocsr()
    A.data[:] = 1
    P = sparse.diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A
    for _ in range(passes):
        d = .5 * (d + P @ d)
    return d


def sculpt(V, N, W, segs, F=None, passes=12):
    """V (n,3) bind-pose vertices, N normals, W (n,16) per-segment weights, segs with 'name' and 'o'.
    F (faces) smooths the offsets over the surface."""
    if SCALE == 0:
        return V.copy()
    names = [s["name"] for s in segs]
    d = np.zeros(len(V))
    for side in "lr":
        iu, ie = names.index("upperarm_" + side), names.index("forearm_" + side)
        wu = W[:, iu]
        w = wu + 0.6 * W[:, names.index("thorax")] * np.clip(wu / 0.3, 0, 1)   # top of the shoulder cap
        d += displacement(V, N, w, np.asarray(segs[iu]["o"]), np.asarray(segs[ie]["o"]), side)
    if F is not None:
        d = _smooth(d, F, passes)
    return V + N * d[:, None]
