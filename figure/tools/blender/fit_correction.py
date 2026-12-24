"""Fits the relaxed shoulders as offsets driven by the arm's rotation and writes the file the game reads.

    fit_correction.py <figure.glb> <work dir> <shoulder_correction.bin> [--check]

Per arm: 24 features of R = R_thorax^T R_upperarm -> 10 weights -> offsets (game/src/shoulder_fix.cpp).
--check also leaves out one set at a time and prints how far the rest predicts it from Blender's shape.
"""
import glob
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dressed import Dressed  # noqa: E402
from game_skin import BIND_R, S  # noqa: E402

COMPONENTS, RIDGE = 10, .1


def features(R):
    x, z = R[:, 0], R[:, 2]
    return np.r_[R.ravel(), np.outer(z, z)[np.triu_indices(3)], np.outer(z, x).ravel()]


BIND = np.array([features(BIND_R[2].T @ BIND_R[S['upperarm_' + s]]) for s in 'lr'])


def fit(arms, X, sides):
    """Per side (coefficients [24, K], basis [K, vertices * 3])."""
    out = []
    for s, m in enumerate(sides):
        A = np.array([features(R[s]) - BIND[s] for R in arms])
        C = np.linalg.solve(A.T @ A + RIDGE * np.eye(A.shape[1]), A.T @ X[:, m].reshape(len(X), -1))
        basis = np.linalg.svd(A @ C, full_matrices=False)[2][:COMPONENTS]
        out.append((C @ basis.T, basis))
    return out


def error(model, arms, X, sides):
    e = np.zeros(X.shape[:2])
    for s, (m, (coef, basis)) in enumerate(zip(sides, model)):
        A = np.array([features(R[s]) - BIND[s] for R in arms])
        e[:, m] = np.linalg.norm((A @ coef @ basis).reshape(len(X), -1, 3) - X[:, m], axis=2)
    return e


def write(path, d, sides, models):
    floats = lambda a: np.asarray(a).astype('<f4').tobytes()
    b = b'TSC1' + struct.pack('<II', COMPONENTS, 2) + floats(BIND)
    b += b''.join(floats(model[s][0]) for model in models for s in (0, 1))
    split = len(d.sel)
    for name, to_welded, sel, at in (('body', d.inv, d.sel, 0),
                                     ('singlet', d.kit['singlet'].data['split_vertex'], d.singlet_sel, split)):
        b += name.encode().ljust(16, b'\0') + struct.pack('<I', len(to_welded))
        for s, m in enumerate(sides):
            column = np.where(m, np.cumsum(m) - 1, -1)                    # training vertex -> basis column
            lookup = np.full(to_welded.max() + 1, -1)
            lookup[sel] = column[at:at + len(sel)]
            column = lookup[to_welded]                                    # glb vertex -> basis column
            v = np.nonzero(column >= 0)[0]
            b += struct.pack('<I', len(v)) + v.astype('<u4').tobytes()
            for model in models:
                X = model[s][1].reshape(COMPONENTS, -1, 3)[:, column[v]]
                scale = np.maximum(np.abs(X).max((1, 2)), 1e-12) / 32767
                b += floats(scale) + np.round(X / scale[:, None, None]).astype('<i2').tobytes()
    with open(path, 'wb') as f:
        f.write(b)
    print(path, len(b) // 1024, 'KB')


def main(glb, work, out, check=False):
    d = Dressed(glb, work)
    sets = {os.path.basename(p)[5:-4]: np.load(p) for p in sorted(glob.glob(os.path.join(work, 'pose_*.npz')))}
    offsets, normals, arms = (np.concatenate([z[k] for z in sets.values()]).astype(float) for k in ('offsets', 'normals', 'arms'))
    which = np.concatenate([[n] * len(z['arms']) for n, z in sets.items()])
    left = np.r_[d.V[d.sel], d.kit['singlet'].V[d.singlet_sel]][:, 1] > 0
    sides = (left, ~left)
    if check:
        for name in sets:
            t = which == name
            e = error(fit(arms[~t], offsets[~t], sides), arms[t], offsets[t], sides)
            print('%-20s left out: p99 %5.1f mm without, %5.1f mm with, worst pose %5.1f' % (
                name, np.percentile(np.linalg.norm(offsets[t], axis=2), 99) * 1e3, np.percentile(e, 99) * 1e3,
                np.percentile(e, 99, axis=1).max() * 1e3))
    write(out, d, sides, [fit(arms, X, sides) for X in (offsets, normals)])


if __name__ == '__main__':
    main(*sys.argv[1:4], check='--check' in sys.argv)
