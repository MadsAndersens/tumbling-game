#!/usr/bin/env python3
"""Turn recorded walking and running into the tables behind roam::Walker (src/gait_motion.inc).

usage: make_gait.py <folder with Neutral_FW.npz, Neutral_FR.npz and Neutral_ID.npz>

Walk and jog are averages over the straight stretches of two clips (a third shows how he stands) of the 100STYLE dataset (Ian Mason, CC BY 4.0),
from huggingface.co/datasets/seu-zuxing/100STYLE-SOMA, folder npz/. The run is one stride of our own run-up
(src/run_up_motion.inc). Left and right are made alike. Needs numpy.
"""
import math
import re
import sys
from pathlib import Path

import numpy as np

SRC = Path(__file__).resolve().parent.parent / "src"
BEATS, STANCE, SWING, WAVES = 32, 16, 24, 5
LEG = 0.4074 + 0.4188            # hip to ankle of our figure (code/src/body.cpp)
BALL = np.array([0.1239, 0, -0.0675])
FOREARM = -80 * math.pi / 180    # kForearmNeutral


def matrices(v):                 # rotation vectors -> matrices
    a = np.linalg.norm(v, axis=-1)[..., None, None]
    k = v / np.maximum(a[..., 0], 1e-9)
    K = np.zeros(v.shape[:-1] + (3, 3))
    K[..., 0, 1], K[..., 0, 2], K[..., 1, 2] = -k[..., 2], k[..., 1], -k[..., 0]
    K[..., 1, 0], K[..., 2, 0], K[..., 2, 1] = k[..., 2], -k[..., 1], k[..., 0]
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * (K @ K)


def vectors(R):                  # ... and back (turns well below 180 degrees)
    a = np.arccos(np.clip((np.trace(R, axis1=-2, axis2=-1) - 1) / 2, -1, 1))
    w = np.stack([R[..., 2, 1] - R[..., 1, 2], R[..., 0, 2] - R[..., 2, 0], R[..., 1, 0] - R[..., 0, 1]], -1)
    return w * np.where(a < 1e-5, 0.5, a / (2 * np.sin(np.maximum(a, 1e-5))))[..., None]


def about(axis, a):
    v = np.zeros(np.shape(a) + (3,))
    v[..., axis] = a
    return matrices(v)


def unit(v):
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def T(R):
    return np.swapaxes(R, -1, -2)


def arm(upper, fore, other):
    """Upper arm (z up the bone, x to where the elbow bends) and the bend. other: its frame when the arm is nearly straight."""
    z = -unit(upper)
    f = unit(fore)
    bend = np.arccos(np.clip((-z * f).sum(-1), -1, 1))
    x = f + z * (-z * f).sum(-1, keepdims=True)
    w = np.clip((bend - 0.15) / 0.2, 0, 1)[..., None]
    x = unit(unit(x + 1e-9) * w + other[..., :, 0] * (1 - w))
    x = unit(x - z * (x * z).sum(-1, keepdims=True))
    return np.stack([x, np.cross(z, x), z], -1), bend


def turned(v):                   # the same movement in a mirror
    return v * np.array([-1, 1, -1])


class Clip:
    """What both sources are brought to: x forward, y left, z up, everything seen from the way he goes."""


def style(path):
    d = np.load(path)
    names, par, rest = [str(n) for n in d["joint_names"]], d["joint_parents"], d["rest_joints"].astype(float)
    R = matrices(d["poses"].astype(float))
    G, p = np.zeros_like(R), np.zeros(R.shape[:-1])
    for j, q in enumerate(par):
        G[:, j] = R[:, j] if q < 0 else G[:, q] @ R[:, j]
        p[:, j] = d["transl"] if q < 0 else p[:, q] + G[:, q] @ (rest[j] - rest[q])
    M = np.array([[0, 0, 1.0], [1, 0, 0], [0, 1, 0]])        # theirs: z forward, x left, y up
    G, p, at = M @ G @ M.T, p @ M.T, names.index
    c, c.dt = Clip(), 1 / float(d["fps"])
    scale = LEG / np.linalg.norm(rest[at("LeftShin")] - rest[at("LeftLeg")] + rest[at("LeftFoot")] - rest[at("LeftShin")])
    hip = (p[:, at("LeftLeg")] + p[:, at("RightLeg")]) / 2 * scale
    k = np.ones(43) / 43                                     # about one stride
    v = np.stack([np.convolve(np.gradient(hip[:, i], c.dt), k, "same") for i in range(2)], 1)
    c.speed, way = np.linalg.norm(v, axis=1), np.unwrap(np.arctan2(v[:, 1], v[:, 0]))
    if np.median(c.speed) < 0.2:                             # he stands: where he faces
        x = G[:, at("Hips"), :, 0]
        way = np.unwrap(np.arctan2(x[:, 1], x[:, 0]))
    c.straight = np.abs(np.gradient(way, c.dt)) < 0.8
    H = T(about(2, way))
    seen = lambda x: (H @ x[..., None])[..., 0]
    c.hip, c.stand = hip, LEG + 0.0675
    c.R = [H @ G[:, at(n)] for n in ("Hips", "Spine2", "Chest", "Head")]
    c.arms = []
    for s, sign in (("Left", 1), ("Right", -1)):
        a, b, e = (p[:, at(s + n)] for n in ("Arm", "ForeArm", "Hand"))
        c.arms.append(arm(seen(b - a), seen(e - b), H @ G[:, at(s + "Arm")] @ about(0, sign * math.pi / 2)))
    c.feet, c.downs = [], []
    for s in ("Left", "Right"):
        x = (H @ G[:, at(s + "Foot")])[..., 0]
        ball, ankle = p[:, at(s + "ToeBase")] * scale, p[:, at(s + "Foot")] * scale
        still = lambda q: np.linalg.norm(np.gradient(q, c.dt, axis=0)[:, :2], axis=1)
        down = np.minimum(still(ball), still(ankle)) < 0.45
        edge = np.flatnonzero(np.diff(down.astype(int)))
        spans = [(a + 0.5, b + 0.5) for a, b in zip(edge, edge[1:]) if down[a + 1] and (b - a) * c.dt > 0.15]
        flat = np.median(np.concatenate([np.arcsin(-x[int(a + 0.35 * (b - a)):int(a + 0.5 * (b - a)) + 1, 2]) for a, b in spans])) if spans else 0
        low = np.percentile(ball[:, 2], 3)
        c.feet.append((np.arcsin(-x[:, 2]) - flat, ball - [0, 0, low]))
        c.downs.append(spans)
    c.fwd = np.stack([np.cos(way), np.sin(way)], 1)
    return c


def run_up():
    s = (SRC / "run_up_motion.inc").read_text()
    t0 = float(re.search(r"kRunUpT0 = ([-.\d]+)", s)[1])
    dofs = [(int(a), int(b)) for a, b in re.findall(r"\{(\d+), (\d+)\}", re.search(r"kRunUpDofs\[.*", s)[0])]
    rows = np.array([[float(v) for v in m.split(",")] for m in re.findall(r"\n    \{([^}]*)\}", s)])
    sign = [(0, 0, 0)] + [(1, -1, 1)] * 3 + [(-1, 1, 1), (-1, 0, 1), (-1, 0, 0), (-1, -1, -1), (-1, 0, -1), (-1, 0, 0)] \
        + [(-1, 1, 1), (1, 0, 0), (1, 0, 0), (-1, -1, -1), (1, 0, 0), (1, 0, 0)]        # kSign in code/src/body.cpp
    a = np.zeros((len(rows), 16, 3))
    for i, (j, k) in enumerate(dofs):
        a[:, j, k] = rows[:, 7 + i] * sign[j][k]
    J = about(1, a[..., 0]) @ about(0, a[..., 1]) @ about(2, a[..., 2])
    w, x, y, z = rows[:, 3:7].T
    P = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                  [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                  [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]).transpose(2, 0, 1)
    c = Clip()
    c.dt, c.hip, c.stand = 1 / 120, rows[:, :3], LEG + 0.0675
    ab = P @ J[:, 1]
    th = ab @ J[:, 2]
    c.R = [P, ab, th, th @ J[:, 3]]
    c.arms = [(th @ J[:, 4], a[:, 5, 0] * -1), (th @ J[:, 7], a[:, 8, 0] * -1)]
    c.feet = []
    for j, side in ((10, 1), (13, -1)):
        t = P @ J[:, j]
        s1 = t @ J[:, j + 1]
        f = s1 @ J[:, j + 2]
        ankle = c.hip + P @ np.array([0, side * 0.082, 0]) + t @ np.array([0, 0, -0.4074]) + s1 @ np.array([0, 0, -0.4188])
        ball = ankle + f @ BALL
        c.feet.append((np.arcsin(-f[..., 2, 0]), ball))
    row = lambda name: (float(re.search(r'"%s", ([-.\d]+)' % name, s)[1]) - t0) / c.dt
    c.downs = [[(row("leftFootDown2"), row("leftFootOff2")), (row("leftFootDown3"), row("leftFootOff3"))],
               [(row("rightFootDown2"), row("rightFootOff2")), (row("rightFootDown3"), row("rightFootOff3"))]]
    c.fwd = np.tile([1.0, 0.0], (len(rows), 1))
    c.speed = np.gradient(c.hip[:, 0], c.dt)
    c.straight = np.ones(len(rows), bool)
    return c


def at(t, y):                    # y between two frames
    i = np.clip(np.floor(t).astype(int), 0, len(y) - 2)
    u = np.reshape(t - i, np.shape(t) + (1,) * (np.ndim(y) - 1))
    return y[i] * (1 - u) + y[i + 1] * u


def columns(c):
    rel = [c.R[0]] + [T(c.R[i]) @ c.R[i + 1] for i in range(3)]
    trunk = [vectors(R) for R in rel]
    arms = [np.concatenate([vectors(T(c.R[2]) @ R), b[:, None]], 1) for R, b in c.arms]
    return trunk, arms


def table(c, least, most):
    trunk, arms = columns(c)
    waves, seen, stance, swing, beats, duties, speeds, aheads, wides = [], [], [], [], [], [], [], [], []
    for k in range(2):
        ds = c.downs[k]
        for (a, b), (a2, _) in zip(ds, ds[1:]):
            span = slice(int(a), int(a2) + 2)
            v = c.speed[span].mean()
            if not c.straight[span].all() or not least < v < most or not 0.3 < (a2 - a) * c.dt < 1.6:
                continue
            ph = np.arange(BEATS) / BEATS
            t = a + ph * (a2 - a)
            fwd = at(np.array([(a + a2) / 2]), c.fwd)[0]
            side = np.array([-fwd[1], fwd[0]])
            hip = at(np.append(t, a2), c.hip)
            x, y = hip[:, :2] @ fwd, hip[:, :2] @ side
            x, y = x - np.linspace(x[0], x[-1], BEATS + 1), y - np.linspace(y[0], y[-1], BEATS + 1)
            level = np.linspace(0, hip[-1, 2] - hip[0, 2], BEATS + 1)
            pos = np.stack([x - x[:-1].mean(), y - y[:-1].mean(), hip[:, 2] - level + level.mean() - c.stand], 1)[:-1]
            tr, ar = [at(t, q) for q in trunk], [at(t, q) for q in arms]
            if k:                # begun by the right foot: the same in the mirror
                pos, tr = pos * [1, -1, 1], [turned(q) for q in tr]
                ar = [np.concatenate([turned(q[:, :3]), q[:, 3:]], 1) for q in ar[::-1]]
            waves.append(np.concatenate([pos] + tr + ar, 1))
            pitch, ball = c.feet[k]
            stance.append(at(np.linspace(a, b, STANCE), pitch))
            sw = np.linspace(b, a2, SWING)
            q = at(sw, ball)
            f = q[:, :2] @ fwd
            swing.append(np.stack([at(sw, pitch), (f - f[0]) / (f[-1] - f[0]), q[:, 2] - np.linspace(q[0, 2], q[-1, 2], SWING)], 1))
            beats.append(1 / ((a2 - a) * c.dt))
            duties.append((b - a) / (a2 - a))
            speeds.append(v)
            down, up = at(np.array([a, b]), ball)[:, :2] @ fwd - at(np.array([a, b]), c.hip)[:, :2] @ fwd
            aheads.append(down / (down - up))
            mid = np.array([(a + b) / 2])
            wides.append(((at(mid, ball)[0, :2] - at(mid, c.hip)[0, :2]) @ side) * (1 - 2 * k) + 0.0)
    ph = np.arange(BEATS) / BEATS
    n = range(1, WAVES + 1)
    B = np.stack([np.ones(BEATS)] + [g(2 * math.pi * i * ph) for i in n for g in (np.cos, np.sin)], 1)
    body = B @ np.linalg.lstsq(B, np.mean(waves, 0), rcond=None)[0]
    meta = [float(np.mean(q)) for q in (speeds, beats, duties, aheads, wides)]
    print(f"{len(waves)} strides, %.2f m/s, %.2f strides a second, foot down %.2f, ahead %.2f, beside the hips %.3f" % tuple(meta))
    return meta, body, np.mean(stance, 0), np.mean(swing, 0)


def standing(c):
    """How the recorded man stands: the walk is counted from there, so that ours keeps his own posture."""
    trunk, arms = columns(c)
    q = np.concatenate([np.zeros((len(c.hip), 2)), c.hip[:, 2:] - c.stand] + trunk + arms, 1).mean(0)
    m = np.concatenate([q[:3]] + [turned(q[3 + 3 * i:6 + 3 * i]) for i in range(4)] + [turned(q[19:22]), q[22:], turned(q[15:18]), q[18:19]])
    return (q + m) / 2


def main():
    src = Path(sys.argv[1])
    stands = standing(style(src / "Neutral_ID.npz"))
    print("stands", stands.round(3))
    gaits = [("walk", style(src / "Neutral_FW.npz"), 0.7, 2), ("jog", style(src / "Neutral_FR.npz"), 1.3, 3), ("run", run_up(), 0, 9)]
    out = ["// Generated by tools/make_gait.py: walk and jog from the 100STYLE dataset (Ian Mason, CC BY 4.0; averaged, changed to",
           "// fit our figure), run from run_up_motion.inc. Do not edit by hand.",
           "// body: a stride from where the left foot comes down. Hips forward, left, up from standing (m); then how pelvis (seen",
           "// from the way he goes), abdomen, thorax and head are turned from the one below (rotation vectors), upper arm and",
           "// elbow left, upper arm and elbow right. stance: the foot's pitch. swing: its pitch, how far it has come, its height (m).",
           "struct Gait {", "    const char* name;", "    double speed, beat, duty, ahead, wide;   // m/s, strides a second, share a foot is down, share of that way before the hips, how far beside them (m)",
           f"    double body[{BEATS}][23], stance[{STANCE}], swing[{SWING}][3];", "};", "constexpr Gait kGaits[] = {"]
    row = lambda r: "{" + ", ".join(("%.4f" % v).rstrip("0").rstrip(".") if abs(v) >= 5e-5 else "0" for v in r) + "}"
    for name, c, least, most in gaits:
        print(name, end=": ")
        meta, body, stance, swing = table(c, least, most)
        if name == "run":        # there he leans far into the round-off to come; about in the hall he runs upright, as in runTall()
            body[:, 4] += 0.20 - body[:, 4].mean()
        else:
            body -= stands
            body[:, [18, 22]] += 0.12    # our figure's elbows as he stands (roam.cpp)
            body[:, 15] += 0.09
            body[:, 19] -= 0.09
        out.append('    {"%s", %s,' % (name, ", ".join("%.3f" % v for v in meta)))
        out.append("     {" + ",\n      ".join(row(r) for r in body) + "},")
        out.append("     " + row(stance) + ",")
        out.append("     {" + ",\n      ".join(row(r) for r in swing) + "}},")
    out.append("};")
    (SRC / "gait_motion.inc").write_text("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
