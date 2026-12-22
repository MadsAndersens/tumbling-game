"""Texture baking in UV space: rasterise the mesh's UV triangles into texels, evaluate
3D procedural fields at each texel's bind-pose surface point, write PNG maps.
All maps are generated here (no photo textures): skin, fabric, hair."""
import io
import numpy as np
from scipy import ndimage
from PIL import Image


# ---------------------------------------------------------------- rasterisation
def raster(FUV, size):
    """FUV (m,3,2) per-corner UVs in [0,1] (glTF, v down). Returns (iy, ix, tri, bary) for every
    texel whose centre lies in a triangle."""
    P = FUV * size - 0.5                      # texel centre (i+0.5) -> i
    lo = np.floor(P.min(1)).astype(int) + 0
    hi = np.ceil(P.max(1)).astype(int)
    w = hi - lo + 1
    out = []
    # bucket triangles by bbox size so each bucket is one vectorised pass
    bw = np.maximum(w[:, 0], w[:, 1])
    for B in np.unique(np.minimum(2 ** np.ceil(np.log2(np.maximum(bw, 1))).astype(int), 4096)):
        sel = np.nonzero((bw <= B) & (bw > B // 2) if B > 1 else (bw <= 1))[0]
        for chunk in np.array_split(sel, max(1, len(sel) * B * B // 4_000_000 + 1)):
            if not len(chunk): continue
            gy, gx = np.mgrid[0:B, 0:B]
            X = lo[chunk, 0][:, None] + gx.reshape(-1)[None]
            Y = lo[chunk, 1][:, None] + gy.reshape(-1)[None]
            a, b, c = P[chunk, 0], P[chunk, 1], P[chunk, 2]
            v0, v1 = b - a, c - a
            den = v0[:, 0] * v1[:, 1] - v1[:, 0] * v0[:, 1]
            den = np.where(np.abs(den) < 1e-12, 1e-12, den)
            px, py = X - a[:, 0:1], Y - a[:, 1:2]
            l1 = (px * v1[:, 1:2] - py * v1[:, 0:1]) / den[:, None]
            l2 = (v0[:, 0:1] * py - v0[:, 1:2] * px) / den[:, None]
            l0 = 1 - l1 - l2
            e = -1e-6
            ok = (l0 >= e) & (l1 >= e) & (l2 >= e) & (X >= 0) & (Y >= 0) & (X < size) & (Y < size)
            r, k = np.nonzero(ok)
            out.append((Y[r, k], X[r, k], chunk[r], np.c_[l0[r, k], l1[r, k], l2[r, k]]))
    iy = np.concatenate([o[0] for o in out]); ix = np.concatenate([o[1] for o in out])
    tri = np.concatenate([o[2] for o in out]); bary = np.concatenate([o[3] for o in out])
    # a texel on a shared edge is hit twice: keep one
    _, first = np.unique(iy * size + ix, return_index=True)
    return iy[first], ix[first], tri[first], bary[first]


class Bake:
    """Texel set of one mesh: positions/normals/tangents at each covered texel."""
    def __init__(self, V, N, T4, F, UV, size):
        self.size = size
        FUV = UV[F]
        self.iy, self.ix, self.tri, self.bary = raster(FUV, size)
        self.F = F
        self.mask = np.zeros((size, size), bool); self.mask[self.iy, self.ix] = True
        self.P = self.interp(V)
        n = self.interp(N); self.N = n / np.linalg.norm(n, axis=1, keepdims=True)
        t = self.interp(T4[:, :3]); t -= self.N * (t * self.N).sum(1, keepdims=True)
        self.T = t / np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-9)
        self.w = np.sign(self.interp(T4[:, 3:4])[:, 0]); self.w[self.w == 0] = 1
        self.B = self.w[:, None] * np.cross(self.N, self.T)
        # metres per texel (from each triangle's 3D / uv area ratio)
        p = V[F]; q = UV[F] * size
        a3 = 0.5 * np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1)
        a2 = 0.5 * np.abs((q[:, 1, 0] - q[:, 0, 0]) * (q[:, 2, 1] - q[:, 0, 1]) - (q[:, 2, 0] - q[:, 0, 0]) * (q[:, 1, 1] - q[:, 0, 1]))
        self.mpt = np.sqrt(a3 / np.maximum(a2, 1e-12))[self.tri]

    def interp(self, X):
        X = np.asarray(X, float)
        if X.ndim == 1: X = X[:, None]
        f = self.F[self.tri]
        return (X[f[:, 0]] * self.bary[:, 0:1] + X[f[:, 1]] * self.bary[:, 1:2] + X[f[:, 2]] * self.bary[:, 2:3])

    def image(self, vals, fill=0.0, dilate=True):
        """Texel values (k,c) -> (size,size,c) image; empty texels take the nearest covered value
        (so mip levels and bilinear filtering never pull in background at UV seams)."""
        vals = np.asarray(vals, float)
        if vals.ndim == 1: vals = vals[:, None]
        img = np.full((self.size, self.size, vals.shape[1]), fill, float)
        img[self.iy, self.ix] = vals
        if dilate:
            _, (jy, jx) = ndimage.distance_transform_edt(~self.mask, return_indices=True)
            img = img[jy, jx]
        return img

    def to_texture(self, field):
        """A field given on the texel set (k,) -> full image grid with dilation."""
        return self.image(field)[..., 0]


# ---------------------------------------------------------------- noise
def _hash(ix, iy, iz, seed):
    h = (ix * 73856093) ^ (iy * 19349663) ^ (iz * 83492791) ^ (seed * 2654435761)
    h = (h ^ (h >> 13)) * 1274126177
    return ((h ^ (h >> 16)) & 0xFFFFFF) / float(0xFFFFFF)


def vnoise(P, scale, seed=0):
    """Smooth value noise in [-1,1] at 3D points P (metres), feature size 1/scale."""
    Q = P * scale
    i = np.floor(Q).astype(np.int64); f = Q - i
    u = f * f * (3 - 2 * f)
    out = 0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                w = (u[:, 0] if dx else 1 - u[:, 0]) * (u[:, 1] if dy else 1 - u[:, 1]) * (u[:, 2] if dz else 1 - u[:, 2])
                out = out + w * _hash(i[:, 0] + dx, i[:, 1] + dy, i[:, 2] + dz, seed)
    return 2 * out - 1


def fbm(P, scale, octaves=4, seed=0, gain=0.5):
    s, a, tot, norm = scale, 1.0, 0, 0
    for o in range(octaves):
        tot = tot + a * vnoise(P, s, seed + 17 * o); norm += a
        s *= 2.03; a *= gain
    return tot / norm


def cells(P, scale, seed=0):
    """Worley-like: distance (in cell units) from each point to the nearest jittered feature point."""
    Q = P * scale
    i = np.floor(Q).astype(np.int64)
    best = np.full(len(P), 9.0)
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                c = i + np.array([dx, dy, dz])
                j = np.stack([_hash(c[:, 0], c[:, 1], c[:, 2], seed + k) for k in range(3)], 1)
                best = np.minimum(best, np.linalg.norm(c + j - Q, axis=1))
    return best


# ---------------------------------------------------------------- map helpers
def height_to_normal(Hgrid, mpt_grid, strength=1.0):
    """Tangent-space normal map from a height image in metres; mpt_grid = metres per texel.
    Convention (glTF / OpenGL): T = +u (right in the image), B = up in the image
    (towards smaller glTF v, i.e. smaller row index) -- see uvmesh.tangents."""
    gy, gx = np.gradient(Hgrid)
    sx = -strength * gx / mpt_grid           # -dh/dT
    sy = strength * gy / mpt_grid            # -dh/dB, B = -rows
    n = np.dstack([sx, sy, np.ones_like(sx)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    return n


def pack_normal(n):
    if np.asarray(n).dtype == np.uint8: return n
    """OpenGL convention (+Y up in image space): green = 0.5 + 0.5 * dot(n, B_up)."""
    return np.clip(np.round((n * 0.5 + 0.5) * 255), 0, 255).astype(np.uint8)


def png_bytes(img, mode=None):
    a = np.asarray(img)
    if a.dtype != np.uint8:
        a = np.clip(np.round(a * 255), 0, 255).astype(np.uint8)
    im = Image.fromarray(a, mode) if mode else Image.fromarray(a)
    b = io.BytesIO(); im.save(b, "PNG", compress_level=6)
    return b.getvalue()


def linear_to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, 12.92 * c, 1.055 * np.power(c, 1 / 2.4) - 0.055)


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)
