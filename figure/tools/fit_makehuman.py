"""Fit the MakeHuman base mesh (CC0) to the physics skeleton's bind pose.

Each MakeHuman vertex is attached to the bones it is near (MakeHuman joint
positions define the bones). Every bone gets an affine map from its MakeHuman
frame to the physics bind frame: rotation (axis and a secondary direction:
elbow/knee bend direction, thumb, foot), stretch along the bone to the physics
segment length, and a girth factor across it. Vertices take the weighted blend
of their bones' maps. The girth factors are later calibrated so that each
segment's mass (volume x density) equals de Leva's.
"""
import numpy as np
import scipy.sparse as sp
import makehuman as mh

TRUNK = ["pelvis", "abdomen", "thorax", "head"]

def unit(v): return v / np.linalg.norm(v)
def perp(v, a): v = v - a * (v @ a); return unit(v)

def mh_bones(J, Vtop_z):
    """MakeHuman bone frames: name -> (origin, axis, secondary, length)."""
    hips = 0.5 * (J["l-upper-leg"] + J["r-upper-leg"])
    sh = 0.5 * (J["l-shoulder"] + J["r-shoulder"])
    up = np.array([0, 0, 1.0]); fwd = np.array([1.0, 0, 0])
    H = sh[2] - hips[2]
    base = np.array([hips[0], 0, 0])
    z = {"pelvis": hips[2], "abdomen": hips[2] + 0.291 * H, "thorax": hips[2] + 0.719 * H,
         "head": hips[2] + 1.060 * H, "top": Vtop_z}
    B = {}
    order = TRUNK + ["top"]
    for a, b in zip(order[:-1], order[1:]):
        B[a] = (base + up * z[a], up, fwd, z[b] - z[a])
    for s, side in (("l", 1), ("r", -1)):
        S, E, W, T = J[f"{s}-shoulder"], J[f"{s}-elbow"], J[f"{s}-hand"], J[f"{s}-finger-3-4"]
        au, af, ah = unit(E - S), unit(W - E), unit(T - W)
        bend = perp(af, au)                           # elbow bends toward the front
        B[f"upperarm_{s}"] = (S, au, bend, np.linalg.norm(E - S))
        B[f"forearm_{s}"] = (E, af, perp(bend, af), np.linalg.norm(W - E))
        thumb = perp(J[f"{s}-finger-1-3"] - W, ah)
        B[f"hand_{s}"] = (W, ah, thumb, np.linalg.norm(T - W) * 1.08)   # finger-3-4 is the last joint, not the tip
        Hp, K, A, Toe = J[f"{s}-upper-leg"], J[f"{s}-knee"], J[f"{s}-ankle"], J[f"{s}-foot-2"]
        at, ak = unit(K - Hp), unit(A - K)
        reach = (Toe - A) * [1, 1, 0]                 # level along the sole: the physics foot's axis is level, the line ankle -> toe tip slopes
        foot = unit(reach)
        B[f"thigh_{s}"] = (Hp, at, perp(foot, at), np.linalg.norm(K - Hp))
        B[f"shank_{s}"] = (K, ak, perp(foot, ak), np.linalg.norm(A - K))
        B[f"foot_{s}"] = (A, foot, perp(up, foot), np.linalg.norm(reach))
    return B

def phys_bones(segs):
    """Same frames for the physics bind pose."""
    B = {}
    for s in segs:
        n, R, o = s["name"], s["R"], s["o"]
        L = float(np.linalg.norm(s["distal"]))
        side = -1 if n.endswith("_r") else 1
        if n in TRUNK: B[n] = (o, R[:, 2], R[:, 0], L)
        elif n.startswith("foot"): B[n] = (o, R[:, 0], R[:, 2], np.linalg.norm(s["distal"][:1]) + 0.058 * 0)
        elif n.startswith("hand"): B[n] = (o, -R[:, 2], R[:, 1] * side, L)
        else: B[n] = (o, -R[:, 2], R[:, 0], L)
    # the foot "length" is ankle -> toe tip along x
    for s in segs:
        if s["name"].startswith("foot"):
            o, a, sec, _ = B[s["name"]]; B[s["name"]] = (o, a, sec, float(s["distal"][0]))
    return B

def frame(axis, sec):
    a = unit(axis); b = perp(sec, a); return np.c_[a, b, np.cross(a, b)]

# Typical flesh radius round each bone (m): distances are measured to the
# surface of a capsule, so the chest and lats belong to the thorax, not the arm.
RADIUS = {"pelvis": 0.11, "abdomen": 0.10, "thorax": 0.11, "head": 0.075, "upperarm": 0.042, "forearm": 0.035,
          "hand": 0.018, "thigh": 0.075, "shank": 0.045, "foot": 0.03}

def attach(V, faces, Bm, names, parent, sigma=0.015, iters=6):
    """Weights of each vertex on the bones: nearest bone and its neighbours, smoothed on the mesh."""
    D = []
    for n in names:
        o, a, _, L = Bm[n]
        t = np.clip((V - o) @ a, 0, L)
        D.append(np.linalg.norm(V - o - np.outer(t, a), axis=1) - RADIUS[n.split("_")[0]])
    D = np.stack(D, 1)
    own = D.argmin(1)
    nb = {i: {i} for i in range(len(names))}
    for i, n in enumerate(names):
        p = parent[i]
        if p >= 0: nb[i].add(p); nb[p].add(i)
    W = np.zeros_like(D)
    for i in range(len(names)):
        r = own == i; c = sorted(nb[i])
        W[np.ix_(r, c)] = np.exp(-(D[np.ix_(r, c)] - D[r, i][:, None]) / sigma)
    W /= W.sum(1, keepdims=True)
    e = np.vstack([[f[k], f[(k + 1) % len(f)]] for f in faces for k in range(len(f))])
    A = sp.coo_matrix((np.ones(len(e) * 2), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), shape=(len(V), len(V))).tocsr()
    A.data[:] = 1; A = A + sp.identity(len(V), format="csr"); deg = np.asarray(A.sum(1)).ravel()
    for _ in range(iters): W = (A @ W) / deg[:, None]
    return W

# Hand sculpting on the fitted bind-pose mesh: smooth bumps along the surface normal, placed
# relative to the physics joints (bind frame: x forward, y left, z up). Where MakeHuman's
# targets don't reach an elite tumbler's build (QA v4): high trapezius (shorter-looking
# neck), capped deltoids, thicker neck sides. (centre offset, from joint, radius m, height m)
SCULPT = [("head", (-0.025, 0.070, -0.005), 0.050, 0.011),     # trapezius, upper fibres
          ("head", (-0.045, 0.040, -0.040), 0.060, 0.006),     # trapezius, back of the neck base
          ("head", (0.005, 0.042, 0.045), 0.030, 0.004),       # sternocleidomastoid
          ("upperarm", (0.000, 0.030, 0.040), 0.045, 0.004),   # deltoid cap
          ("upperarm", (0.025, 0.040, -0.010), 0.045, 0.005),  # anterior deltoid
          ("upperarm", (-0.025, 0.040, -0.010), 0.045, 0.005)] # posterior deltoid

def sculpt(V, faces, segs):
    import uvmesh
    tris = np.array([t for f in faces for t in ([f[0], f[1], f[2]], [f[0], f[2], f[3]])])
    N = uvmesh.vertex_normals(V, tris)
    names = [s["name"] for s in segs]
    D = np.zeros(len(V))
    for bone, c, r, hgt in SCULPT:
        for sd in ((1, "_l"), (-1, "_r")) if bone != "head" else ((1, ""), (-1, "")):
            s = segs[names.index(bone + (sd[1] if bone != "head" else ""))]
            o = s["o"] if bone == "head" else s["o"]
            p = np.array(o) + np.array([c[0], sd[0] * c[1], c[2]])
            d2 = ((V - p) ** 2).sum(1) / r ** 2
            D += hgt * np.exp(-2.0 * d2)
    return V + N * D[:, None]

# MakeHuman's hands are spread flat (QA v5: "splayed claw-like fingers"). The physics hand is one
# rigid segment, so the bind mesh gets a relaxed hand: fingers closed up and curled ~55 deg.
HAND_RELAX = {"curl_deg": 55.0, "close": 0.45}

def relax_hands(V, W, segs):
    names = [s["name"] for s in segs]
    for sd in "lr":
        i = names.index("hand_" + sd); s = segs[i]
        w = W[:, i]; sel = w > 0.02
        if not sel.any(): continue
        L = (V[sel] - s["o"]) @ s["R"]
        core = W[sel, i] > 0.9
        c = L[core].mean(0); _, _, Vt = np.linalg.svd(L[core] - c, full_matrices=False)
        ax = Vt[0] if (L[core] @ Vt[0]).max() > -(L[core] @ Vt[0]).min() else -Vt[0]
        d = L @ ax; Lh = d[core].max()
        tips = core & (d > 0.8 * Lh)
        pn = Vt[2] if ((L[tips] - c) @ Vt[2]).mean() > 0 else -Vt[2]        # palm side: where the tips curl
        lat = np.cross(pn, ax)
        dk = 0.45 * Lh
        p = (L - c) @ pn; u = (L - c) @ lat
        kn = core & (np.abs(d - dk) < 0.01)
        uc = u[kn].mean() if kn.any() else 0.0
        t = np.clip((d - dk) / (Lh - dk), 0, 1)
        u2 = uc + (u - uc) * (1 - HAND_RELAX["close"] * t)
        kap = np.radians(HAND_RELAX["curl_deg"]) / (Lh - dk)
        r = np.maximum(d - dk, 0); phi = kap * r
        R0 = 1 / kap
        d2 = np.where(d > dk, dk + (R0 - p) * np.sin(phi), d)
        p2 = np.where(d > dk, R0 - (R0 - p) * np.cos(phi), p)
        rest = (L - c) - np.outer((L - c) @ ax, ax) - np.outer(p, pn) - np.outer(u, lat)
        L2 = c + np.outer(d2 - c @ ax, ax) + np.outer(p2, pn) + np.outer(u2, lat) + rest
        new = L2 @ s["R"].T + s["o"]
        ww = np.clip(w[sel], 0, 1)[:, None]
        V[np.nonzero(sel)[0]] = (1 - ww) * V[sel] + ww * new
    return V

def fit(segs, girth, muscle=0.7, weight=0.0, extras=None, uv=False):
    """Returns fitted vertices (physics bind pose), triangle faces, eye centres, and the attach weights.
    uv=True also returns per-triangle-corner UVs (glTF convention, v down) and the used MakeHuman vertex ids."""
    V, faces, J, eyes, VT, ftex = mh.build(muscle, weight, extras, uv=True)
    used = np.array(sorted({i for f in faces for i in f}))
    remap = -np.ones(len(V), int); remap[used] = np.arange(len(used))
    faces = [[remap[i] for i in f] for f in faces]
    V = V[used]
    Bm = mh_bones(J, V[:, 2].max())
    Bp = phys_bones(segs)
    names = [s["name"] for s in segs]
    parent = [s["parent"] for s in segs]
    W = attach(V, faces, Bm, names, parent, sigma=0.006, iters=2)   # sharp: MakeHuman's bent elbows must not be blended away
    out = np.zeros_like(V)
    maps = {}
    for i, n in enumerate(names):
        om, am, sm, Lm = Bm[n]; op, ap, spp, Lp = Bp[n]
        Fm, Fp = frame(am, sm), frame(ap, spp)
        S = np.diag([Lp / Lm, girth[i], girth[i]])
        M = Fp @ S @ Fm.T
        maps[n] = (M, om, op)
        out += W[:, i:i + 1] * ((V - om) @ M.T + op)
    out = sculpt(out, faces, segs)
    out = relax_hands(out, W, segs)
    tris = np.array([t for f in faces for t in ([f[0], f[1], f[2]], [f[0], f[2], f[3]])])
    ttex = np.array([t for f in ftex for t in ([f[0], f[1], f[2]], [f[0], f[2], f[3]])])
    FUV = VT[ttex] * np.array([1, -1]) + np.array([0, 1])
    eye_c = {}
    for s in "lr":
        c = eyes[s].mean(0); r = 0.5 * (eyes[s].max(0) - eyes[s].min(0)).mean()
        M, om, op = maps["head"]
        eye_c[s] = (M @ (c - om) + op, r * np.cbrt(abs(np.linalg.det(M))))
    if uv:
        return out, tris, eye_c, W, FUV, used
    return out, tris, eye_c, W
