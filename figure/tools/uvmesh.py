"""UV-carrying mesh helpers: Loop subdivision with per-corner UVs, seam splitting, tangents."""
import numpy as np


def loop_subdivide(V, F, FUV=None, X=None):
    """One Loop step on a welded triangle mesh.
    V (n,3) positions, F (m,3) faces, FUV (m,3,2) per-corner UVs (optional),
    X (n,k) extra per-vertex attributes smoothed like the positions (optional).
    Returns V2, F2 (4m,3; face i -> faces 4i..4i+3), FUV2, X2."""
    n, m = len(V), len(F)
    A = V if X is None else np.c_[V, X]
    e = np.sort(np.stack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]], 1).reshape(-1, 2), 1)
    E, inv, cnt = np.unique(e, axis=0, return_inverse=True, return_counts=True)
    inv = inv.reshape(m, 3)
    ne = len(E)
    # edge points: 3/8 (a+b) + 1/8 (c+d); boundary edges: midpoint
    opp = F[:, [2, 0, 1]].reshape(-1)          # vertex opposite each (face, edge k)
    osum = np.zeros((ne, A.shape[1])); np.add.at(osum, inv.reshape(-1), A[opp])
    mid = A[E[:, 0]] + A[E[:, 1]]
    bnd = cnt == 1
    EP = np.where(bnd[:, None], 0.5 * mid, 0.375 * mid + 0.125 * osum)
    # vertex points
    nb = np.zeros((n, A.shape[1])); deg = np.zeros(n)
    np.add.at(nb, E[:, 0], A[E[:, 1]]); np.add.at(nb, E[:, 1], A[E[:, 0]])
    np.add.at(deg, E[:, 0], 1); np.add.at(deg, E[:, 1], 1)
    beta = np.where(deg == 3, 3 / 16, 3 / (8 * np.maximum(deg, 1)))
    VP = (1 - deg * beta)[:, None] * A + beta[:, None] * nb
    bv = np.zeros(n, bool); bv[E[bnd].reshape(-1)] = True
    if bv.any():
        bs = np.zeros((n, A.shape[1]))
        np.add.at(bs, E[bnd, 0], A[E[bnd, 1]]); np.add.at(bs, E[bnd, 1], A[E[bnd, 0]])
        VP[bv] = 0.75 * A[bv] + 0.125 * bs[bv]
    A2 = np.vstack([VP, EP])
    a, b, c = F.T
    ab, bc, ca = (inv[:, 0] + n), (inv[:, 1] + n), (inv[:, 2] + n)
    F2 = np.stack([np.c_[a, ab, ca], np.c_[ab, b, bc], np.c_[ca, bc, c], np.c_[ab, bc, ca]], 1).reshape(-1, 3)
    FUV2 = None
    if FUV is not None:
        u0, u1, u2 = FUV[:, 0], FUV[:, 1], FUV[:, 2]
        m01, m12, m20 = 0.5 * (u0 + u1), 0.5 * (u1 + u2), 0.5 * (u2 + u0)
        FUV2 = np.stack([np.stack([u0, m01, m20], 1), np.stack([m01, u1, m12], 1),
                         np.stack([m20, m12, u2], 1), np.stack([m01, m12, m20], 1)], 1).reshape(-1, 3, 2)
    return A2[:, :3], F2, FUV2, (A2[:, 3:] if X is not None else None)


def split_by_uv(F, FUV, tol=1e-6):
    """Split vertices at UV seams. Returns vid (k,) index into the welded vertices,
    Fs (m,3) faces into the split vertices, UV (k,2)."""
    key = np.c_[F.reshape(-1), np.round(FUV.reshape(-1, 2) / tol).astype(np.int64)]
    uk, idx, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    return F.reshape(-1)[idx], inv.reshape(-1, 3), FUV.reshape(-1, 2)[idx]


def tangents(V, N, F, UV):
    """Per-vertex tangents (x,y,z,w) for glTF normal maps (OpenGL, green up).
    UV are glTF uv (v down the image). T follows +u; w = handedness so that
    B = w * cross(N, T) points up the image (towards smaller v), as tangents
    exported from a v-up tool and read by three.js / the game expect."""
    UV = np.c_[UV[:, 0], 1.0 - UV[:, 1]]
    p0, p1, p2 = V[F[:, 0]], V[F[:, 1]], V[F[:, 2]]
    t0, t1, t2 = UV[F[:, 0]], UV[F[:, 1]], UV[F[:, 2]]
    e1, e2 = p1 - p0, p2 - p0
    d1, d2 = t1 - t0, t2 - t0
    r = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
    r = np.where(np.abs(r) < 1e-12, 1e-12, r)
    T = (e1 * d2[:, 1:2] - e2 * d1[:, 1:2]) / r[:, None]
    B = (e2 * d1[:, 0:1] - e1 * d2[:, 0:1]) / r[:, None]
    # weight by 3D area (r carries the uv area sign; the normalised directions are what matter)
    area = np.linalg.norm(np.cross(e1, e2), axis=1)
    T *= (area / np.maximum(np.linalg.norm(T, axis=1), 1e-12))[:, None]
    B *= (area / np.maximum(np.linalg.norm(B, axis=1), 1e-12))[:, None]
    Tv = np.zeros_like(V); Bv = np.zeros_like(V)
    for k in range(3):
        np.add.at(Tv, F[:, k], T); np.add.at(Bv, F[:, k], B)
    Tv -= N * (Tv * N).sum(1, keepdims=True)
    bad = np.linalg.norm(Tv, axis=1) < 1e-12
    if bad.any():   # any vector perpendicular to N
        alt = np.where(np.abs(N[bad, 0:1]) < 0.9, [[1, 0, 0]], [[0, 1, 0]])
        Tv[bad] = alt - N[bad] * (alt * N[bad]).sum(1, keepdims=True)
    Tv /= np.linalg.norm(Tv, axis=1, keepdims=True)
    w = np.sign((np.cross(N, Tv) * Bv).sum(1)); w[w == 0] = 1
    return np.c_[Tv, w]


def vertex_normals(V, F):
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    N = np.zeros_like(V)
    for k in range(3):
        np.add.at(N, F[:, k], n)
    return N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)
