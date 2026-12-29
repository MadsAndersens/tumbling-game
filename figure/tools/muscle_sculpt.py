"""Muscle volume on the Rocketbox body (a world-class tumbler has round deltoids and full upper arms;
the source man is fit but slim there). Smooth bumps along the vertex normal, placed in each upper
arm's own frame in the bind pose, so they ride with the arm's skin weights:

  deltoid  cap over the top, front and back of the shoulder, not the inner (armpit) side
  biceps   front of the upper arm, mid to lower half
  triceps  back of the upper arm, upper to mid half (long head bulges towards the inside)

The man's trunk and legs (TRUNK, in the standing bind pose: x forward, y sideways, z up; metres). The source
man has a deep belly for an athlete (waist 29 x 23 cm at 1.67 m, about 82 cm round); drawn in to about 75 cm,
with a little more on the lats, the seat, the thighs and the calves, the outline tapers as a tumbler's does.
The sizes are our own eye [GUESS], judged beside the real men in the Worlds video.

Heights are in metres (MUSCLE_SCULPT env scales all of them; 0 turns it off)."""
import os

import numpy as np

SCALE = float(os.environ.get("MUSCLE_SCULPT", 0.8 if "_female_" in os.environ.get("FIG_RB_MODEL", "") else 1.4))
# name: (height m, centre t along shoulder->elbow, length sigma in t, direction (front, outer), angular width)
BUMPS = {
    "deltoid": (0.0075, 0.10, 0.17, (0.0, 1.0), 1.55),
    "deltoid_front": (0.0045, 0.14, 0.13, (1.0, 0.45), 0.7),
    "deltoid_back": (0.0040, 0.14, 0.13, (-1.0, 0.45), 0.7),
    "biceps": (0.0050, 0.58, 0.17, (1.0, 0.1), 0.75),
    "triceps": (0.0045, 0.45, 0.20, (-1.0, -0.2), 0.85),
}

TRUNK_SCALE = float(os.environ.get("TRUNK_SCULPT", 1.0))
# name: (height m, z centre, z sigma, direction (front, outer), angular width rad)
TRUNK = {
    "belly": (-0.0290, 1.080, 0.085, (1.0, 0.0), 0.75),
    "flank": (-0.0170, 1.085, 0.070, (0.0, 1.0), 0.70),
    "lats": (0.0130, 1.270, 0.050, (-0.45, 1.0), 0.60),
    "chest": (0.0070, 1.300, 0.032, (1.0, 0.55), 0.45),
    "seat": (0.0110, 0.890, 0.045, (-1.0, 0.45), 0.55),
}
# the same down each leg, about the line hip - knee - ankle: z centre, z sigma, direction (front, outer), width
LEG = {
    "quads": (0.0120, 0.690, 0.085, (1.0, 0.35), 0.85),
    "vastus": (0.0070, 0.560, 0.040, (0.8, -1.0), 0.60),
    "hamstrings": (0.0080, 0.660, 0.080, (-1.0, 0.0), 0.80),
    "calf_in": (0.0090, 0.365, 0.050, (-0.8, -0.8), 0.65),
    "calf_out": (0.0075, 0.385, 0.050, (-0.8, 0.8), 0.60),
}

# The woman has her own tables: a round deltoid that ends, a biceps and a triceps on a slimmer arm, and a ribcage and
# waist wide enough for the shoulders of the shared skeleton. Aimed at the female gymnasts of Zaccagni et al. 2014
# (J Transl Med 12:120, table 6; 161 cm: tensed arm 26.9 cm round, waist 67.1), scaled to 1.67 m: about 28 and 69.5.
# Everything else about the shapes is by eye [GUESS].
# 2026-12-29: at those sizes she looked like a stick beside real tumblers. Those gymnasts were students, not elite
# power tumblers, so she now has more than they: relaxed upper arm about 26 cm round, forearm 24, mid-thigh 56,
# calf 37, with a wider back (lats), trapezius and seat; waist as before. All of it by eye [GUESS].
FOREARM = {}          # the same about elbow -> wrist; the man's forearms are the avatar's own
if "_female_" in os.environ.get("FIG_RB_MODEL", ""):
    BUMPS = {
        "deltoid": (0.0210, 0.11, 0.12, (0.0, 1.0), 1.15),
        "deltoid_front": (0.0060, 0.14, 0.10, (1.0, 0.45), 0.7),
        "deltoid_back": (0.0060, 0.14, 0.10, (-1.0, 0.45), 0.7),
        "biceps": (0.0140, 0.56, 0.15, (1.0, 0.1), 0.80),
        "triceps": (0.0140, 0.42, 0.16, (-1.0, -0.1), 0.90),
    }
    FOREARM = {
        "brachioradialis": (0.0110, 0.20, 0.16, (0.6, 1.0), 0.90),
        "flexors": (0.0100, 0.24, 0.17, (0.3, -1.0), 0.90),
    }
    TRUNK = {
        "ribs": (0.0170, 1.190, 0.060, (-0.25, 1.0), 0.95),
        "ribs_front": (0.0080, 1.175, 0.045, (1.0, 0.0), 0.70),
        "waist": (0.0110, 1.080, 0.060, (0.0, 1.0), 1.00),
        "chest": (0.0080, 1.270, 0.035, (0.6, 1.0), 0.70),
        "lats": (0.0240, 1.265, 0.055, (-0.55, 1.0), 0.60),
        "upper_back": (0.0080, 1.330, 0.045, (-1.0, 0.45), 0.60),
        "traps": (0.0100, 1.425, 0.022, (-0.35, 1.0), 0.80),
        "seat": (0.0190, 0.905, 0.050, (-1.0, 0.40), 0.60),
    }
    LEG = {
        "quads": (0.0310, 0.700, 0.090, (1.0, 0.35), 0.90),
        "vastus": (0.0120, 0.565, 0.045, (0.8, -1.0), 0.60),
        "sweep": (0.0150, 0.720, 0.080, (0.0, 1.0), 0.70),
        "adductors": (0.0120, 0.760, 0.070, (0.2, -1.0), 0.70),
        "hamstrings": (0.0240, 0.680, 0.085, (-1.0, 0.0), 0.85),
        "calf_in": (0.0250, 0.365, 0.050, (-0.8, -0.8), 0.65),
        "calf_out": (0.0200, 0.385, 0.050, (-0.8, 0.8), 0.60),
    }


def _round(P, N, centre, table):
    """Offsets along the normal by height and by the direction from the middle line `centre` (n, 2)."""
    r = P[:, :2] - centre
    r[:, 1] *= np.where(P[:, 1] >= 0, 1, -1)                                  # outer side positive
    ang = np.arctan2(r[:, 1], r[:, 0])
    d = np.zeros(len(P))
    for h, zc, zs, (cf, co), width in table.values():
        a = np.arctan2(co, cf)
        da = np.abs((ang - a + np.pi) % (2 * np.pi) - np.pi)
        d += h * np.exp(-0.5 * ((P[:, 2] - zc) / zs) ** 2) * np.exp(-0.5 * (da / width) ** 2)
    return d


def trunk_and_legs(V, N, W, segs):
    names = [s["name"] for s in segs]
    o = lambda n: np.asarray(segs[names.index(n)]["o"], float)
    trunk = W[:, [names.index(n) for n in ("pelvis", "abdomen", "thorax")]].sum(1)
    mid = np.zeros((len(V), 2)); mid[:, 0] = 0.02
    d = _round(V, N, mid, TRUNK) * np.clip(trunk, 0, 1)
    for sd in "lr":
        hip, knee, ankle = o("thigh_" + sd), o("shank_" + sd), o("foot_" + sd)
        z = V[:, 2]
        c = np.where((z > knee[2])[:, None], knee[:2] + (hip - knee)[:2] * ((z - knee[2]) / (hip[2] - knee[2]))[:, None],
                     ankle[:2] + (knee - ankle)[:2] * ((z - ankle[2]) / (knee[2] - ankle[2]))[:, None])
        leg = W[:, [names.index("thigh_" + sd), names.index("shank_" + sd)]].sum(1)
        d += _round(V, N, c, LEG) * np.clip(leg, 0, 1)
    return TRUNK_SCALE * d


def displacement(V, N, w_arm, shoulder, elbow, side, bumps=None):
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
    for h, tc, ts, (cf, co), width in (BUMPS if bumps is None else bumps).values():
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


def sculpt(V, N, W, segs, F=None, passes=12, calm=0):
    """V (n,3) bind-pose vertices, N normals, W (n,16) per-segment weights, segs with 'name' and 'o'.
    F (faces) smooths the offsets over the surface. calm: passes that even the normals out first, so that a step
    in the surface (the edge of the woman's own top) is not pushed apart."""
    if calm and F is not None:
        N = np.c_[tuple(_smooth(N[:, k], F, calm) for k in range(3))]
        N = N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    names = [s["name"] for s in segs]
    d = np.zeros(len(V))
    for side in "lr":
        iu, ie = names.index("upperarm_" + side), names.index("forearm_" + side)
        wu = W[:, iu]
        w = wu + 0.6 * W[:, names.index("thorax")] * np.clip(wu / 0.3, 0, 1)   # top of the shoulder cap
        d += displacement(V, N, w, np.asarray(segs[iu]["o"]), np.asarray(segs[ie]["o"]), side)
        if FOREARM:
            ih = names.index("hand_" + side)
            d += displacement(V, N, W[:, ie], np.asarray(segs[ie]["o"]), np.asarray(segs[ih]["o"]), side, FOREARM)
    if TRUNK_SCALE != 0:
        d += trunk_and_legs(V, N, W, segs)
    if F is not None:
        d = _smooth(d, F, passes)
    return V + N * d[:, None]
