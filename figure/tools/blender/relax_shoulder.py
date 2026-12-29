"""The shoulder shape we want, for a set of arm poses (numpy corrective smooth, relax_np.py; no Blender).

    relax_shoulder.py <figure.glb> <work dir> <set>      set: clip:step (e.g. whip:4), rand1, rand2, rand3,
                                                         or game1 / game2 (the halves of clips/game_poses.npz)

clips/game_poses.npz: 56 frames picked for arm-pose spread from the game's own passes (whips, double back,
handspring, twists, the salute after landing; segment frames as the game dumps them), so the correction is
trained on the arm poses the game really shows (2026-12-23: the salute's arms-up V was outside the random sets).

A corrective smooth bound to the bind pose relaxes the skinned body round the shoulders; the singlet is laid
on the relaxed skin. Written to pose_<set>.npz as bind-space offsets of position and normal.

The normal offsets are smoothed over the skin (NORMAL_SMOOTH passes): raw, they are noisy where the skin
folds (front armpit with the arm down) and the game drew a dark pinched pocket there.

RELAX_HANG: passes for an arm that hangs, instead of RELAX_IT. The woman gets few: on her slim arms the full number
rounded the shoulders off (5 cm lost across them). Raised arms need the full number, or a notch stays on top.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dressed import Dressed, vertex_normals  # noqa: E402
from relax_np import Relax  # noqa: E402
from game_skin import BIND_O, S, bind_angles, bones, clip_frames, pose, skin, unrotate, unskin  # noqa: E402

ARMS = [S['upperarm_l'], S['upperarm_r']]
NORMAL_SMOOTH = int(os.environ.get("NORMAL_SMOOTH", 20))
RELAX_HANG = int(os.environ.get("RELAX_HANG", 30 if "_female_" in os.environ.get("FIG_RB_MODEL", "") else 0))   # 0: as RELAX_IT


def hanging(R, V):
    """Per vertex 1 where the arm of its side hangs, 0 from 100 degrees up."""
    up = [np.degrees(np.arccos(np.clip(-(R[2].T @ -R[a][:, 2])[2], -1, 1))) for a in ARMS]
    k = [np.clip((100 - u) / 60, 0, 1) for u in up]
    left = np.clip(.5 + V[:, 1] / .04, 0, 1)
    return (left * k[0] + (1 - left) * k[1])[:, None]


def smooth_field(P, X, passes):
    for _ in range(passes):
        X = .5 * (X + P @ X)
    return X


def poses(which):
    if which.startswith('game'):
        z = np.load(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'clips', 'game_poses.npz'))
        k = int(which[4:]) - 1
        return [(R.astype(float), o.astype(float)) for R, o in zip(z['R'][k::2], z['o'][k::2])]
    if ':' in which:
        name, step = which.split(':')
        return clip_frames(name)[::int(step)]
    rng, out = np.random.default_rng(int(which[4:])), []
    for _ in range(28):
        a = bind_angles()
        for arm in ARMS:
            flex = rng.uniform(2.5, 3.6) if which == 'rand3' else rng.uniform(-1.4, 3.4)   # rand3: arms overhead
            a[arm] = [flex, rng.uniform(-.3, 1.), rng.uniform(-1.9, .3)]
        out.append(pose(BIND_O[0], [1, 0, 0, 0], a))
    return out


def main(glb, work, which):
    d = Dressed(glb, work)
    g, relax = d.kit['singlet'], Relax(d.V, d.F, d.mask)
    light = Relax(d.V, d.F, d.mask, iterations=RELAX_HANG) if RELAX_HANG else None
    body, cloth = (d.V, d.J, d.W), (g.V, g.J, g.W)
    cloth_n = vertex_normals(g.V, g.F)
    offsets, normals, arms = [], [], []
    for R, o in poses(which):
        b = bones(R, o)
        X = skin(*body, b)
        Y = relax(X)
        if light:
            Y = Y + hanging(R, d.V) * (light(X) - Y)
        N = vertex_normals(Y, d.F)
        Yc = g.on(Y, N)
        offsets.append(np.r_[unskin(*body, b, Y)[d.sel], unskin(*cloth, b, Yc)[d.singlet_sel]])
        dn = smooth_field(relax.P, unrotate(*body, b, N) - d.N, NORMAL_SMOOTH)
        normals.append(np.r_[dn[d.sel],
                             (unrotate(*cloth, b, vertex_normals(Yc, g.F)) - cloth_n)[d.singlet_sel]])
        arms.append([R[2].T @ R[a] for a in ARMS])
    np.savez(os.path.join(work, f"pose_{which.replace(':', '_')}.npz"),
             offsets=np.float32(offsets), normals=np.float32(normals), arms=np.array(arms))
    print(which, len(arms), 'poses')


if __name__ == '__main__':
    main(*sys.argv[1:4])
