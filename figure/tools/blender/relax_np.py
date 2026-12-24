"""Corrective smooth in numpy (no Blender): the same idea as Blender's Corrective Smooth modifier
bound to the rest shape. Defaults (uniform weights, 500 passes of factor 0.5) were picked against the
Blender-made pair of PR 2 in the game's round-off close-ups (2026-12-22); RELAX_W / RELAX_IT override.

Bind: S0 = smooth(V0); each vertex's detail d = V0 - S0 is stored in a frame of the smoothed rest
surface (tangent, bitangent, normal). Pose: S = smooth(X); out = S + d in the same frame of S.
Smoothing moves vertex i by factor * mask_i towards the length-weighted mean of its neighbours, so
mask 0 leaves the skin as skinned, and volume-losing artefacts of skinning (pinched or bulging
shoulders) are relaxed while the surface detail (muscle shape, skin texture relief) is kept.

Where the result is still squashed (vertex area below UNCRUMPLE_LO of the rest area, as in the front
armpit fold with the arm down) the re-added detail crumples into a pinched dimple, so those vertices get
UNCRUMPLE_IT more passes of plain smoothing (no detail), faded in over UNCRUMPLE_SPAN of area ratio."""
import os

import numpy as np
from scipy import sparse


UNCRUMPLE_LO = float(os.environ.get("UNCRUMPLE_LO", .85))
UNCRUMPLE_SPAN = float(os.environ.get("UNCRUMPLE_SPAN", .35))
UNCRUMPLE_IT = int(os.environ.get("UNCRUMPLE_IT", 80))
UNFOLD_COS = float(os.environ.get("UNFOLD_COS", .5))     # triangles more than ~60 deg off the smoothed surface


def _vertex_area(V, F):
    a = np.linalg.norm(np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]), axis=1) / 6
    return sum(np.bincount(F[:, k], a, len(V)) for k in range(3))


def _vertex_normals(V, F):
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    N = np.zeros_like(V)
    for k in range(3):
        for c in range(3):
            N[:, c] += np.bincount(F[:, k], n[:, c], len(V))
    return N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)


class Relax:
    def __init__(self, V, F, mask, iterations=int(os.environ.get("RELAX_IT", 500)), factor=.5):
        V = np.asarray(V, float); F = np.asarray(F, int)
        E = np.unique(np.sort(np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1), axis=0)
        L = np.linalg.norm(V[E[:, 0]] - V[E[:, 1]], axis=1)
        w = {"inv": 1 / np.maximum(L, 1e-5), "len": L, "uni": np.ones_like(L)}[os.environ.get("RELAX_W", "uni")]
        n = len(V)
        A = sparse.coo_matrix((np.r_[w, w], (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), shape=(n, n)).tocsr()
        deg = np.asarray(A.sum(1)).ravel()
        self.P = sparse.diags(1 / np.maximum(deg, 1e-12)) @ A  # neighbour mean
        self.a = (factor * np.clip(mask, 0, 1))[:, None]
        self.F, self.iterations, self.mask = F, iterations, np.clip(mask, 0, 1)
        self.area0 = _vertex_area(V, F)
        # one fixed neighbour per vertex for the tangent direction
        self.nb = np.full(n, -1); self.nb[E[:, 0]] = E[:, 1]; self.nb[E[:, 1]] = E[:, 0]
        S0 = self._smooth(V)
        self.d = np.einsum('nij,nj->ni', self._frames(S0), V - S0)

    def _smooth(self, X):
        X = X.copy()
        for _ in range(self.iterations):
            X += self.a * (self.P @ X - X)
        return X

    def _frames(self, S):
        """Rows t, b, n per vertex (n,3,3)."""
        N = _vertex_normals(S, self.F)
        t = S[self.nb] - S
        t -= (t * N).sum(1, keepdims=True) * N
        t /= np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-12)
        return np.stack([t, np.cross(N, t), N], 1)

    def _uncrumple(self, X, S=None):
        ratio = _vertex_area(X, self.F) / np.maximum(self.area0, 1e-12)
        w = np.clip((UNCRUMPLE_LO - ratio) / UNCRUMPLE_SPAN, 0, 1) * self.mask
        if S is not None:
            # folded skin: triangles turned against the smoothed surface (the front armpit fold with
            # the arms up in a V) are not squashed, so the area test misses them
            f = self.F
            nx = np.cross(X[f[:, 1]] - X[f[:, 0]], X[f[:, 2]] - X[f[:, 0]])
            ns = np.cross(S[f[:, 1]] - S[f[:, 0]], S[f[:, 2]] - S[f[:, 0]])
            c = (nx * ns).sum(1) / np.maximum(np.linalg.norm(nx, axis=1) * np.linalg.norm(ns, axis=1), 1e-18)
            bad = np.clip((UNFOLD_COS - c) / .4, 0, 1)
            wf = np.zeros(len(X))
            for k in range(3):
                np.maximum.at(wf, f[:, k], bad)
            w = np.maximum(w, wf * self.mask)
        for _ in range(6):                                   # spread a few rings so the edge is soft
            w = np.maximum(w, .7 * (self.P @ w))
        w = .5 * w[:, None]
        for _ in range(UNCRUMPLE_IT):
            X = X + w * (self.P @ X - X)
        return X

    def __call__(self, X):
        S = self._smooth(np.asarray(X, float))
        return self._uncrumple(S + np.einsum('nij,ni->nj', self._frames(S), self.d), S)
