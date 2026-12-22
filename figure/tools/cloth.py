"""Competition kit and hair: UV atlas (xatlas) on the garment shells, procedural maps baked per texel.

Design is generic (no real brand, flag or federation mark), after the look of men's kits at the
2025/2026 Worlds: white stretch singlet with navy side panels and red piping, short red shorts.
"""
import numpy as np
import xatlas
from scipy.spatial import cKDTree
import uvmesh
from bake import Bake, fbm, vnoise, smoothstep, height_to_normal, linear_to_srgb, pack_normal, png_bytes


def srgb2lin(c):
    c = np.asarray(c, float)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


WHITE = srgb2lin([0.90, 0.90, 0.89])
NAVY = srgb2lin([0.07, 0.10, 0.24])
RED = srgb2lin([0.70, 0.07, 0.09])
SHORTS = srgb2lin([0.66, 0.06, 0.07])
HAIR = srgb2lin([0.17, 0.115, 0.08])
HAIR_TIP = srgb2lin([0.30, 0.21, 0.15])


def atlas(V, F):
    """xatlas UVs. Returns vmap (k,) into V, faces into the split vertices, UV (k,2) in [0,1]."""
    vmap, Fs, UV = xatlas.parametrize(V.astype(np.float32), F.astype(np.uint32))
    return vmap.astype(np.int64), Fs.astype(np.int64), UV.astype(np.float64)


def edge_distance(V, F, Pq, edge_mask):
    """Distance from query points to the nearest vertex flagged as a cut edge."""
    if not edge_mask.any():
        return np.full(len(Pq), 1.0)
    return cKDTree(V[edge_mask]).query(Pq)[0]


def stitches(d, at, pitch_noise, width=0.0007):
    """A row of stitches at distance `at` from an edge: a dashed groove (height < 0)."""
    line = np.exp(-((d - at) / width) ** 2)
    return line * smoothstep(0.1, 0.4, pitch_noise)


def singlet_maps(bk, edge_d, zt):
    P = bk.P; x, y, z = P[:, 0], np.abs(P[:, 1]), P[:, 2]
    # side panels: from the armhole down to the waist, edge running diagonally in to the hips
    zp = zt - 0.17
    y_p = np.where(z < zp, 0.175 - (zp - z) * 0.40, 0.175 + (z - zp) * 2.0)
    s = y - y_p
    panel = smoothstep(-0.0008, 0.0008, s)
    piping = smoothstep(-0.0145, -0.0135, s) * (1 - smoothstep(-0.0065, -0.0055, s))
    binding = 1 - smoothstep(0.0075, 0.0085, edge_d)          # navy edge binding at neck and armholes
    C = np.tile(WHITE, (len(P), 1))
    C = C * (1 - panel[:, None]) + panel[:, None] * NAVY
    C = C * (1 - piping[:, None]) + piping[:, None] * RED
    C = C * (1 - binding[:, None]) + binding[:, None] * NAVY
    knit = fbm(P, 2500, 2, seed=71)
    C *= (1 + 0.025 * knit)[:, None]
    # height: knit, seam at the panel edge, hem stitching parallel to the binding
    dash = 0.5 + 0.5 * np.sin((P[:, 0] * 3 + P[:, 1] * 2 + P[:, 2] * 5) * 2600)
    H = 0.00002 * knit
    H -= 0.00025 * np.exp(-(s / 0.0009) ** 2)
    H += 0.00012 * smoothstep(0.004, 0.0, np.abs(s + 0.01) - 0.0045)
    H -= 0.0002 * (stitches(edge_d, 0.0095, dash) + stitches(edge_d, 0.0045, dash))
    H += 0.00025 * smoothstep(0.0095, 0.007, edge_d)          # the folded binding stands proud
    rough = 0.48 - 0.06 * panel + 0.03 * knit
    return C, H, rough


def shorts_maps(bk, edge_d, waist_z, band):
    P = bk.P; z = P[:, 2]
    knit = fbm(P, 2200, 2, seed=81)
    C = np.tile(SHORTS, (len(P), 1)) * (1 + 0.03 * knit)[:, None]
    wb = smoothstep(waist_z - band - 0.001, waist_z - band + 0.001, z)
    ribs = 0.5 + 0.5 * np.sin(z * 2 * np.pi / 0.004)
    dash = 0.5 + 0.5 * np.sin((P[:, 0] * 3 + P[:, 1] * 5) * 2400)
    side = np.exp(-((P[:, 0] - 0.0) / 0.0012) ** 2) * smoothstep(0.08, 0.10, np.abs(P[:, 1]))   # side seams
    hem = smoothstep(waist_z - 0.06, waist_z - 0.08, z)          # leg openings only (not the waist edge)
    H = 0.00002 * knit + wb * 0.00012 * ribs
    H -= 0.0003 * np.exp(-((z - (waist_z - band)) / 0.0012) ** 2)
    H -= 0.0002 * side
    H -= 0.0002 * hem * (stitches(edge_d, 0.016, dash) + stitches(edge_d, 0.010, dash))
    H += 0.0002 * hem * smoothstep(0.018, 0.014, edge_d)
    C *= (1 - 0.08 * wb)[:, None]
    rough = 0.52 + 0.04 * knit + 0.08 * wb
    return C, H, rough


def hair_maps(bk, edge_d, head):
    """Short athletic cut: strands flow from the crown forward over the top, down at sides and back."""
    P = bk.P
    L = (P - head["o"]) @ head["R"]
    crown = np.array([-0.045, 0.0, 0.245])
    d = L - crown
    flow = d / np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-6)
    flow[:, 2] = np.minimum(flow[:, 2], -0.2)                 # always some downward lie
    flow = flow @ head["R"].T
    flow -= bk.N * (flow * bk.N).sum(1, keepdims=True)
    flow /= np.maximum(np.linalg.norm(flow, axis=1, keepdims=True), 1e-9)
    side = np.cross(bk.N, flow)
    # strands: noise stretched along the flow (long) and fine across it
    a = (P @ np.eye(3))
    u = (a * flow).sum(1); v = (a * side).sum(1); w = (a * bk.N).sum(1)
    Q = np.c_[u * 60, v * 1400, w * 60]
    st = 0.6 * vnoise(Q, 1.0, 91) + 0.4 * vnoise(Q * np.array([1.7, 2.3, 1.7]), 1.0, 92)
    clump = fbm(P, 90, 2, seed=93)
    H = 0.0003 * st + 0.0006 * clump
    tip = smoothstep(0.012, 0.0, edge_d)
    C = HAIR * (1 + 0.25 * st + 0.15 * clump)[:, None]
    C = C * (1 - 0.5 * tip[:, None]) + 0.5 * tip[:, None] * HAIR_TIP
    # feathered hairline: coverage falls off over the last ~8 mm, broken up into strands
    # soft, irregular hairline: a wobbly line (cm scale), widow's-peak-free, thinning out over
    # ~15 mm into separate strands; the cap stops ~6 mm below where hair looks solid
    wob = 0.004 * fbm(P, 45, 2, seed=95) + 0.002 * fbm(P, 160, 2, seed=96)
    dens = smoothstep(0.0, 0.016, edge_d + wob)
    strands = 0.5 + 0.5 * st
    cov = smoothstep(0.35, 0.65, dens * 1.25 - 0.45 * (1 - dens) + 0.35 * (strands - 0.5) * (1 - dens))
    rough = 0.55 + 0.1 * st
    return C, H, rough, cov


def bake_part(name, V, N, F, tex_size, region, extra):
    """UV atlas + maps for one garment. Returns dict(vmap, F, UV, T, tex)."""
    vmap, Fs, UV = atlas(V, F)
    Vs, Ns = V[vmap], N[vmap]
    T4 = uvmesh.tangents(Vs, Ns, Fs, UV)
    bk = Bake(Vs, Ns, T4, Fs, UV, tex_size)
    # distance to the fabric's edge: the shells are open, so their boundary loops are the cuts
    e = np.sort(np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1)
    u, c = np.unique(e, axis=0, return_counts=True)
    bmask = np.zeros(len(V), bool); bmask[u[c == 1].ravel()] = True
    ed = np.maximum(-region(bk.P), 0.0)   # region functions are ~metric near the cut
    alpha = None
    if name == "singlet":
        C, H, rough = singlet_maps(bk, ed, extra["zt"])
    elif name == "shorts":
        C, H, rough = shorts_maps(bk, ed, extra["waist_z"], extra["band"])
    else:
        C, H, rough, cov = hair_maps(bk, ed, extra["head"])
        alpha = cov
    ao = bk.interp(extra["ao"][vmap])[:, 0] if extra.get("ao") is not None else np.ones(len(bk.P))
    base = bk.image(linear_to_srgb(np.clip(C, 0, 1)))
    a = bk.image(alpha if alpha is not None else np.ones(len(bk.P)))[..., 0]
    nrm = height_to_normal(bk.image(H)[..., 0], bk.image(bk.mpt)[..., 0])
    orm = np.dstack([bk.image(ao)[..., 0], bk.image(np.clip(rough, 0.2, 0.95))[..., 0], np.zeros((tex_size, tex_size))])
    tex = {"baseColor": png_bytes(np.dstack([base, a])), "normal": png_bytes(pack_normal(nrm)), "orm": png_bytes(orm)}
    return dict(vmap=vmap, F=Fs, UV=UV, T=T4, tex=tex)
