"""Build the skinned gymnast mesh (glTF .glb) whose skeleton is the physics body.

usage: python3 make_figure.py skeleton.json out.glb [--anim name=anim.json ...] [--report report.json] [--voxel 0.004]

skeleton.json and anim.json come from build/export_rig. The mesh is an
implicit surface (smooth union of swept ellipses, tools/shape.py), polygonised
with marching cubes, smoothed and decimated, then skinned to the 16 bones.
Each segment's girths are scaled so volume x tissue density = de Leva mass.
"""
import argparse, json, struct, sys, os
import numpy as np
from scipy import ndimage
from skimage.measure import marching_cubes
import trimesh, fast_simplification

sys.path.insert(0, os.path.dirname(__file__))
from shape import SHAPE, SEG_SHAPE, SYMMETRIC, DENSITY, BLEND, EYES, KIT, SKIN as SKIN_SRGB
from scipy.spatial import cKDTree

# ---------------------------------------------------------------- skeleton
def load_skeleton(path):
    d = json.load(open(path))
    segs = d["segments"]
    for s in segs:
        s["R"] = np.array(s["R"]).reshape(3, 3)
        s["o"] = np.array(s["origin"])
        for k in ("jointPos", "distal", "com", "inertia"):
            s[k] = np.array(s[k])
    return d, segs

# ---------------------------------------------------------------- implicit surface
def prims_for(seg, scale):
    """Primitives of one segment in its LOCAL frame, girths scaled."""
    shape, side = SEG_SHAPE[seg["name"]]
    out = []
    for p in SHAPE[shape]:
        opts = p[-1] if isinstance(p[-1], dict) else {}
        if opts: p = p[:-1]
        k = opts.get("k", 0.012); cut = opts.get("cut", False)
        off_mid = abs(p[1][1]) > 1e-9 or (p[0] == "tube" and abs(p[2][1]) > 1e-9)
        variants = [1, -1] if (shape in SYMMETRIC and off_mid) else [side]
        for sg in variants:
            m = np.array([1, sg, 1.0])
            if p[0] == "ell":
                out.append(("ell", np.array(p[1]) * m, np.array(p[2]) * scale, k, cut))
            else:
                _, a, b, ref, prof, cap = p
                prof = [(t, r1 * scale, r2 * scale) for t, r1, r2 in prof]
                out.append(("tube", np.array(a) * m, np.array(b) * m, np.array(ref, float), prof, cap, k, cut))
    return out

def prim_sdf(p, P):
    """Approximate signed distance (exact zero set) of one primitive; P: (N,3) local points."""
    if p[0] == "ell":
        c, r = p[1], p[2]
        k = np.sqrt((((P - c) / r) ** 2).sum(1))
        return (k - 1) * r.min()
    _, a, b, ref, prof, cap = p[:6]
    w = b - a; L = np.linalg.norm(w); w = w / L
    e1 = ref - w * (ref @ w); e1 /= np.linalg.norm(e1); e2 = np.cross(w, e1)
    q = P - a
    t = np.clip(q @ w / L, 0, 1)
    ts = np.array([x[0] for x in prof])
    r1 = np.interp(t, ts, [x[1] for x in prof]); r2 = np.interp(t, ts, [x[2] for x in prof])
    q = q - np.outer(t * L, w)
    u, v, s = q @ e1, q @ e2, q @ w
    rc = cap * 0.5 * (r1 + r2)
    k = np.sqrt((u / r1) ** 2 + (v / r2) ** 2 + (s / rc) ** 2)
    return (k - 1) * np.minimum(r1, r2)

def smin(a, b, k):
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.minimum(a, b) - h * h * k * 0.25

def seg_field(seg, scale, Pw):
    """Field of one segment at world (bind-pose) points."""
    Pl = (Pw - seg["o"]) @ seg["R"]          # world -> local
    f = None
    prims = prims_for(seg, scale)
    for p in [q for q in prims if not q[-1]]:        # unions first
        d = prim_sdf(p, Pl)
        f = d if f is None else smin(f, d, p[-2])
    for p in [q for q in prims if q[-1]]:            # then carving (eye sockets, spine groove, ...)
        f = -smin(-f, prim_sdf(p, Pl), p[-2])
    return f

def seg_bbox(seg, scale, margin=0.03):
    pts = []
    for p in prims_for(seg, scale):
        if p[0] == "ell":
            c, r = p[1], p[2]
            pts += [c - r.max(), c + r.max()]
        else:
            rmax = max(max(x[1], x[2]) for x in p[4]) * max(1, p[5])
            for e in (p[1], p[2]):
                pts += [e - rmax, e + rmax]
    pts = np.array(pts)
    corners = np.array([[x, y, z] for x in pts[:, 0] for y in pts[:, 1] for z in pts[:, 2]])
    W = corners @ seg["R"].T + seg["o"]
    return W.min(0) - margin, W.max(0) + margin

class Grid:
    """Body field on a regular grid; each segment's own field is kept only inside its box."""
    def __init__(self, segs, scales, h):
        self.h = h
        boxes = [seg_bbox(s, scales[i]) for i, s in enumerate(segs)]
        lo = np.min([b[0] for b in boxes], 0); hi = np.max([b[1] for b in boxes], 0)
        lo[2] = -2.37 * h   # keep grid nodes off the sole plane z = 0 (avoids degenerate MC faces)
        self.lo = lo
        n = np.ceil((hi - lo) / h).astype(int) + 1
        self.n = n
        self.axes = [lo[d] + h * np.arange(n[d]) for d in range(3)]
        self.sl, self.F = [], []
        for i, s in enumerate(segs):
            bl, bh = boxes[i]
            sl = tuple(slice(max(0, int((bl[d] - lo[d]) / h)), min(n[d], int((bh[d] - lo[d]) / h) + 2)) for d in range(3))
            self.sl.append(sl)
            self.F.append(self.eval_box(sl, lambda P: seg_field(s, scales[i], P)))
        self.tot = np.full(n, 1.0, np.float32)
        for i, s in enumerate(segs):   # smooth union along parent-child joints only (hands never fuse to thighs)
            if s["parent"] < 0: continue
            k = BLEND[SEG_SHAPE[s["name"]][0]]
            U = tuple(slice(min(a.start, b.start), max(a.stop, b.stop)) for a, b in zip(self.sl[s["parent"]], self.sl[i]))
            e = smin(self.local(s["parent"], U), self.local(i, U), k)
            np.minimum(self.tot[U], e, out=self.tot[U])
        zz = self.axes[2][None, None, :]
        np.maximum(self.tot, -zz, out=self.tot)    # flat soles: nothing below the floor in the bind pose
        best = np.full(n, 1e3, np.float32); self.owner = np.full(n, -1, np.int8)
        for i in range(len(segs)):
            b, o = best[self.sl[i]], self.owner[self.sl[i]]
            upd = self.F[i] < b; b[upd] = self.F[i][upd]; o[upd] = i

    def points(self, sl):
        return np.stack(np.meshgrid(*(self.axes[d][sl[d]] for d in range(3)), indexing="ij"), -1).reshape(-1, 3)

    def eval_box(self, sl, fn, chunk=2_000_000):
        P = self.points(sl); out = np.empty(len(P), np.float32)
        for c in range(0, len(P), chunk): out[c:c + chunk] = fn(P[c:c + chunk])
        return out.reshape(tuple(x.stop - x.start for x in sl))

    def local(self, i, U):
        out = np.full(tuple(x.stop - x.start for x in U), 1.0, np.float32)
        sl = self.sl[i]
        out[tuple(slice(a.start - u.start, a.stop - u.start) for a, u in zip(sl, U))] = self.F[i]
        return out

def segment_mass_props(G, segs):
    """Volume, mass, COM and inertia of the voxelised body, each voxel to its nearest segment."""
    h = G.h; res = []
    for i, s in enumerate(segs):
        sl = G.sl[i]
        m = (G.tot[sl] < 0) & (G.owner[sl] == i)
        idx = np.nonzero(m)
        P = np.stack([G.axes[d][sl[d]][idx[d]] for d in range(3)], 1)
        rho = DENSITY[SEG_SHAPE[s["name"]][0]] * 1000
        com = P.mean(0) if len(P) else np.zeros(3)
        Pl = (P - com) @ s["R"]
        Iloc = rho * h ** 3 * np.array([(Pl[:, 1] ** 2 + Pl[:, 2] ** 2).sum(), (Pl[:, 0] ** 2 + Pl[:, 2] ** 2).sum(), (Pl[:, 0] ** 2 + Pl[:, 1] ** 2).sum()])
        res.append(dict(V=len(P) * h ** 3, mass=len(P) * h ** 3 * rho, com_world=com, com_local=(com - s["o"]) @ s["R"], I=Iloc, P=P, rho=rho))
    return res

def tidy_edges(m, iters=3, smooth=12):
    """Open garment shell: trim teeth (faces with two free edges) and smooth the free edge along
    itself, so the cut (armholes, neck, hems) is a clean line rather than voxel-ragged."""
    for _ in range(iters):
        F = m.faces
        e = np.sort(np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1)
        u, inv, c = np.unique(e, axis=0, return_inverse=True, return_counts=True)
        free = (c[inv.ravel()] == 1).reshape(3, -1).sum(0)
        if not (free >= 2).any(): break
        m = trimesh.Trimesh(m.vertices, F[free < 2], process=False); m.remove_unreferenced_vertices()
    F = m.faces
    e = np.sort(np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1)
    u, c = np.unique(e, axis=0, return_counts=True); b = u[c == 1]
    if len(b) == 0: return m
    nb = {}
    for a_, b_ in b.tolist():
        nb.setdefault(a_, []).append(b_); nb.setdefault(b_, []).append(a_)
    ids = np.array([k for k, v in nb.items() if len(v) == 2]); nbr = np.array([nb[k] for k in ids])
    V = m.vertices.copy()
    for _ in range(smooth):   # 1D Laplacian along each edge loop
        V[ids] = 0.5 * V[ids] + 0.25 * (V[nbr[:, 0]] + V[nbr[:, 1]])
    return trimesh.Trimesh(V, F, process=False)

def fan_fill(m, max_loop=40):
    """Close small boundary loops (holes the simplifier tears) with a fan round their centroid."""
    F = m.faces
    de = np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]])
    key = set(map(tuple, de.tolist()))
    nxt = {}
    for a_, b_ in de.tolist():
        if (b_, a_) not in key: nxt[a_] = b_
    V = list(m.vertices); newF = []; seen = set()
    for st in list(nxt):
        if st in seen: continue
        loop = [st]; seen.add(st); c = nxt.get(st)
        while c is not None and c != st and c not in seen and len(loop) <= max_loop:
            loop.append(c); seen.add(c); c = nxt.get(c)
        if c != st or len(loop) > max_loop or len(loop) < 3: continue
        ci = len(V); V.append(np.mean([m.vertices[i] for i in loop], 0))
        newF += [[loop[(k + 1) % len(loop)], loop[k], ci] for k in range(len(loop))]
    if not newF: return m
    return trimesh.Trimesh(np.array(V), np.vstack([F, newF]), process=False)

def polygonise(field, lo, h, tris, smooth=10, keep_largest=True):
    verts, faces, _, _ = marching_cubes(field, 0.0, spacing=(h, h, h))
    m = trimesh.Trimesh(verts + lo, faces, process=True)
    # drop tiny islands BEFORE smoothing: Taubin smoothing blows up a few-vertex island into long spikes
    comps = m.split(only_watertight=False)
    if keep_largest: m = max(comps, key=lambda c: len(c.faces))
    else: m = trimesh.util.concatenate([c for c in comps if len(c.faces) > 200])
    trimesh.smoothing.filter_taubin(m, lamb=0.5, nu=-0.53, iterations=smooth)
    vs, fs = fast_simplification.simplify(m.vertices, m.faces, target_count=tris)
    m = trimesh.Trimesh(vs, fs, process=True)
    if keep_largest:
        parts = m.split(only_watertight=False)
        if len(parts) > 1:   # decimation can leave a stray sliver
            m = max(parts, key=lambda c: len(c.faces)); trimesh.repair.fill_holes(m)
    else:
        m = fan_fill(m)   # decimation can open small holes (a dark pit in the shorts)
    e = m.edges_unique; L = np.linalg.norm(m.vertices[e[:, 0]] - m.vertices[e[:, 1]], axis=1)
    if L.max() > 0.10: print(f"warning: polygonised mesh has a {L.max():.3f} m edge", file=sys.stderr)
    return m, len(comps)

# ---------------------------------------------------------------- MakeHuman body
def capped(mesh):
    """The mesh with every open edge joined to the middle of its loop, for filling only. The avatar has a triangle missing
    under each arm and open eye sockets: with bad luck in the grid the fill runs out there and the body counts as hollow,
    which makes thick skin glow like an ear."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    m = trimesh.Trimesh(mesh.vertices, mesh.faces, process=True)
    e, count = np.unique(np.sort(m.edges, axis=1), axis=0, return_counts=True)
    e = e[count == 1]; n = len(m.vertices)
    if not len(e): return m
    loop = connected_components(coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), shape=(n, n)), directed=False)[1][e[:, 0]]
    ids, loop = np.unique(loop, return_inverse=True)
    mid = np.array([m.vertices[np.unique(e[loop == i])].mean(0) for i in range(len(ids))])
    return trimesh.Trimesh(np.vstack([m.vertices, mid]), np.vstack([m.faces, np.c_[e, n + loop]]), process=False)

class VoxGrid:
    """Signed distance (m, negative inside) of a closed mesh on a regular grid, plus per-voxel owner bone."""
    def __init__(self, mesh, W, h, pad=0.04):
        from scipy.ndimage import distance_transform_edt
        lo = mesh.bounds[0] - pad; hi = mesh.bounds[1] + pad
        lo[2] = -2.37 * h if mesh.bounds[0][2] > -0.02 else lo[2]
        self.h, self.lo = h, lo
        self.n = np.ceil((hi - lo) / h).astype(int) + 1
        self.axes = [lo[d] + h * np.arange(self.n[d]) for d in range(3)]
        vg = capped(mesh).voxelized(pitch=h).fill()
        occ = np.zeros(self.n, bool)
        idx = np.round((vg.points - lo) / h).astype(int)
        ok = np.all((idx >= 0) & (idx < self.n), 1)
        occ[tuple(idx[ok].T)] = True
        # trimesh marks every voxel the body touches; boundary voxels are about half inside
        from scipy.ndimage import binary_erosion
        inner = binary_erosion(occ)
        self.tot = (distance_transform_edt(~occ) * h - distance_transform_edt(inner) * h).astype(np.float32)
        ins = np.nonzero(occ)
        P = np.stack([self.axes[d][ins[d]] for d in range(3)], 1)
        _, nn = cKDTree(mesh.vertices).query(P)
        self.inside_pts, self.inside_owner = P, W[nn].argmax(1)
        self.inside_w = np.where(inner[ins], 1.0, 0.5)

    def points(self, sl):
        return np.stack(np.meshgrid(*(self.axes[d][sl[d]] for d in range(3)), indexing="ij"), -1).reshape(-1, 3)

def sdf_at(G, P):
    """Trilinear sample of the VoxGrid signed distance (m) at points P; outside the grid = +big."""
    from scipy.ndimage import map_coordinates
    return map_coordinates(G.tot, ((P - G.lo) / G.h).T, order=1, mode="constant", cval=0.1)

def vertex_ao_thickness(G, V, N):
    """Ambient occlusion [0..1] (SDF cone samples) and wall thickness (m, along -N) per vertex."""
    up = np.where(np.abs(N[:, 2:3]) < 0.9, [[0, 0, 1.0]], [[1.0, 0, 0]])
    N = np.nan_to_num(N); t1 = np.cross(N, up); t1 /= np.maximum(np.linalg.norm(t1, axis=1, keepdims=True), 1e-9); t2 = np.cross(N, t1)
    occ = np.zeros(len(V)); nw = 0
    for k in range(9):
        if k == 0: d = N
        else:
            a = 2 * np.pi * k / 8; c, s_ = np.cos(np.radians(50)), np.sin(np.radians(50))
            d = c * N + s_ * (np.cos(a) * t1 + np.sin(a) * t2)
        for dl, wt in ((0.01, 1.0), (0.025, 0.7), (0.05, 0.5), (0.09, 0.3)):
            occ += wt * np.clip((dl - sdf_at(G, V + d * dl)) / dl, 0, 1); nw += wt
    ao = np.clip(1 - 1.6 * occ / nw, 0.15, 1)
    thick = np.full(len(V), 0.1); done = np.zeros(len(V), bool); was_in = np.zeros(len(V), bool)
    for t in np.arange(0.002, 0.1, 0.002):
        sd = sdf_at(G, V - N * t)
        was_in |= sd < 0
        ex = was_in & (sd > 0) & ~done
        thick[ex] = t; done |= ex
    return ao, thick

def mesh_mass_props(G, segs):
    h = G.h; res = []
    for i, s in enumerate(segs):
        sel = G.inside_owner == i
        P, w = G.inside_pts[sel], G.inside_w[sel]
        rho = DENSITY[SEG_SHAPE[s["name"]][0]] * 1000
        com = (P * w[:, None]).sum(0) / w.sum() if len(P) else np.zeros(3)
        Pl = (P - com) @ s["R"]
        Iloc = rho * h ** 3 * np.array([(w * (Pl[:, 1] ** 2 + Pl[:, 2] ** 2)).sum(), (w * (Pl[:, 0] ** 2 + Pl[:, 2] ** 2)).sum(), (w * (Pl[:, 0] ** 2 + Pl[:, 1] ** 2)).sum()])
        res.append(dict(V=w.sum() * h ** 3, mass=w.sum() * h ** 3 * rho, com_world=com, com_local=(com - s["o"]) @ s["R"], I=Iloc, P=P, w=w, rho=rho))
    return res

# Rocketbox avatar (assets/rocketbox, MIT): which model, extra girth per segment, Loop steps
RB = {"model": os.environ.get("FIG_RB_MODEL", "sports_male_01"), "subdiv": 2, "normal_flip_g": False,
      # our singlet + shorts over the body; off for avatars that come dressed (sports_male_04)
      "kit": os.environ.get("FIG_RB_KIT", "1") == "1",
      # a little more muscle on a fit but slim source man (QA: world-class tumbler, not a bodybuilder)
      "girth": {"upperarm": 1.07, "forearm": 1.06, "thorax": 1.04, "thigh": 1.06, "shank": 1.08}}
FEMALE = "_female_" in RB["model"]
if FEMALE:   # a gymnast's shoulders and legs on a slim source woman
    RB["girth"] = {"upperarm": 1.01, "forearm": 1.02, "hand": 0.95, "thorax": 1.03, "thigh": 1.05, "shank": 1.07}
# toe joints and collarbones of the drawn bones: bone_pose.hpp has one table (kToes, kClavs), measured on
# Sports_Male_01; any other body takes them from there instead of from its own mesh
OWN_TABLES = RB["model"].startswith("sports_male_01")
def header_table(kind):
    """{side: rows of vectors} of kToes / kClavs in bone_pose.hpp (segment frame)."""
    import re
    hp = open(os.path.join(os.path.dirname(__file__), "..", "include", "tumble_figure", "bone_pose.hpp")).read()
    pat = {"toes": r"\{tumble::Foot([LR]), \{([^}]*)\}, \{([^}]*)\}\}", "clavs": r"\{tumble::UpperArm([LR]), [+-]1, \{([^}]*)\}\}"}[kind]
    return {m[0].lower(): [np.array([float(x) for x in v.split(",")]) for v in m[1:]] for m in re.findall(pat, hp)}

# QA v7: with the arms overhead the top of the shoulder rose into a lump beside the head:
# the avatar's skin between the neck and the shoulder joint follows the upper arm. Real
# shoulders shrug the clavicle instead (no such bone in the physics), so that skin is
# handed to the thorax, fading in from SETTLE["width"] inside the shoulder joint.
SETTLE = {"inset": 0.035, "width": 0.045}

# Her own sports top is part of the avatar's skin: its open edges stand a few millimetres proud, a line across
# the chest and the back of every leotard. Between these heights (m, always under cloth) the skin is levelled
# to the mean surface of its neighbourhood: a plane fit, so gaps stay closed and the chest does not shrink.
OWN_TOP = {"z": (1.09, 1.13, 1.33, 1.38), "reach": 0.012}

def patch_holes(V, F, FUV, part):
    """The source woman has one triangle missing under each arm: a dark hole in the leotard with the arm up. Put it in."""
    _, weld = np.unique(np.round(V * 1e6).astype(np.int64), axis=0, return_inverse=True); weld = weld.ravel()
    corner = {}                                  # welded directed edge -> its face and first corner
    for f, t in enumerate(weld[F]):
        for k in range(3): corner[t[k], t[(k + 1) % 3]] = (f, k)
    follow = {b: (a, *corner[a, b]) for a, b in corner if (b, a) not in corner}     # open edges, turned round
    for a in list(follow):
        if a not in follow: continue
        b, f, k = follow[a]; c = follow.get(b, (None,))[0]
        if c is None or follow.get(c, (None,))[0] != a: continue                    # only loops of three
        # the edge a - b keeps the map of the face beside it; the third corner goes a little way off that face, as the
        # corner's own place may lie on another piece of the map
        ia, ib = (k + 1) % 3, k; third = 3 - ia - ib
        mid = (FUV[f, ia] + FUV[f, ib]) / 2
        ids = [F[f, ia], F[f, ib], int(np.nonzero(weld == c)[0][0])]
        uv = [FUV[f, ia], FUV[f, ib], mid + 0.3 * (mid - FUV[f, third])]
        F, FUV, part = np.vstack([F, [ids]]), np.concatenate([FUV, [uv]]), np.append(part, part[f])
        for w in (a, b, c): del follow[w]
    return F, FUV, part

def level_own_top(V, F, W, segs):
    """(positions, normals) without the relief of the avatar's own top."""
    import uvmesh
    from scipy.spatial import cKDTree
    names = [s_["name"] for s_ in segs]
    z0, z1, z2, z3 = OWN_TOP["z"]; r = OWN_TOP["reach"]
    arm = W[:, [i for i, n_ in enumerate(names) if n_.startswith(("upperarm", "forearm", "hand"))]].sum(1)
    k = np.clip((V[:, 2] - z0) / (z1 - z0), 0, 1) * np.clip((z3 - V[:, 2]) / (z3 - z2), 0, 1) * np.clip(1 - 3 * arm, 0, 1)
    N = uvmesh.vertex_normals(V, F); on = np.where(k > 0)[0]
    pool = np.where((V[:, 2] > z0 - 3 * r) & (V[:, 2] < z3 + 3 * r) & (arm < .6))[0]
    P, Q = V.copy(), N.copy()
    for _ in range(2):
        tree = cKDTree(P[pool]); near = tree.query_ball_point(P[on], 2.5 * r)
        Pn, Qn = P.copy(), Q.copy()
        for i, nb in zip(on, near):
            j = pool[nb]; d = P[j] - P[i]; c = Q[j] @ Q[i]
            w = np.exp(-0.5 * (d ** 2).sum(1) / r ** 2) * np.clip(c, 0, 1)
            q = w @ Q[j]; q /= np.linalg.norm(q)
            Pn[i] = P[i] + q * (w @ (d @ q)) / w.sum(); Qn[i] = q
        P, Q = Pn, Qn
    # where the edge was undercut the levelled skin lies in a fold, a dark line across the back: slide it flat
    from scipy import sparse
    e = np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]); n = len(V)
    A = sparse.coo_matrix((np.ones(2 * len(e)), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), shape=(n, n)).tocsr(); A.data[:] = 1
    A = sparse.diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A
    def folded(X):
        f = np.cross(X[F[:, 1]] - X[F[:, 0]], X[F[:, 2]] - X[F[:, 0]])
        return ((f / np.maximum(np.linalg.norm(f, axis=1, keepdims=True), 1e-12)) * Q[F].mean(1)).sum(1) < 0.8
    w = np.zeros(n); first = folded(P) & (k[F].min(1) > 0); w[np.unique(F[first])] = 1
    for _ in range(10): w = np.maximum(w, 0.88 * (A @ w))
    w = np.minimum(1, 2 * w) * k
    for _ in range(400):
        d = A @ P - P; P = P + 0.5 * w[:, None] * (d - (d * Q).sum(1, keepdims=True) * Q)
    print(f"own top: {int(first.sum())} folded triangles, {int((folded(P) & (k[F].min(1) > 0)).sum())} left", flush=True)
    out = V + k[:, None] * (P - V)
    mix = k[:, None] * Q + (1 - k[:, None]) * uvmesh.vertex_normals(out, F)
    return out, mix / np.maximum(np.linalg.norm(mix, axis=1, keepdims=True), 1e-9)

def settle_shoulders(V, W, segs):
    names = [s_["name"] for s_ in segs]; th = names.index("thorax")
    W = W.copy(); settled = np.zeros((len(W), 2))
    for sd in "lr":
        ua = names.index("upperarm_" + sd); sh = segs[ua]["o"]
        lat = np.abs(V[:, 1]) ; ys = abs(sh[1])
        f = np.clip((lat - (ys - SETTLE["inset"] - SETTLE["width"])) / SETTLE["width"], 0, 1)   # 0 medial .. 1 at joint
        top = np.clip((V[:, 2] - (sh[2] - 0.06)) / 0.04, 0, 1)                                    # only above the armpit
        side = (V[:, 1] * sh[1]) > 0
        k = (1 - f) * top * side
        mv = W[:, ua] * k
        W[:, ua] -= mv; W[:, th] += mv
        settled[:, "lr".index(sd)] = mv
    return W, settled

# Body look (2026-12-22, Mads: "improve how good he looks", skin and muscle definition). Picked on
# in-game close-ups: grooves between muscles darkened from the mesh's own curvature, wide unsharp mask on
# the skin photo, full-strength body normal map, a slightly sheenier and more tanned skin.
LOOK = {"cavity": float(os.environ.get("FIG_CAVITY", 0.5)), "bulge": float(os.environ.get("FIG_BULGE", 0.0)),
        "detail": float(os.environ.get("FIG_DETAIL", 0.5)), "nrm": float(os.environ.get("FIG_BODY_NRM", 1.0)),
        "rough": float(os.environ.get("FIG_ROUGH", 0.8)), "tan": float(os.environ.get("FIG_TAN", 0.7)),
        "head_ao": float(os.environ.get("FIG_HEAD_AO", 0.3)),
        # the body's SDF AO bake is dark everywhere (median 0.33: the coarse grid reads the skin itself as
        # an occluder), and the game multiplies the hall's ambient light by it, so the body went dim next
        # to the face, most of all on raised arms lit only at a grazing angle. Rescale it so open skin is 1
        # (p95 -> 1) and keep body_ao of the remaining darkening
        "body_ao": float(os.environ.get("FIG_BODY_AO", 0.6)),
        "seam_level": os.environ.get("FIG_SEAM_LEVEL", "1") == "1",
        # the arm skin photo is darker and redder than the face and chest (in game the arms read ~25% darker
        # than the cheeks under the 2026-12-23 lighting): lift and desaturate it a little
        "arm_lift": float(os.environ.get("FIG_ARM_LIFT", 1.3)), "arm_sat": float(os.environ.get("FIG_ARM_SAT", 0.88)),
        # the woman's legs are a darker, more orange photo than her arms: share of the difference taken out
        "leg_match": float(os.environ.get("FIG_LEG_MATCH", 0.8 if FEMALE else 0.0)),
        # the man's shins, forearms and shoulders are photos of clearly different tone (brown legs under pale
        # shoulders): share of the slow colour differences over the body that is taken out
        "even": float(os.environ.get("FIG_EVEN", 0.0 if FEMALE else 0.8))}

CURV_REF = float(os.environ.get("FIG_CURV_REF", 40.0))   # 1/m: curvature counted as a full groove/belly

def mean_curvature(V, F, smooth=3):
    """Signed mean curvature per vertex (1/m, + convex), from the uniform Laplacian along the normal,
    lightly smoothed: muscle bellies come out positive, the grooves between them negative."""
    from scipy import sparse
    E = np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]); E = np.vstack([E, E[:, ::-1]])
    A = sparse.coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), shape=(len(V), len(V))).tocsr(); A.data[:] = 1
    deg = np.maximum(np.asarray(A.sum(1)).ravel(), 1)
    import uvmesh
    N = uvmesh.vertex_normals(V, F)
    L = (A @ V) / deg[:, None] - V
    h2 = np.bincount(E[:, 0], np.linalg.norm(V[E[:, 0]] - V[E[:, 1]], axis=1) ** 2, len(V)) / deg
    k = -(L * N).sum(1) * 4 / np.maximum(h2, 1e-10)
    for _ in range(smooth):
        k = 0.5 * k + 0.5 * (A @ k) / deg
    return k

def rocketbox_maps(bk, ao, thick, size, curv=None, arm=None, z=None, seams=None, leg=None, hand=None):
    """Body+head atlas (4096 x 2048, body left, head right) from the avatar's own photo
    textures; AO and the subsurface/thinness mask are baked here (square bake, resized)."""
    from PIL import Image
    d = os.path.join(os.path.dirname(__file__), "..", "assets", "rocketbox", RB["model"])
    import fit_rocketbox
    tag = fit_rocketbox.TAGS[RB["model"]]
    def pair(kind):
        L = np.asarray(Image.open(os.path.join(d, f"{tag}_body_{kind}.png")).convert("RGB").resize((2048, 2048)))
        R = np.asarray(Image.open(os.path.join(d, f"{tag}_head_{kind}.png")).convert("RGB").resize((2048, 2048)))
        return np.concatenate([L, R], 1)
    col, nrm, spec = pair("color"), pair("normal"), pair("specular")
    if seams is not None and LOOK["seam_level"]:
        import seam_level
        col, _ = seam_level.level(col, *seams, bk)
    if RB["normal_flip_g"]:
        nrm = nrm.copy(); nrm[..., 1] = 255 - nrm[..., 1]
    from bake import smoothstep
    sss = smoothstep(0.07, 0.012, bk.interp(thick)[:, 0])
    a_img = np.asarray(Image.fromarray((bk.image(sss)[..., 0] * 255).astype(np.uint8)).resize((4096, 2048), Image.BILINEAR))
    ao_img = np.asarray(Image.fromarray((np.clip(bk.image(bk.interp(ao)[:, 0])[..., 0], 0, 1) * 255).astype(np.uint8)).resize((4096, 2048), Image.BILINEAR))
    # the face photo already has its shading, and the coarse SDF bake put near-black AO in the eye
    # sockets (black slabs over the eyes, dull eyeballs in close-ups): keep only part of it on the head
    # face mask from the vertices' bind height (chin and up), so the face/body treatments blend across
    # the head-texture/body-texture seam on the neck instead of switching at the atlas halves (hard
    # edged tone steps on the neck and beside the straps in close-ups)
    if z is not None:
        from bake import smoothstep as _ss
        _m = lambda lo, hi: np.asarray(Image.fromarray((np.clip(bk.image(_ss(lo, hi, bk.interp(z)[:, 0]))[..., 0], 0, 1) * 255).astype(np.uint8)).resize((4096, 2048), Image.BILINEAR)).astype(float) / 255
        fw = _m(1.42, 1.49)
        nw = _m(1.30, 1.40)     # the neck and up keep the photo's own relief (cavity on the throat read as dirt)
    else:
        fw = np.zeros((2048, 4096)); fw[:, 2048:] = 1; nw = fw
    b_ = ao_img.astype(float)
    p95 = np.percentile(b_[(b_ > 8) & (fw < .5)], 95)
    ao_b = 255 - (255 - np.clip(b_ / p95 * 255, 0, 255)) * LOOK["body_ao"]
    ao_h = 255 - (255 - b_) * LOOK["head_ao"]
    ao_img = np.clip(ao_b + (ao_h - ao_b) * fw, 0, 255).astype(np.uint8)
    sl = spec.astype(float).mean(2) / 255
    rough = np.clip(0.80 - 0.9 * sl, 0.48, 0.85)   # QA v7: shiny under the arena lights
    # QA v7: slightly orange and veiny: a touch less saturation and warmth, and a softer body
    # normal map (the veins are in it); the face keeps its detail
    c = col.astype(float)
    g = c.mean(2, keepdims=True)
    c = g + (c - g) * 0.86
    c[..., 0] *= 0.97; c[..., 2] *= 1.03
    col = np.clip(c, 0, 255).astype(np.uint8)
    if curv is not None and (LOOK["cavity"] or LOOK["bulge"]):
        # muscle definition: darken the grooves between muscles, lift the bellies a touch (body only)
        k = bk.interp(curv)[:, 0]
        if hand is not None: k = k * (1 - 0.8 * np.clip(bk.interp(hand)[:, 0], 0, 1))   # the folds between the fingers read as dirt
        m = 1 - LOOK["cavity"] * np.clip(-k / CURV_REF, 0, 1) + LOOK["bulge"] * np.clip(k / CURV_REF, 0, 1)
        mi = np.asarray(Image.fromarray((np.clip(bk.image(m)[..., 0], 0, 2) * 127.5).astype(np.uint8)).resize((4096, 2048), Image.BILINEAR)).astype(float) / 127.5
        mi = mi + (1 - mi) * nw
        col = np.clip(col.astype(float) * mi[..., None], 0, 255).astype(np.uint8)
    if LOOK["detail"]:
        # local contrast of the skin photo: unsharp mask with a wide radius on the body half
        from scipy import ndimage as ndi
        c = col.astype(float); bl = ndi.gaussian_filter(c, (12, 12, 0))
        c += LOOK["detail"] * (1 - nw[..., None]) * (c - bl)
        col = np.clip(c, 0, 255).astype(np.uint8)
    if arm is not None and (LOOK["arm_lift"] != 1 or LOOK["arm_sat"] != 1):
        # tone match: where the arm skin is darker than the torso skin (median), lift it towards it, by
        # at most arm_lift; pale skin (the armpit) is left alone
        from scipy import ndimage as ndi
        ai = np.asarray(Image.fromarray((np.clip(bk.image(np.clip(bk.interp(arm)[:, 0], 0, 1))[..., 0], 0, 1) * 255).astype(np.uint8)).resize((4096, 2048), Image.BILINEAR)).astype(float)[..., None] / 255
        c = col.astype(float); L = c.mean(2)
        torso = (ai[..., 0] < 0.05) & (L > 60) & (fw < .5)
        Lt = np.median(L[torso])
        Lb = np.maximum(ndi.gaussian_filter(L, 24), 1)
        gain = 1 + ai[..., 0] * (np.clip(Lt / Lb, 1, LOOK["arm_lift"]) - 1)
        g = c.mean(2, keepdims=True)
        c = g + (c - g) * (1 + (LOOK["arm_sat"] - 1) * ai)
        c *= gain[..., None]
        col = np.clip(c, 0, 255).astype(np.uint8)
        print(f"arm tone: torso median {Lt:.0f}, arm gain p50 {np.median(gain[ai[..., 0] > .5]):.2f}", file=sys.stderr)
    if arm is not None and leg is not None and LOOK["leg_match"]:
        weight = lambda a: np.asarray(Image.fromarray((np.clip(bk.image(np.clip(bk.interp(a)[:, 0], 0, 1))[..., 0], 0, 1) * 255).astype(np.uint8)).resize((4096, 2048), Image.BILINEAR)).astype(float) / 255
        aw, lw = weight(arm), weight(leg)
        c = col.astype(float); lit = c.mean(2) > 60
        gain = np.median(c[(aw > .9) & lit], 0) / np.median(c[(lw > .9) & lit], 0)
        c *= 1 + (LOOK["leg_match"] * (gain - 1)) * lw[..., None]
        col = np.clip(c, 0, 255).astype(np.uint8)
        print(f"leg tone: full match would be x{np.round(gain, 2)}", file=sys.stderr)
    if LOOK["even"]:
        # only the slow part (about 6 cm and wider): muscles, veins and knees keep their own light and dark
        from scipy import ndimage as ndi
        c = col[:, :2048].astype(float); on = ((c.mean(2) > 60) & (fw[:, :2048] < .5)).astype(float)
        w = np.maximum(ndi.gaussian_filter(on, 90), 1e-3)[..., None]
        slow = ndi.gaussian_filter(c * on[..., None], (90, 90, 0)) / w
        aim = np.median(col.astype(float)[(fw > .15) & (fw < .7) & (col.mean(2) > 60)], 0)      # the neck: the body goes with the face
        gain = np.clip(aim / np.maximum(slow, 1), 0.75, 1.6) ** LOOK["even"]
        c *= 1 + (gain - 1) * (1 - fw[:, :2048, None])
        col = col.copy(); col[:, :2048] = np.clip(c, 0, 255).astype(np.uint8)
    if LOOK["tan"]:
        c = col.astype(float); c *= 1 - LOOK["tan"] * np.array([0.04, 0.10, 0.18]); col = np.clip(c, 0, 255).astype(np.uint8)
    rough = np.clip(rough * LOOK["rough"], 0.3, 1.0)
    n = nrm.astype(float).copy()
    if FEMALE and z is not None:   # the photo's relief of her own top would show through a leotard
        under = np.minimum(_m(1.10, 1.14), 1 - _m(1.33, 1.36))
        if arm is not None:
            under = under * (1 - np.asarray(Image.fromarray((np.clip(bk.image(np.clip(bk.interp(arm)[:, 0] * 3, 0, 1))[..., 0], 0, 1) * 255).astype(np.uint8)).resize((4096, 2048), Image.BILINEAR)).astype(float) / 255)
        n[..., :2] = 128 + (n[..., :2] - 128) * (1 - under[..., None])
    n[..., :2] = 128 + (n[..., :2] - 128) * (LOOK["nrm"] + (1 - LOOK["nrm"]) * fw[..., None])
    nrm = np.clip(n, 0, 255).astype(np.uint8)
    base = np.dstack([col, a_img])
    orm = np.dstack([ao_img, (rough * 255).astype(np.uint8), np.zeros_like(ao_img)])
    return base, nrm, orm

SHOULDER_SPREAD = {"radius": 0.20, "iters": 60}
if os.environ.get("FIG_SPREAD"): SHOULDER_SPREAD = dict(zip(("radius", "iters"), (float(os.environ["FIG_SPREAD"].split(",")[0]), int(os.environ["FIG_SPREAD"].split(",")[1]))))

def chain_only(W, parent):
    """Per vertex, keep only the dominant bone and its direct parent/children: weight on any
    other bone moves to the dominant's neighbour on the tree path towards it (DQS rule: blend
    chain neighbours only; e.g. abdomen + upper arm becomes thorax + upper arm)."""
    n = W.shape[1]
    anc = []
    for b in range(n):
        a, c = [b], b
        while parent[c] >= 0: c = parent[c]; a.append(c)
        anc.append(a)
    def step(d, b):   # neighbour of d on the path d -> b
        if b in anc[d]: return parent[d]          # b is above d
        a = anc[b]                                # b below d (or in another branch)
        if d in a: return a[a.index(d) - 1]
        return parent[d]                           # another branch: go up first
    dom = W.argmax(1)
    out = np.zeros_like(W)
    for d in range(n):
        m = dom == d
        if not m.any(): continue
        nb = {d} | {c for c in range(n) if parent[c] == d} | ({parent[d]} if parent[d] >= 0 else set())
        for b in range(n):
            tgt = b if b in nb else step(d, b)
            out[m, tgt] += W[m, b]
    return out

def game_weights(V, faces, segs, W0=None):
    """Skin weights on the physics bones (bind pose), then split onto the helper bones; top 4.
    W0: given segment weights (artist weights of a rigged source mesh) instead of the attach."""
    import fit_makehuman as fm
    Bp = fm.phys_bones(segs)
    names = [s["name"] for s in segs]
    W = fm.attach(V, [list(f) for f in faces], Bp, names, [s["parent"] for s in segs], sigma=0.012, iters=6) if W0 is None else W0.copy()
    # Shoulders: the attach transition is ~2 cm wide, which creased the armpit with the
    # arms overhead (QA F4). Re-blend thorax <-> upper arm over ~12 cm along the arm
    # axis, as deltoid, pec and lat skin do. [shape numbers: guesses by eye]
    th = names.index("thorax")
    arm_ids = [i for i, n_ in enumerate(names) if n_.startswith(("upperarm", "forearm", "hand"))]
    w_arm0 = W[:, arm_ids].sum(1)   # before the re-blend: places the singlet armholes
    for nm in ("upperarm_l", "upperarm_r"):
        ua = names.index(nm); seg = segs[ua]
        ax = seg["R"] @ np.array([0, 0, -1.0])
        rel = V - seg["o"]; sa = rel @ ax
        near = (np.linalg.norm(rel, axis=1) < 0.16) & (W[:, th] + W[:, ua] > 0.6)
        u = np.clip((sa + 0.05) / 0.12, 0, 1); t = u * u * (3 - 2 * u)
        tot = W[near, th] + W[near, ua]
        W[near, ua] = tot * t[near]; W[near, th] = tot * (1 - t[near])
    # Spread the shoulder transition over the lat/pec/deltoid skin round the armpit: from the
    # A-pose bind the arm turns up to 120 deg (overhead) and 60 deg (down), and a narrow
    # thorax->arm transition stretched armpit triangles 10-300x under DQS (QA v4 armpit fold).
    import scipy.sparse as sp
    nV = len(V)
    e = np.vstack([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]])
    A = sp.coo_matrix((np.ones(len(e) * 2), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), shape=(nV, nV)).tocsr()
    A.data[:] = 1
    deg = np.asarray(A.sum(1)).ravel()
    W_kit = finish_weights(chain_only(W.copy(), [s["parent"] for s in segs]))   # the singlet doesn't follow the spread
    for nm in ("upperarm_l", "upperarm_r"):
        ua = names.index(nm); seg = segs[ua]
        d = np.linalg.norm(V - seg["o"], axis=1)
        reg = (d < SHOULDER_SPREAD["radius"]) & (W[:, th] + W[:, ua] + W[:, names.index("abdomen")] > 0.5)
        k = np.clip(1 - d / SHOULDER_SPREAD["radius"], 0, 1)[:, None] * reg[:, None]
        for _ in range(SHOULDER_SPREAD["iters"]):
            W = W * (1 - k) + k * (A @ W) / deg[:, None]
    W = chain_only(W, [s["parent"] for s in segs])
    # skin that follows an upper arm takes no abdomen weight (it would sit two bones away from
    # the shoulder helper and drag the armpit skin down: 20x stretched triangles overhead)
    ab = names.index("abdomen")
    for nm in ("upperarm_l", "upperarm_r"):
        m = W[:, names.index(nm)] > 0.01
        W[m, th] += W[m, ab]; W[m, ab] = 0
    J, w = finish_weights(W)
    return J, w, W.argmax(1), w_arm0, W_kit

def finish_weights(W):
    """16 physics-bone weights -> helper split (half swing bones) -> top 4 (J uint8, w float32)."""
    W = W.copy(); Wh = []
    for h in HELPERS_META:
        p, c = h["parent"], h["child"]
        m = np.minimum(W[:, p], W[:, c]); W[:, p] -= m; W[:, c] -= m; Wh.append(2 * m)
    W = np.c_[W, np.stack(Wh, 1)]
    J = np.argsort(-W, 1)[:, :4]
    w = np.take_along_axis(W, J, 1); w[w < 0.02] = 0; w /= w.sum(1, keepdims=True)
    return J.astype(np.uint8), w.astype(np.float32)

# ---------------------------------------------------------------- clothing, hair, eyes
def _ell(P, c, r):
    return np.sqrt((((P - np.array(c)) / np.array(r)) ** 2).sum(1)) - 1

ARM_WEIGHT = None   # set in main(): upper-arm skin weight of the nearest body vertex
HEAD_WEIGHT = None  # set in main(): head skin weight of the nearest body vertex

def kit_regions(segs):
    """Region functions (negative inside) in the bind-pose world frame, and per-point fabric offset."""
    seg = {s["name"]: s for s in segs}
    S, SH = KIT["singlet"], KIT["shorts"]
    head = seg["head"]

    def singlet(P):
        # Men's competition singlet (Worlds 2025/2026 footage): U neckline in front, high round
        # neck at the back, straps ~4 cm wide on top of the shoulder leaving the deltoid bare,
        # armholes down to ~6 cm below the armpit. Tucked into the shorts.
        x, y, z = P[:, 0], np.abs(P[:, 1]), P[:, 2]
        zt = head["o"][2]                         # base of the neck
        fr = np.clip(0.5 + x / 0.08, 0, 1)        # 1 front, 0 back
        nz = zt + 0.06 - fr * 0.035
        nrz = 0.05 + fr * (0.030 if FEMALE else 0.055)   # front opening deeper
        nry = 0.068 + 0.012 * fr
        neck = -(np.sqrt((y / nry) ** 2 + ((z - nz) / nrz) ** 2) - 1) * 0.06
        # armhole: outer edge of the strap, widening down to the side of the chest
        u = np.clip((zt + 0.03 - z) / 0.21, 0, 1)
        y_edge = 0.112 - 0.012 * (1 - fr) + 0.075 * u ** 0.8
        arm = np.where(z > zt - 0.19, y - y_edge, -1.0)
        low = (S["z_low"] - 0.02) - z
        top = z - (zt + 0.08)
        terms = [neck, arm, low, top]
        if ARM_WEIGHT is not None:   # never on skin that follows the upper arm or the head
            terms.append((ARM_WEIGHT(P) - 0.30) * 0.2)
        if HEAD_WEIGHT is not None:
            terms.append((HEAD_WEIGHT(P) - 0.15) * 0.2)
        return np.max(np.stack(terms), 0)

    def leg_s(P):   # distance down the thigh axis on the point's own side
        out = np.empty(len(P))
        for side, nm in ((1, "thigh_l"), (-1, "thigh_r")):
            t = seg[nm]; d = t["R"] @ np.array([0, 0, -1.0])
            m = np.sign(P[:, 1] + 1e-9) == side
            out[m] = (P[m] - t["o"]) @ d
        return out

    def shorts(P):
        return np.maximum(P[:, 2] - SH["waist_z"], leg_s(P) - SH["hem_below_hip"])

    def shorts_t(P):
        u = np.clip(leg_s(P) / SH["hem_below_hip"], 0, 1)
        t = SH["thickness_waist"] + (SH["thickness_hem"] - SH["thickness_waist"]) * u ** 1.5
        band = np.clip((P[:, 2] - (SH["waist_z"] - SH["band"])) / SH["band"], 0, 1)
        return t + 0.003 * band

    def hair_line(L):
        """Hairline height (head frame) by angle round the head: forehead, temples, sideburns,
        above the ears, nape. Short athletic cut (Worlds 2026 close-ups)."""
        from shape import hairline_z
        return hairline_z(L)

    def hair(P):
        L = (P - head["o"]) @ head["R"]
        return hair_line(L) - L[:, 2]

    def hair_t(P):   # volume on top, short fade at the sides and back, thinning to ~1 mm at the hairline
        L = (P - head["o"]) @ head["R"]
        from shape import hairline_z
        edge = np.clip((L[:, 2] - hairline_z(L)) / 0.015, 0, 1)
        return (0.0012 + 0.0023 * edge) + 0.0105 * np.clip((L[:, 2] - 0.19) / 0.06, 0, 1) ** 1.5 * edge

    def singlet_t(P):   # stretch fabric: close to the skin, a little more off it at the armhole edge
        return np.full(len(P), S["thickness"])

    return {"singlet": (singlet, singlet_t, (np.array([-0.2, -0.33, 0.85]), np.array([0.2, 0.33, 1.52]))),
            "shorts": (shorts, shorts_t, (np.array([-0.22, -0.3, 0.55]), np.array([0.22, 0.3, 1.06]))),
            "hair": (hair, hair_t,
                     (head["o"] + np.array([-0.15, -0.12, 0.08]), head["o"] + np.array([0.13, 0.12, 0.30])))}

def transfer_weights(body, J, W, P, remap=None):
    """Skin weights at points P: interpolated (barycentric) from the closest point on the body surface.
    remap moves one bone's weight onto another (the singlet's armholes follow the shoulder helper,
    not the whole arm, so the fabric isn't dragged into a sleeve)."""
    nb = 16 + len(HELPERS_META) + len(TOES)
    D = np.zeros((len(J), nb)); np.put_along_axis(D, J.astype(int), W, 1)
    for a_, b_ in (remap or {}).items():
        D[:, b_] += D[:, a_]; D[:, a_] = 0
    cp, _, tri = trimesh.proximity.closest_point(body, P)
    bc = trimesh.triangles.points_to_barycentric(body.triangles[tri], cp)
    f = body.faces[tri]
    Dp = sum(bc[:, k:k + 1] * D[f[:, k]] for k in range(3))
    # Interpolating across a triangle can mix a parent and child directly (thorax + upper arm,
    # up to ~170 deg apart with the arms overhead). Keep the body's rule: a vertex blends only
    # neighbours in the chain parent - helper - child, so every blended pair is <= ~90 deg apart
    # (needed for dual-quaternion skinning, and smoother with linear blending too).
    for k, h in enumerate(HELPERS_META):
        p_, c_ = h["parent"], h["child"]
        m = np.minimum(Dp[:, p_], Dp[:, c_]); Dp[:, p_] -= m; Dp[:, c_] -= m; Dp[:, 16 + k] += 2 * m
    Jp = np.argsort(-Dp, 1)[:, :4]
    wp = np.take_along_axis(Dp, Jp, 1); wp[wp < 0.02] = 0; wp /= wp.sum(1, keepdims=True)
    return Jp.astype(np.uint8), wp.astype(np.float32)

LYCRA_BRIDGE = {"singlet": 0.010, "shorts": 0.007}   # m, blur of the body SDF the fabric follows

def garment(G, name, fns, tris):
    """Fabric shell: everything within thickness(p) of the body, inside the region."""
    region, thick, (blo, bhi) = fns
    h = G.h
    sl = tuple(slice(max(0, int((blo[d] - G.lo[d]) / h)), min(G.n[d], int((bhi[d] - G.lo[d]) / h) + 1)) for d in range(3))
    P = G.points(sl)
    # The region terms (arm-weight armholes, cut planes) are not distance fields and
    # are noisy at voxel scale, which gave saw-tooth hems: low-pass them first.
    R = ndimage.gaussian_filter(region(P).reshape(G.tot[sl].shape), sigma=2.0)
    body = G.tot[sl]
    if name in LYCRA_BRIDGE:   # stretch fabric bridges hollows (under the pecs, between the abs, the crotch)
        body = np.minimum(body, ndimage.gaussian_filter(body, sigma=LYCRA_BRIDGE[name] / h))
    f = np.maximum(body - thick(P).reshape(body.shape), R)
    pad = np.pad(f, 1, constant_values=1.0)   # close the shell at the box faces
    lo = np.array([G.axes[d][sl[d].start] for d in range(3)]) - h
    m, _ = polygonise(pad, lo, h, tris, smooth=6, keep_largest=False)
    return m

def eye_meshes(segs, world_eyes=None):
    head = next(s for s in segs if s["name"] == "head")
    parts = []
    specs = [(np.array(e["centre"]) * np.array([1, sd, 1]), e["radius"]) for e in EYES for sd in (1, -1)] if world_eyes is None else \
        [((c - head["o"]) @ head["R"], r) for c, r in world_eyes]
    for c, rad in specs:
            sph = trimesh.creation.icosphere(subdivisions=3, radius=rad)
            V = sph.vertices
            ang = np.degrees(np.arccos(np.clip(V[:, 0] / rad, -1, 1)))  # angle from straight ahead
            col = np.where((ang < 13)[:, None], srgb_to_linear([0.03, 0.02, 0.02]),
                  np.where((ang < 30)[:, None], srgb_to_linear([0.30, 0.20, 0.12]), srgb_to_linear([0.93, 0.92, 0.90])))
            Vw = (V + c) @ head["R"].T + head["o"]
            parts.append((Vw, sph.faces, col))
    V = np.vstack([p[0] for p in parts]); F = np.vstack([p[1] + sum(len(q[0]) for q in parts[:k]) for k, p in enumerate(parts)])
    C = np.vstack([p[2] for p in parts])
    return trimesh.Trimesh(V, F, process=False), C

# ---------------------------------------------------------------- skinning + colour
# Helper bones (not in the physics): at each big joint a bone that takes half the
# joint's rotation, so the skin round the joint bends half-way instead of pinching.
# A helper is the child segment with half of its swing since the bind pose taken
# away (it keeps the full axial twist), at the child's joint centre:
# with L = R_parent^T R_child and Lb its bind value (skeleton.json "helpers"
# qref), D = Lb^T L = swing * twist about the limb axis z, and the helper's
# local rotation is Lb * half(swing) * twist. Must match bone_pose.hpp.
HELPER_NAMES = ["shoulder_l", "shoulder_r", "elbow_l", "elbow_r", "hip_l", "hip_r", "knee_l", "knee_r"]

def half_quat(q):
    """Half of the rotation q (x,y,z,w), shortest arc."""
    q = np.array(q, float); q = q if q[..., 3].mean() >= 0 else -q
    h = q + np.array([0, 0, 0, 1.0]); return h / np.linalg.norm(h, axis=-1, keepdims=True)

def swing_quat(da, db):
    """Shortest-arc rotation (x,y,z,w) taking unit vectors da to db (rows)."""
    q = np.c_[np.cross(da, db), 1 + (da * db).sum(-1)]
    return q / np.linalg.norm(q, axis=-1, keepdims=True)

def half_of(q):
    q = q * np.where(q[:, 3:4] < 0, -1, 1)
    h = q + np.array([0, 0, 0, 1.0]); return h / np.linalg.norm(h, axis=-1, keepdims=True)

def helper_local(qL, qLb):  # qLb: the reference
    """Helper local quaternions for child local rotations qL (N,4)."""
    n = len(qL)
    conjb = np.tile(qLb * np.array([-1, -1, -1, 1]), (n, 1))
    D = quat_mul(conjb, qL)
    tw = np.c_[np.zeros((n, 2)), D[:, 2], D[:, 3]]
    tw /= np.maximum(np.linalg.norm(tw, axis=-1, keepdims=True), 1e-12)
    sw = quat_mul(D, tw * np.array([-1, -1, -1, 1]))
    return quat_mul(np.tile(qLb, (n, 1)), quat_mul(half_of(sw), tw))

def helper_bind(segs, meta):
    out = []
    for name, h in zip(HELPER_NAMES, meta["helpers"]):
        p, c = segs[h["parent"]], segs[h["child"]]
        qref = np.array(h["qref"])
        qloc = helper_local(mat_to_quat(p["R"].T @ c["R"])[None], qref)[0]
        out.append(dict(name=name, p=h["parent"], c=h["child"], R=p["R"] @ qmat_np(qloc), o=c["o"].copy(),
                        jointPos=c["jointPos"], qref=qref))
    return out

def qmat_np(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                     [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                     [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])

def neighbours_avg(X, faces, n_iter):
    """Average each vertex value with its mesh neighbours (umbrella operator)."""
    import scipy.sparse as sp
    nV = len(X)
    e = np.vstack([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]])
    A = sp.coo_matrix((np.ones(len(e) * 2), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), shape=(nV, nV)).tocsr()
    A.data[:] = 1
    A = A + sp.identity(nV, format="csr")
    D = np.asarray(A.sum(1)).ravel()
    for _ in range(n_iter):
        X = (A @ X) / D[:, None]
    return X

def skin_weights(V, faces, segs, scales, sigma=0.012, smooth_iter=4):
    Fv = np.stack([seg_field(s, scales[i], V) for i, s in enumerate(segs)], 1)  # (N,16)
    nb = {i: {i} for i in range(len(segs))}
    for i, s in enumerate(segs):
        if s["parent"] >= 0: nb[i].add(s["parent"]); nb[s["parent"]].add(i)
    own = Fv.argmin(1)
    W = np.zeros_like(Fv)
    for i in range(len(segs)):
        rows = own == i
        cols = sorted(nb[i])
        d = Fv[np.ix_(rows, cols)] - Fv[rows, i][:, None]
        W[np.ix_(rows, cols)] = np.exp(-np.maximum(d, 0) / sigma)
    W /= W.sum(1, keepdims=True)
    W = neighbours_avg(W, faces, smooth_iter)   # soften creases at joints
    idx = {s["name"]: i for i, s in enumerate(segs)}
    # Spread the shoulder transition over the lat/pec/deltoid skin round the armpit: from the
    # A-pose bind the arm turns up to 120 deg (overhead) and 60 deg (down), and a narrow
    # thorax->arm transition stretched armpit triangles 10-300x under DQS (QA v4 armpit fold).
    import scipy.sparse as sp
    nV = len(V)
    e = np.vstack([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]])
    A = sp.coo_matrix((np.ones(len(e) * 2), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), shape=(nV, nV)).tocsr()
    A.data[:] = 1
    deg = np.asarray(A.sum(1)).ravel()
    W_kit = finish_weights(chain_only(W.copy(), [s["parent"] for s in segs]))   # the singlet doesn't follow the spread
    for nm in ("upperarm_l", "upperarm_r"):
        ua = names.index(nm); seg = segs[ua]
        d = np.linalg.norm(V - seg["o"], axis=1)
        reg = (d < SHOULDER_SPREAD["radius"]) & (W[:, th] + W[:, ua] + W[:, names.index("abdomen")] > 0.5)
        k = np.clip(1 - d / SHOULDER_SPREAD["radius"], 0, 1)[:, None] * reg[:, None]
        for _ in range(SHOULDER_SPREAD["iters"]):
            W = W * (1 - k) + k * (A @ W) / deg[:, None]
    W = chain_only(W, [s["parent"] for s in segs])
    Wh = []
    for h in HELPERS_META:   # move the shared part of parent/child weight onto the half-rotation helper
        p, c = h["parent"], h["child"]
        m = np.minimum(W[:, p], W[:, c]); W[:, p] -= m; W[:, c] -= m; Wh.append(2 * m)
    W = np.c_[W, np.stack(Wh, 1)]
    J = np.argsort(-W, 1)[:, :4]
    w = np.take_along_axis(W, J, 1)
    w[w < 0.02] = 0
    w /= w.sum(1, keepdims=True)
    return J.astype(np.uint8), w.astype(np.float32), own

def srgb_to_linear(c):
    c = np.asarray(c, float)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)

SKIN = srgb_to_linear(SKIN_SRGB)

def colours(V, own, segs):
    """Skin tone with slightly redder lips, knuckles and knees, darker brows (vertex colours)."""
    C = np.tile(SKIN, (len(V), 1))
    head = next(s for s in segs if s["name"] == "head")
    L = (V - head["o"]) @ head["R"]
    x, y, z = L.T
    lips = (own == 3) & (x > 0.075) & (np.abs(y) < 0.026) & (z > 0.092) & (z < 0.116)
    brow = (own == 3) & (x > 0.066) & (np.abs(y) > 0.012) & (np.abs(y) < 0.052) & (z > 0.186) & (z < 0.200)
    C[lips] = srgb_to_linear([0.72, 0.45, 0.42])
    C[brow] = srgb_to_linear([0.30, 0.21, 0.16])
    return C

# ---------------------------------------------------------------- glTF writer
C_YUP = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]], float)   # physics z-up -> glTF y-up
Q_YUP = [-np.sqrt(0.5), 0, 0, np.sqrt(0.5)]                     # same rotation as quaternion (x,y,z,w)

def mat_to_quat(R):
    t = np.trace(R)
    if t > 0:
        s = np.sqrt(t + 1) * 2; return np.array([(R[2, 1] - R[1, 2]) / s, (R[0, 2] - R[2, 0]) / s, (R[1, 0] - R[0, 1]) / s, s / 4])
    i = int(np.argmax(np.diag(R))); j, k = (i + 1) % 3, (i + 2) % 3
    s = np.sqrt(1 + R[i, i] - R[j, j] - R[k, k]) * 2
    q = np.zeros(4); q[i] = s / 4; q[j] = (R[j, i] + R[i, j]) / s; q[k] = (R[k, i] + R[i, k]) / s; q[3] = (R[k, j] - R[j, k]) / s
    return q

def quat_mul(a, b):
    ax, ay, az, aw = a.T; bx, by, bz, bw = b.T
    return np.stack([aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                     aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz], -1)

class GLB:
    def __init__(self): self.bin = bytearray(); self.views = []; self.acc = []
    def add(self, arr, ctype, typ, target=None, minmax=False, normalized=False):
        arr = np.ascontiguousarray(arr)
        while len(self.bin) % 4: self.bin += b"\0"
        v = {"buffer": 0, "byteOffset": len(self.bin), "byteLength": arr.nbytes}
        if target: v["target"] = target
        self.bin += arr.tobytes(); self.views.append(v)
        a = {"bufferView": len(self.views) - 1, "componentType": ctype, "count": int(arr.shape[0]), "type": typ}
        if normalized: a["normalized"] = True
        if minmax:
            a["min"] = arr.reshape(arr.shape[0], -1).min(0).tolist(); a["max"] = arr.reshape(arr.shape[0], -1).max(0).tolist()
        self.acc.append(a); return len(self.acc) - 1
    def add_bytes(self, data):
        while len(self.bin) % 4: self.bin += b"\0"
        self.views.append({"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)})
        self.bin += data; return len(self.views) - 1

# Hand morph targets (glTF, on the body primitive; weights set by the game; on the head the same targets hold
# the face: "flat" is a blink, "fist" the effort, see fit_rocketbox.FACES): straight spread
# fingers for hands on the floor, and a loose sprinter's fist. Weight 0 = the relaxed fit.
HAND_TARGETS = {"flat": {"curl": (0, 0, 0), "thumb_curl": (0, 0, 0), "close": 0.15},
                "fist": {"curl": (50, 75, 50), "thumb_curl": (10, 35, 30), "close": 0.85}}

# Visual-only toe bones (bones 24, 25: toe_l, toe_r), children of the feet at the ball of the
# foot (MTP). The physics has one foot segment; bone_pose.hpp bends these so the toes stay on
# the floor when the heel lifts. Filled by add_toes(); empty for bodies without toe weights.
TOES = []

def add_toes(V, J, W, segs, share, mtp):
    """Move each vertex's toe share of its foot weight onto the toe bone; record the bones."""
    names = [s_["name"] for s_ in segs]
    J = J.copy(); W = W.astype(float).copy()
    nb = 16 + len(HELPERS_META)
    for c, sd in enumerate("lr"):
        fi = names.index("foot_" + sd); ti = nb + c
        t = np.clip(share[:, c], 0, 1)
        slot = np.where(J == fi, W, 0).argmax(1); wf = W[np.arange(len(W)), slot]
        has = (J[np.arange(len(J)), slot] == fi) & (wf > 0) & (t > 0.02)
        move = wf * t
        for v in np.nonzero(has)[0]:
            W[v, slot[v]] -= move[v]
            free = np.nonzero(W[v] <= 1e-6)[0]
            k = free[0] if len(free) else int(np.argmin(W[v]))
            if not len(free): W[v, slot[v]] += W[v, k]   # the dropped bone's weight stays with the foot
            J[v, k] = ti; W[v, k] = move[v]
        foot = segs[fi]
        sel = t > 0.5
        tipx = V[sel][:, 0].max()
        tip = np.array([tipx, V[sel][:, 1].mean(), V[sel][:, 2].min()])
        if not OWN_TABLES:
            tip = foot["o"] + foot["R"] @ header_table("toes")[sd][1]
        TOES.append(dict(name="toe_" + sd, p=fi, R=foot["R"].copy(), o=np.asarray(mtp[sd], float),
                         jointPos=foot["R"].T @ (np.asarray(mtp[sd], float) - foot["o"]),
                         tipLocal=foot["R"].T @ (tip - foot["o"])))
        print(f"toe_{sd}: MTP (foot frame) {np.round(TOES[-1]['jointPos'], 4).tolist()}, "
              f"tip {np.round(TOES[-1]['tipLocal'], 4).tolist()}, {int(sel.sum())} toe vertices", file=sys.stderr)
    W /= W.sum(1, keepdims=True)
    return J, W.astype(np.float32)   # tools/level_feet.py puts the toe joints where bone_pose.hpp has them

SEAT_HOLD = float(os.environ.get("FIG_SEAT_HOLD", 0.6))
# Armpit hold (Rocketbox): skin under the singlet and its armhole edge keep only ARMPIT_HOLD of
# the artist's upper-arm/shoulder weight (the rest goes to the thorax). The share ramps back to the
# artist weight from ARMPIT_RAMP[0] m inside the armhole edge to ARMPIT_RAMP[1] m outside it, so
# the stretch with the arms overhead happens in the bare armpit skin, not in the fabric.
ARMPIT_HOLD = float(os.environ.get("FIG_ARMPIT_HOLD", 0.35))
ARMPIT_RAMP = [float(x) for x in os.environ.get("FIG_ARMPIT_RAMP", "-0.02,0.03").split(",")]

SINGLET_SMOOTH = int(os.environ.get("FIG_SINGLET_SMOOTH", 4))
SINGLET_HIDE = float(os.environ.get("FIG_SINGLET_HIDE", 0.0))   # skin hidden this far inside the singlet's edge

def smooth_weights(V, F, J, W, iters):
    """Average each vertex's bone weights with its mesh neighbours' (uniform Laplacian), then keep
    the chain rule and the top four. Neighbouring fabric vertices with unlike weights pull apart
    into saw teeth once the arm swings far (arms overhead)."""
    from scipy import sparse
    nb = 16 + len(HELPERS_META) + len(TOES)
    D = np.zeros((len(J), nb)); np.put_along_axis(D, J.astype(int), W.astype(float), 1)
    E = np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]); E = np.vstack([E, E[:, ::-1]])
    A = sparse.coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), shape=(len(J), len(J))).tocsr()
    A.data[:] = 1; deg = np.asarray(A.sum(1)).ravel()
    for _ in range(iters):
        D = 0.5 * D + 0.5 * (A @ D) / np.maximum(deg, 1)[:, None]
    for k, h in enumerate(HELPERS_META):
        p_, c_ = h["parent"], h["child"]
        m = np.minimum(D[:, p_], D[:, c_]); D[:, p_] -= m; D[:, c_] -= m; D[:, 16 + k] += 2 * m
    Jp = np.argsort(-D, 1)[:, :4]
    wp = np.take_along_axis(D, Jp, 1); wp[wp < 0.02] = 0; wp /= wp.sum(1, keepdims=True)
    return Jp.astype(np.uint8), wp.astype(np.float32)

def strap_clav(P, Jg, Wg, segs):
    """QA v9: with the arms overhead the straps were pulled up by the arm into points beside the
    neck. On top of the shoulder (strap width) skin and fabric ride on the collarbone instead.
    Applied to the skin so the singlet, which copies the skin's weights, and the skin beside the
    strap edge move alike (they cut through each other in saw teeth when only the fabric moved)."""
    names_ = [s_["name"] for s_ in segs]; Jg = Jg.copy(); Wg = Wg.astype(float).copy()
    for sd in "lr":
        ua = names_.index("upperarm_" + sd); sh = segs[ua]["o"]
        hp_ = 16 + next(k_ for k_, h in enumerate(HELPERS_META) if h["child"] == ua)
        cl = 16 + len(HELPERS_META) + next(k_ for k_, t_ in enumerate(TOES) if t_["name"] == "clav_" + sd)
        f = np.clip((P[:, 2] - (sh[2] - 0.05)) / 0.04, 0, 1) * np.clip((abs(sh[1]) + 0.01 - np.abs(P[:, 1])) / 0.03, 0, 1) \
            * ((P[:, 1] * sh[1]) > 0) * STRAP_CLAV
        arm = np.isin(Jg, [ua, hp_])
        mv = (Wg * arm).sum(1) * f
        Wg[arm] *= np.repeat(1 - f[:, None], 4, 1)[arm]
        has = Jg == cl
        add_here = np.where(has.any(1), has.argmax(1), -1)
        for v in np.nonzero(mv > 1e-4)[0]:
            if add_here[v] >= 0: Wg[v, add_here[v]] += mv[v]
            else:
                k_ = int(np.argmin(Wg[v])); lost = Wg[v, k_]; Jg[v, k_] = cl; Wg[v, k_] = mv[v] + lost
    return Jg, (Wg / Wg.sum(1, keepdims=True)).astype(np.float32)

STRAP_CLAV = float(os.environ.get("FIG_STRAP_CLAV", 1.0))

def armpit_hold(V, J, W, segs, region):
    names = [s_["name"] for s_ in segs]; th = names.index("thorax")
    sh = [names.index("upperarm_l"), names.index("upperarm_r")] + \
         [16 + k for k, h_ in enumerate(HELPERS_META) if names[h_["child"]].startswith("upperarm")]
    R = region(V)
    f = (1 - ARMPIT_HOLD) * (1 - np.clip((R - ARMPIT_RAMP[0]) / (ARMPIT_RAMP[1] - ARMPIT_RAMP[0]), 0, 1))
    J = J.copy(); W = W.astype(float).copy()
    arm = np.isin(J, sh); mv = (W * arm).sum(1) * f
    W[arm] *= np.repeat(1 - f[:, None], 4, 1)[arm]
    has = J == th
    for v in np.nonzero(mv > 1e-4)[0]:
        if has[v].any(): W[v, has[v].argmax()] += mv[v]
        else:
            k_ = int(np.argmin(W[v])); lost = W[v, k_]; J[v, k_] = th; W[v, k_] = mv[v] + lost
    print(f"armpit hold: {int((mv > 1e-3).sum())} skin vertices, {mv.sum():.1f} arm weight moved to the thorax")
    return J, (W / W.sum(1, keepdims=True)).astype(np.float32)

def add_clavicles(V, F, J, W, segs, share, sc):
    """Visual-only collarbones (bones 26, 27: clav_l, clav_r), children of the thorax at the
    sternoclavicular joint. A vertex's collarbone share (the avatar's Clavicle weights plus the
    top-of-shoulder skin settle_shoulders took off the arm) moves off its thorax weight."""
    names = [s_["name"] for s_ in segs]; th = names.index("thorax")
    J = J.copy(); W = W.astype(float).copy()
    nb = 16 + len(HELPERS_META) + len(TOES)
    share = neighbours_avg(share, F, 6)   # Biped clavicle weights end in a hard edge
    for c, sd in enumerate("lr"):
        ci = nb + c
        slot = np.where(J == th, W, 0).argmax(1); wt = W[np.arange(len(W)), slot]
        has = (J[np.arange(len(J)), slot] == th) & (wt > 0) & (share[:, c] > 0.01)
        move = np.minimum(wt, share[:, c])
        for v in np.nonzero(has)[0]:
            W[v, slot[v]] -= move[v]
            free = np.nonzero(W[v] <= 1e-6)[0]
            k = free[0] if len(free) else int(np.argmin(W[v]))
            if not len(free): W[v, slot[v]] += W[v, k]
            J[v, k] = ci; W[v, k] = move[v]
        tho = segs[th]
        TOES.append(dict(name="clav_" + sd, p=th, R=tho["R"].copy(), o=np.asarray(sc[sd], float),
                         jointPos=tho["R"].T @ (np.asarray(sc[sd], float) - tho["o"])))
        print(f"clav_{sd}: SC joint (thorax frame) {np.round(TOES[-1]['jointPos'], 4).tolist()}, "
              f"{int((move[has] > 0.3).sum())} vertices > 0.3", file=sys.stderr)
    W /= W.sum(1, keepdims=True)
    import re
    hp = open(os.path.join(os.path.dirname(__file__), "..", "include", "tumble_figure", "bone_pose.hpp")).read()
    rows = re.findall(r"\{tumble::UpperArm[LR], ([+-]1), \{([^}]*)\}\}", hp)
    for (sg, sc_), t_ in zip(rows, TOES[-2:]):
        e = np.abs(np.array([float(x) for x in sc_.split(",")]) - t_["jointPos"]).max()
        if e > 0.001: print(f"warning: bone_pose.hpp kClavs is {e*1000:.1f} mm off; update it to the values above", file=sys.stderr)
    return J, W.astype(np.float32)

# ---- python mirror of bone_pose.hpp's toeBend() and clavRot() (keep in step) for the clips
def _axis_angle(a, t):
    a = np.asarray(a, float); a = a / np.linalg.norm(a); c, s_ = np.cos(t), np.sin(t)
    K = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]])
    return np.eye(3) + s_ * K + (1 - c) * K @ K

def toe_bend(mtp, tip, R, o, floor=0.0, mx=1.0472):
    m = o + R @ mtp; d = R @ (tip - mtp)
    target = min(floor, m[2])
    if m[2] + d[2] >= target - 1e-4: return 0.0
    a = R @ np.array([0, 1.0, 0])
    sgn = 1.0 if (a[0] * d[1] - a[1] * d[0]) >= 0 else -1.0
    tz = lambda th: m[2] + (_axis_angle(a, sgn * th) @ d)[2]
    if tz(mx) <= target: return sgn * mx
    lo, hi = 0.0, mx
    for _ in range(30):
        mid = 0.5 * (lo + hi)
        if tz(mid) < target: lo = mid
        else: hi = mid
    return sgn * hi

CLAV = {"elev_per_arm": 0.33, "elev_start": 0.5, "elev_max": 0.55, "prot_per_fwd": 0.25, "prot_max": 0.30}

def clav_rot(side, Rth, Rua):
    u = Rth.T @ (Rua @ np.array([0, 0, -1.0]))
    e = np.arccos(np.clip(-u[2], -1, 1))
    phi = min(CLAV["elev_max"], CLAV["elev_per_arm"] * max(0.0, e - CLAV["elev_start"]))
    psi = np.clip(CLAV["prot_per_fwd"] * u[0], -CLAV["prot_max"], CLAV["prot_max"])
    return _axis_angle([0, 0, 1], -side * psi) @ _axis_angle([1, 0, 0], side * phi)

def extra_local(t_, segs, Rw, Ow):
    """Local rotation (rel. to the parent segment) of a toe/collarbone for world segment frames."""
    if "tipLocal" in t_:
        th = toe_bend(t_["jointPos"], t_["tipLocal"], Rw[t_["p"]], Ow[t_["p"]])
        return _axis_angle([0, 1, 0], th)
    names = [s_["name"] for s_ in segs]; ua = names.index("upperarm_" + t_["name"][-1])
    side = 1 if t_["name"].endswith("_l") else -1
    Lb = clav_rot(side, segs[t_["p"]]["R"], segs[ua]["R"])
    return clav_rot(side, Rw[t_["p"]], Rw[ua]) @ Lb.T

def write_glb(path, parts, segs, anims, extras, meta):
    """parts: list of dict(name, V, N, F, J, W, C or None, material=dict). Part 0 must be the body."""
    helpers = helper_bind(segs, meta)
    g = GLB()
    prims, mats, images, textures = [], [], [], []
    target_names = []
    for p in parts:
        Nn = np.nan_to_num(np.asarray(p["N"], float)); ln = np.linalg.norm(Nn, axis=1)
        Nn[ln < 1e-8] = [0, 0, 1.0]; p["N"] = Nn / np.linalg.norm(Nn, axis=1, keepdims=True)
        p["J"] = np.where(np.asarray(p["W"]) > 0, p["J"], 0)
        if p.get("T") is not None: p["T"] = np.nan_to_num(p["T"])
        attrs = {"POSITION": g.add((p["V"] @ C_YUP.T).astype(np.float32), 5126, "VEC3", 34962, minmax=True),
                 "NORMAL": g.add((p["N"] @ C_YUP.T).astype(np.float32), 5126, "VEC3", 34962),
                 "JOINTS_0": g.add(p["J"].astype(np.uint8), 5121, "VEC4", 34962),
                 "WEIGHTS_0": g.add(p["W"].astype(np.float32), 5126, "VEC4", 34962)}
        if p.get("C") is not None:
            attrs["COLOR_0"] = g.add(np.c_[p["C"], np.ones(len(p["C"]))].astype(np.float32), 5126, "VEC4", 34962)
        if p.get("UV") is not None:
            attrs["TEXCOORD_0"] = g.add(p["UV"].astype(np.float32), 5126, "VEC2", 34962)
            attrs["TANGENT"] = g.add(np.c_[p["T"][:, :3] @ C_YUP.T, p["T"][:, 3]].astype(np.float32), 5126, "VEC4", 34962)
        mat = dict(p["material"], name=p["name"])
        if p.get("tex"):
            def tex(png):
                images.append({"bufferView": g.add_bytes(png), "mimeType": "image/png"})
                textures.append({"sampler": 0, "source": len(images) - 1})
                return {"index": len(textures) - 1}
            pbr = dict(mat.get("pbrMetallicRoughness", {}))
            pbr["baseColorTexture"] = tex(p["tex"]["baseColor"])
            mat["normalTexture"] = tex(p["tex"]["normal"])
            orm = tex(p["tex"]["orm"])
            pbr["metallicRoughnessTexture"] = orm; mat["occlusionTexture"] = dict(orm)
            pbr["metallicFactor"] = 0.0; pbr.setdefault("roughnessFactor", 1.0)
            mat["pbrMetallicRoughness"] = pbr
        mats.append(mat)
        ex = {"part": p["name"]}
        if p.get("F_hidden") is not None and len(p["F_hidden"]):
            ex["hidden_faces_accessor"] = g.add(p["F_hidden"].astype(np.uint32).reshape(-1), 5125, "SCALAR")
        prim = {"attributes": attrs, "indices": g.add(p["F"].astype(np.uint32).reshape(-1), 5125, "SCALAR", 34963),
                "material": len(mats) - 1, "extras": ex}
        if p.get("targets"):
            prim["targets"] = [{"POSITION": g.add((dp @ C_YUP.T).astype(np.float32), 5126, "VEC3", 34962, minmax=True),
                                "NORMAL": g.add((dn @ C_YUP.T).astype(np.float32), 5126, "VEC3", 34962)}
                               for _, dp, dn in p["targets"]]
            target_names = [n_ for n_, _, _ in p["targets"]]
        prims.append(prim)
    ibm = []
    for s in list(segs) + helpers + TOES:
        M = np.eye(4); M[:3, :3] = C_YUP @ s["R"]; M[:3, 3] = C_YUP @ s["o"]
        ibm.append(np.linalg.inv(M).T.reshape(-1))   # column-major
    ibma = g.add(np.array(ibm, np.float32), 5126, "MAT4")
    nodes = [{"name": "physics_frame_zup", "rotation": Q_YUP, "children": [1]}]
    for i, s in enumerate(segs):
        if s["parent"] < 0: t, R = s["o"], s["R"]
        else:
            P = segs[s["parent"]]; t, R = s["jointPos"], P["R"].T @ s["R"]
        n = {"name": s["name"], "translation": [float(x) for x in t], "rotation": [float(x) for x in mat_to_quat(R)],
             "extras": {"mass_kg": s["mass"], "physics_segment": i}}
        ch = [k + 1 for k, c in enumerate(segs) if c["parent"] == i] + [17 + k for k, h in enumerate(helpers) if h["p"] == i] \
            + [17 + len(helpers) + k for k, t_ in enumerate(TOES) if t_["p"] == i]
        if ch: n["children"] = ch
        nodes.append(n)
    for h in helpers:
        nodes.append({"name": "helper_" + h["name"], "translation": [float(x) for x in h["jointPos"]],
                      "rotation": [float(x) for x in mat_to_quat(segs[h["p"]]["R"].T @ h["R"])],
                      "extras": {"helper": "half of the swing of " + segs[h["c"]]["name"]}})
    for t_ in TOES:
        ex_ = ({"toe": "visual only: bone_pose.hpp bends it to keep the toes on the floor",
                "tip_in_foot_frame": [float(x) for x in t_["tipLocal"]]} if "tipLocal" in t_ else
               {"collarbone": "visual only: bone_pose.hpp raises it with the arm"})
        nodes.append({"name": t_["name"], "translation": [float(x) for x in t_["jointPos"]], "extras": ex_})
    nodes.append({"name": "gymnast", "mesh": 0, "skin": 0})
    gl = {"asset": {"version": "2.0", "generator": "tumbling/figure/tools/make_figure.py"},
          "scene": 0, "scenes": [{"nodes": [0, len(nodes) - 1]}], "nodes": nodes,
          "skins": [{"name": "physics_skeleton", "joints": list(range(1, 17 + len(helpers) + len(TOES))), "inverseBindMatrices": ibma, "skeleton": 1}],
          "materials": mats,
          **({"images": images, "textures": textures,
              "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071}]} if images else {}),
          "meshes": [dict({"name": "gymnast", "primitives": prims},
                          **({"weights": [0.0] * len(target_names), "extras": {"targetNames": target_names}} if target_names else {}))],
          "extras": extras}
    if anims:
        gl["animations"] = []
        for name, A in anims.items():
            fr = A["frames"]; t0 = fr[0]["t"]
            T = np.array([f["t"] - t0 for f in fr], np.float32)
            B = np.array([f["b"] for f in fr]).reshape(len(fr), 16, 7)
            O, Q = B[:, :, :3], B[:, :, 3:]
            Q = Q / np.linalg.norm(Q, axis=2, keepdims=True)
            tin = g.add(T, 5126, "SCALAR", minmax=True)
            ch, sm = [], []
            locq = {}
            for i, s in enumerate(segs):
                if s["parent"] < 0: q = Q[:, i]
                else:
                    qp = Q[:, s["parent"]] * np.array([-1, -1, -1, 1]); q = quat_mul(qp, Q[:, i])
                locq[i] = q.copy()
                for k in range(1, len(q)):       # keep hemisphere continuity for slerp
                    if np.dot(q[k], q[k - 1]) < 0: q[k] = -q[k]
                sm.append({"input": tin, "output": g.add(q.astype(np.float32), 5126, "VEC4"), "interpolation": "LINEAR"})
                ch.append({"sampler": len(sm) - 1, "target": {"node": i + 1, "path": "rotation"}})
                if s["parent"] < 0:
                    sm.append({"input": tin, "output": g.add(O[:, i].astype(np.float32), 5126, "VEC3"), "interpolation": "LINEAR"})
                    ch.append({"sampler": len(sm) - 1, "target": {"node": i + 1, "path": "translation"}})
            for k, h in enumerate(helpers):
                q = helper_local(locq[h["c"]], h["qref"])
                for j in range(1, len(q)):
                    if np.dot(q[j], q[j - 1]) < 0: q[j] = -q[j]
                sm.append({"input": tin, "output": g.add(q.astype(np.float32), 5126, "VEC4"), "interpolation": "LINEAR"})
                ch.append({"sampler": len(sm) - 1, "target": {"node": 17 + k, "path": "rotation"}})
            for k, t_ in enumerate(TOES):   # toes and collarbones, as bone_pose.hpp drives them
                q = np.array([mat_to_quat(extra_local(t_, segs, [qmat_np(Q[f_, i] / np.linalg.norm(Q[f_, i])) for i in range(16)], O[f_]))
                              for f_ in range(len(fr))])
                for j in range(1, len(q)):
                    if np.dot(q[j], q[j - 1]) < 0: q[j] = -q[j]
                sm.append({"input": tin, "output": g.add(q.astype(np.float32), 5126, "VEC4"), "interpolation": "LINEAR"})
                ch.append({"sampler": len(sm) - 1, "target": {"node": 17 + len(helpers) + k, "path": "rotation"}})
            gl["animations"].append({"name": name, "channels": ch, "samplers": sm,
                                     "extras": {"skills": A["skills"], "crashed": A["crashed"], "fps": A["fps"]}})
    gl["bufferViews"] = g.views; gl["accessors"] = g.acc
    gl["buffers"] = [{"byteLength": len(g.bin)}]
    js = json.dumps(gl, separators=(",", ":")).encode()
    js += b" " * ((4 - len(js) % 4) % 4)
    while len(g.bin) % 4: g.bin += b"\0"
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(g.bin)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack("<II", len(g.bin), 0x004E4942)); f.write(bytes(g.bin))

# ---------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("skeleton"); ap.add_argument("out")
    ap.add_argument("--anim", action="append", default=[])
    ap.add_argument("--report"); ap.add_argument("--voxel", type=float, default=0.003)
    ap.add_argument("--tris", type=int, default=60000)
    ap.add_argument("--tex", type=int, default=2048, help="body texture size (cloth and hair use half)")
    ap.add_argument("--body", choices=["makehuman", "rocketbox", "procedural"], default="rocketbox")
    a = ap.parse_args()
    meta, segs = load_skeleton(a.skeleton)
    global HELPERS_META; HELPERS_META = meta["helpers"]
    n = len(segs)
    scales = np.ones(n)
    if a.body == "makehuman":
        import fit_makehuman as fm, makehuman as mh, uvmesh
        X = mh.ATHLETE
        # 1) calibrate girths of the fitted MakeHuman mesh so volume * density = de Leva mass
        for it in range(5):
            Vf, Tf, eyes_w, Wa = fm.fit(segs, scales, muscle=mh.MUSCLE, extras=X)
            G = VoxGrid(trimesh.Trimesh(Vf, Tf, process=False), Wa, 0.006)
            mp = mesh_mass_props(G, segs)
            ratio = np.array([segs[i]["mass"] / max(mp[i]["mass"], 1e-6) for i in range(n)])
            trunk = [i for i, s in enumerate(segs) if s["name"] in ("pelvis", "abdomen", "thorax")]
            ratio[trunk] = sum(segs[i]["mass"] for i in trunk) / sum(mp[i]["mass"] for i in trunk)
            for sd in ("_l", "_r"):   # the shoulder's split between trunk and upper arm is ambiguous: fit each arm as one
                arm = [i for i, s in enumerate(segs) if s["name"] in ("upperarm" + sd, "forearm" + sd, "hand" + sd)]
                ratio[arm] = sum(segs[i]["mass"] for i in arm) / sum(mp[i]["mass"] for i in arm)
            for i, s in enumerate(segs):
                if s["name"].endswith("_l"):
                    j = [k for k, t in enumerate(segs) if t["name"] == s["name"][:-2] + "_r"][0]
                    ratio[i] = ratio[j] = 0.5 * (ratio[i] + ratio[j])
            print(f"calibration pass {it}: mass ratio target/mesh " + " ".join(f"{segs[i]['name']}={ratio[i]:.3f}" for i in range(n)), file=sys.stderr)
            scales *= ratio ** 0.5
        vis = np.array([mh.VIS_GIRTH.get(s_["name"].rsplit("_", 1)[0] if s_["name"][-2:] in ("_l", "_r") else s_["name"], 1.0) for s_ in segs])
        scales *= vis
        Vf, Tf, eyes_w, Wa, FUV, _ = fm.fit(segs, scales, muscle=mh.MUSCLE, extras=X, uv=True)
        base = trimesh.Trimesh(Vf, Tf, process=False)
        G = VoxGrid(base, Wa, a.voxel)
        h = G.h
        mp = mesh_mass_props(G, segs)
        # muscle definition for the normal map: the high-pass of the difference to a more
        # defined MakeHuman shape (more muscle, stronger athletic targets), same fit
        Vh = fm.fit(segs, scales, muscle=min(1.0, mh.MUSCLE + 0.3), extras={k_: 1.6 * v_ for k_, v_ in X.items()})[0]
        Nb = uvmesh.vertex_normals(Vf, Tf)
        d = ((Vh - Vf) * Nb).sum(1)
        hp = d - neighbours_avg(d[:, None], Tf, 40)[:, 0]
        # one Loop step (MakeHuman is made for subdivision), UVs carried per corner
        V, Fc, FUVs, Xs = uvmesh.loop_subdivide(Vf, Tf, FUV, X=hp[:, None])
        hp_s = Xs[:, 0]
        m = trimesh.Trimesh(V, Fc, process=False)
        ncomp = len(m.split(only_watertight=False)); comps = [None] * ncomp
        N = uvmesh.vertex_normals(V, Fc)
        J, W, own, w_arm0, (J_kit, W_kit) = game_weights(V, Fc, segs)
        world_eyes = [eyes_w["l"], eyes_w["r"]]
    elif a.body == "rocketbox":
        import fit_rocketbox as fr, uvmesh
        glb_src = os.path.join(os.path.dirname(__file__), "..", "assets", "rocketbox", RB["model"] + ".glb")
        # Rocketbox is a finished character: keep its own build (no mass calibration of the
        # girths, which made the MakeHuman body look like de Leva's average male); only the
        # segment lengths and joint centres come from the physics. RB["girth"] adds a little.
        scales = np.array([RB["girth"].get(s_["name"].rsplit("_", 1)[0] if s_["name"][-2:] in ("_l", "_r") else s_["name"], 1.0) for s_ in segs])
        # hand poses for the morph targets (the default fit is the relaxed hand)
        hp0 = dict(fr.HAND_POSE)
        fr.HAND_POSE.update(HAND_TARGETS["flat"]); Vflat = fr.fit(segs, scales, glb_src)[0]
        fr.HAND_POSE.update(HAND_TARGETS["fist"]); Vfist = fr.fit(segs, scales, glb_src)[0]
        fr.HAND_POSE.clear(); fr.HAND_POSE.update(hp0)
        # the face's two shapes ride in the same morph targets: no vertex is both hand and head
        rest = fr.fit(segs, scales, glb_src)[0]
        fr.FACE.update(fr.FACES["blink"]); Vflat += fr.fit(segs, scales, glb_src)[0] - rest
        fr.FACE.update(fr.FACES["effort"]); Vfist += fr.fit(segs, scales, glb_src)[0] - rest
        fr.FACE.update(fr.FACES["rest"])
        Vf, Tf, eyes_w, Wa, FUV, partf = fr.fit(segs, scales, glb_src)
        if FEMALE: Tf, FUV, partf = patch_holes(Vf, Tf, FUV, partf)
        # rounder deltoids and fuller upper arms (muscle_sculpt.py); the hand morph shapes get the same offsets
        import muscle_sculpt
        dV = muscle_sculpt.sculpt(Vf, uvmesh.vertex_normals(Vf, Tf), Wa, segs, Tf, calm=8 if FEMALE else 0) - Vf
        Vf, Vflat, Vfist = Vf + dV, Vflat + dV, Vfist + dV
        base = trimesh.Trimesh(Vf, Tf, process=False)
        G = VoxGrid(base, Wa, a.voxel)
        h = G.h
        mp = mesh_mass_props(G, segs)
        V, Fc, FUVs = Vf, Tf, FUV
        Wsub = np.c_[Wa, fr.LAST_TOE["share"], Vflat - Vf, Vfist - Vf]
        for _ in range(RB["subdiv"]):   # low-poly game mesh: smooth the silhouette for close-ups
            V, Fc, FUVs, Wsub = uvmesh.loop_subdivide(V, Fc, FUVs, X=Wsub)
            partf = np.repeat(partf, 4)
        dflat, dfist = Wsub[:, 20:23], Wsub[:, 23:26]
        toe_share = np.clip(Wsub[:, 16:18], 0, 1); clav_share = np.clip(Wsub[:, 18:20], 0, 1); Wsub = Wsub[:, :16]
        N0 = uvmesh.vertex_normals(V, Fc)
        MORPHS = []
        for nm_, d_ in (("flat", dflat), ("fist", dfist)):
            dN = uvmesh.vertex_normals(V + d_, Fc) - N0
            for sd, sg in (("l", 1), ("r", -1)):
                on = ((V[:, 1] * sg) > 0)[:, None]
                MORPHS.append(("hand_%s_%s" % (nm_, sd), d_ * on, dN * on))
        print("hand morphs: " + ", ".join(f"{n_} max {np.linalg.norm(p_, axis=1).max()*100:.1f} cm" for n_, p_, _ in MORPHS), file=sys.stderr)
        Wsub = np.clip(Wsub, 0, None); Wsub /= Wsub.sum(1, keepdims=True)
        hp_s = np.zeros(len(V))
        m = trimesh.Trimesh(V, Fc, process=False)
        ncomp = len(m.split(only_watertight=False)); comps = [None] * ncomp
        N = uvmesh.vertex_normals(V, Fc)
        if FEMALE: V, N = level_own_top(V, Fc, Wsub, segs)
        Wsub, settled = settle_shoulders(V, Wsub, segs)
        J, W, own, w_arm0, (J_kit, W_kit) = game_weights(V, Fc, segs, W0=Wsub)
        world_eyes = None
        if not OWN_TABLES:
            sg_ = {s_["name"]: s_ for s_ in segs}
            for sd in "lr":
                fr.LAST_TOE["mtp"][sd] = sg_["foot_" + sd]["o"] + sg_["foot_" + sd]["R"] @ header_table("toes")[sd][0]
                fr.LAST_TOE["sc"][sd] = sg_["thorax"]["o"] + sg_["thorax"]["R"] @ header_table("clavs")[sd][0]
        J, W = add_toes(V, J, W, segs, toe_share, fr.LAST_TOE["mtp"])
        J, W = add_clavicles(V, Fc, J, W, segs, np.clip(clav_share + settled, 0, 1), fr.LAST_TOE["sc"])
    else:
        # 1) calibrate girth scales so volume * density = de Leva mass (coarse grid, symmetric pairs averaged)
        for it in range(5):
            G = Grid(segs, scales, 0.007)
            mp = segment_mass_props(G, segs)
            ratio = np.array([segs[i]["mass"] / max(mp[i]["mass"], 1e-6) for i in range(n)])
            trunk = [i for i, s in enumerate(segs) if s["name"] in ("pelvis", "abdomen", "thorax")]
            ratio[trunk] = sum(segs[i]["mass"] for i in trunk) / sum(mp[i]["mass"] for i in trunk)  # trunk split is landmark-defined; fit it as one
            for i, s in enumerate(segs):   # mirror pairs share one scale
                if s["name"].endswith("_l"):
                    j = [k for k, t in enumerate(segs) if t["name"] == s["name"][:-2] + "_r"][0]
                    ratio[i] = ratio[j] = 0.5 * (ratio[i] + ratio[j])
            print(f"calibration pass {it}: mass ratio target/mesh " + " ".join(f"{segs[i]['name']}={ratio[i]:.3f}" for i in range(n)), file=sys.stderr)
            scales *= ratio ** 0.5
        # 2) final fine grid
        G = Grid(segs, scales, a.voxel)
        h = G.h
        mp = segment_mass_props(G, segs)
        m, ncomp = polygonise(G.tot, G.lo, h, a.tris)
        comps = [None] * ncomp
        V, Fc = m.vertices, m.faces
        N = m.vertex_normals
        J, W, own = skin_weights(V, Fc, segs, scales)
        Cl = neighbours_avg(colours(V, own, segs), Fc, 1)
        parts = [dict(name="body", V=V, N=N, F=Fc, J=J, W=W, C=Cl,
                      material={"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0.6}})]

        world_eyes = None
    if a.body == "procedural":
        Cl = neighbours_avg(colours(V, own, segs), Fc, 1)
        parts = [dict(name="body", V=V, N=N, F=Fc, J=J, W=W, C=Cl,
                      material={"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0.6}})]
    else:
        import bake, skin
        vid, Fs, UV = uvmesh.split_by_uv(Fc, FUVs)
        Ns = N[vid]
        T4 = uvmesh.tangents(V[vid], Ns, Fs, UV)
        W16 = np.zeros((len(V), 16))
        hmap = np.array(list(range(16)) + [h_["child"] for h_ in HELPERS_META] + [t_["p"] for t_ in TOES])
        for k_ in range(4):
            np.add.at(W16, (np.arange(len(V)), hmap[J[:, k_].astype(int)]), W[:, k_])
        ao, thick = vertex_ao_thickness(G, V, N)
        bk = bake.Bake(V[vid], Ns, T4, Fs, UV, a.tex)
        if a.body == "rocketbox":
            names_ = [s_["name"] for s_ in segs]
            arm_w = W16[:, [names_.index(f"{p_}_{sd}") for p_ in ("upperarm", "forearm", "hand") for sd in "lr"]].sum(1)
            leg_w = W16[:, [names_.index(f"{p_}_{sd}") for p_ in ("thigh", "shank", "foot") for sd in "lr"]].sum(1)
            hand_w = W16[:, [names_.index("hand_l"), names_.index("hand_r")]].sum(1)
            ao = ao + (np.percentile(ao, 95) - ao) * (0.7 * hand_w).reshape((-1,) + (1,) * (ao.ndim - 1))
            base_rgba, nrm, orm = rocketbox_maps(bk, ao[vid], thick[vid], a.tex, mean_curvature(V, Fc)[vid], arm_w[vid], V[vid][:, 2], (vid, Fs, UV), leg_w[vid], hand_w[vid])
        else:
            base_rgba, nrm, orm = skin.body_maps(bk, V[vid], Ns, W16[vid], segs, eyes_w, hp_s[vid], ao[vid], thick[vid], a.tex)
        print(f"body textures: {a.tex}^2, {len(bk.tri)} texels covered", file=sys.stderr)
        parts = [dict(name="body", V=V[vid], N=Ns, F=Fs, J=J[vid], W=W[vid], C=None, UV=UV, T=T4, welded=vid,
                      targets=[(n_, p_[vid], q_[vid]) for n_, p_, q_ in MORPHS] if a.body == "rocketbox" else None,
                      tex={"baseColor": bake.png_bytes(base_rgba), "normal": bake.png_bytes(bake.pack_normal(nrm)),
                           "orm": bake.png_bytes(orm)},
                      material={"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 1}})]
    # 3) clothing and hair: offset shells of the body inside each region; they copy the skin
    #    weights of the nearest body vertex so they move exactly with the skin under them
    body_mesh = trimesh.Trimesh(V, Fc, process=False)
    global ARM_WEIGHT, HEAD_WEIGHT
    arm_bones = [i for i, s_ in enumerate(segs) if s_["name"].startswith(("upperarm", "forearm", "hand"))] + \
                [16 + k for k, h_ in enumerate(HELPERS_META) if segs[h_["child"]]["name"].startswith("upperarm")]
    w_arm = w_arm0 if a.body != "procedural" else (W * np.isin(J, arm_bones)).sum(1)
    vtree = cKDTree(V)
    ARM_WEIGHT = lambda P: w_arm[vtree.query(P, k=8)[1]].mean(1)
    hd = next(i for i, s_ in enumerate(segs) if s_["name"] == "head")
    w_head = (W * (J == hd)).sum(1)
    HEAD_WEIGHT = lambda P: w_head[vtree.query(P, k=8)[1]].mean(1)
    if a.body == "rocketbox" and RB["kit"] and ARMPIT_HOLD < 1:
        J, W = armpit_hold(V, J, W, segs, kit_regions(segs)["singlet"][0])
        if any(t_["name"].startswith("clav") for t_ in TOES):
            J, W = strap_clav(V, J, W, segs)
        parts[0]["J"], parts[0]["W"] = J[parts[0]["welded"]], W[parts[0]["welded"]]
    for name, fns in kit_regions(segs).items():
        if name == "hair" and a.body == "rocketbox": continue
        if a.body == "rocketbox" and not RB["kit"]: continue   # Rocketbox heads have their hair in the head texture
        gm = garment(G, name, fns, {"singlet": 20000, "shorts": 14000, "hair": 6000}[name])
        # keep only the fabric's outer face: the cut surfaces run through the body and, once the
        # joints move, poke out of the skin as flaps (QA v4 armpit, arms overhead)
        keep = (sdf_at(G, gm.vertices) > -0.0025)[gm.faces].all(1)
        gm = trimesh.Trimesh(gm.vertices, gm.faces[keep], process=False)
        gm.remove_unreferenced_vertices()
        if name != "shorts":
            gm = max(gm.split(only_watertight=False), key=lambda c: len(c.faces))
        else:   # two legs' worth of fabric may come apart at the crotch: keep the big pieces only
            pcs = gm.split(only_watertight=False)
            gm = trimesh.util.concatenate([c for c in pcs if len(c.faces) > 0.05 * len(gm.faces)])
        gm = tidy_edges(gm)
        if name == "singlet":   # the part tucked into the shorts would show through their fabric
            inside = kit_regions(segs)["shorts"][0](gm.vertices) < -0.002
            gm = trimesh.Trimesh(gm.vertices, gm.faces[~inside[gm.faces].all(1)], process=False)
            gm.remove_unreferenced_vertices()
        Jw, Ww = J, W
        if name == "singlet" and a.body != "procedural":
            # Away from its edges the singlet holds to the torso: it takes only a quarter of the
            # skin's arm weight (rest to the thorax), ramping to the skin's full weight over the
            # last ~4 cm before the armhole so edge and skin stay together. Full arm weight made
            # the side panel stretch into a sheet with the arms overhead (QA v4, DQS).
            th_ = [s_["name"] for s_ in segs].index("thorax")
            Rb = fns[0](V)
            keep = 0.25 + 0.75 * np.clip((Rb + 0.05) / 0.04, 0, 1)
            if a.body == "rocketbox":   # skin and fabric share the weights (armpit_hold sets them)
                keep = np.ones_like(keep)
            arm = np.isin(J, arm_bones)
            Wf = W.astype(float).copy()
            moved = (Wf * arm).sum(1) * (1 - keep)
            Wf = np.where(arm, Wf * keep[:, None], Wf)
            has = (J == th_).any(1)
            slot = np.where(has, np.argmax(J == th_, 1), np.argmin(np.where(arm, 9.0, Wf), 1))
            ok = has | (~arm).any(1)                     # keep all-arm vertices as they are
            idx_ = np.nonzero(ok)[0]
            Jw = J.copy(); Wf2 = W.astype(float).copy()
            Wf2[idx_] = Wf[idx_]
            Wf2[idx_, slot[idx_]] = np.where(has[idx_], Wf[idx_, slot[idx_]], 0) + moved[idx_]
            Jw[idx_, slot[idx_]] = th_
            Ww = (Wf2 / Wf2.sum(1, keepdims=True)).astype(np.float32)
        Jg, Wg = transfer_weights(body_mesh, Jw, Ww, gm.vertices,
                                  remap={i: 16 + k for k, h in enumerate(HELPERS_META) for i in [h["child"]]
                                         if segs[h["child"]]["name"].startswith("upperarm")} if name == "singlet" and a.body == "procedural" else None)
        if name == "singlet" and a.body == "rocketbox" and SINGLET_SMOOTH > 0:
            Jg, Wg = smooth_weights(gm.vertices, gm.faces, Jg, Wg, SINGLET_SMOOTH)
        if name == "shorts" and a.body == "rocketbox" and SEAT_HOLD > 0:
            # QA v7/v9: the seat ballooned in the crouch and tuck: the fabric over the buttocks
            # followed the thighs round. Stretch fabric there stays more with the pelvis.
            names_ = [s_["name"] for s_ in segs]; pv = names_.index("pelvis"); Wg = Wg.astype(float).copy()
            P_ = gm.vertices
            for sd in "lr":
                th_ = names_.index("thigh_" + sd); hip = segs[th_]["o"]
                hp_ = 16 + next(k_ for k_, h in enumerate(HELPERS_META) if h["child"] == th_)
                f = SEAT_HOLD * np.clip((hip[0] - 0.02 - P_[:, 0]) / 0.05, 0, 1) * np.clip((P_[:, 2] - (hip[2] - 0.12)) / 0.06, 0, 1) \
                    * ((P_[:, 1] * hip[1]) > 0) \
                    * np.clip((KIT["shorts"]["waist_z"] - 0.05 - P_[:, 2]) / 0.03, 0, 1)   # the waistband stays with the skin
                leg = np.isin(Jg, [th_, hp_])
                mv = (Wg * leg).sum(1) * f
                Wg[leg] *= np.repeat(1 - f[:, None], 4, 1)[leg]
                has = Jg == pv
                for v in np.nonzero(mv > 1e-4)[0]:
                    if has[v].any(): Wg[v, has[v].argmax()] += mv[v]
                    else:
                        k_ = int(np.argmin(Wg[v])); lost = Wg[v, k_]; Jg[v, k_] = pv; Wg[v, k_] = mv[v] + lost
            Wg = (Wg / Wg.sum(1, keepdims=True)).astype(np.float32)
        k = KIT[name]
        if a.body != "procedural":
            import cloth
            Vg, Ng = gm.vertices, uvmesh.vertex_normals(gm.vertices, gm.faces)
            # AO looks outward from the body: where the shell's normal runs against the body's
            # distance gradient (thin pockets of the polygonised shell) use the gradient side
            sgn = np.sign(sdf_at(G, Vg + 0.004 * Ng) - sdf_at(G, Vg - 0.004 * Ng))
            aog, _ = vertex_ao_thickness(G, Vg, Ng * np.where(sgn < 0, -1.0, 1.0)[:, None])
            aog = np.maximum(aog, 0.45 if name == "shorts" else 0.8)   # deep AO on the singlet read as printed muscles (QA v7)
            extra = {"zt": segs[[s_["name"] for s_ in segs].index("head")]["o"][2], "waist_z": KIT["shorts"]["waist_z"],
                     "band": KIT["shorts"]["band"], "head": next(s_ for s_ in segs if s_["name"] == "head"), "ao": aog}
            cb = cloth.bake_part(name, Vg, Ng, gm.faces, a.tex // 2, fns[0], extra)
            vm = cb["vmap"]
            if len(cb["F"]) != len(gm.faces) or len(np.unique(vm)) != len(gm.vertices):
                print(f"warning: {name} atlas kept {len(cb['F'])} of {len(gm.faces)} faces, {len(np.unique(vm))} of {len(gm.vertices)} vertices", file=sys.stderr)
            print(f"{name} welded boundary edges: {int((np.unique(np.sort(np.vstack([gm.faces[:, [0, 1]], gm.faces[:, [1, 2]], gm.faces[:, [2, 0]]]), 1), axis=0, return_counts=True)[1] == 1).sum())}", file=sys.stderr)
            mat = {"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 1},
                   "doubleSided": True}
            if name == "hair":
                mat.update(alphaMode="MASK", alphaCutoff=0.5)
            parts.append(dict(name=name, V=Vg[vm], N=Ng[vm], F=cb["F"], J=Jg[vm], W=Wg[vm], C=None, UV=cb["UV"], T=cb["T"],
                              tex=cb["tex"], material=mat))
        else:
            parts.append(dict(name=name, V=gm.vertices, N=gm.vertex_normals, F=gm.faces, J=Jg, W=Wg, C=None,
                              material={"pbrMetallicRoughness": {"baseColorFactor": list(srgb_to_linear(k["colour"])) + [1],
                                                                 "metallicFactor": 0, "roughnessFactor": k["roughness"]},
                                        "doubleSided": True}))
        print(f"{name}: {len(gm.faces)} triangles", file=sys.stderr)
    # skin fully under the singlet or shorts is removed (it could only poke through the fabric);
    # it is kept in the file, unused by the mesh, for the volume check
    regs = kit_regions(segs)
    covered = np.zeros(len(V), bool)
    for nm in (("singlet", "shorts") if (a.body != "rocketbox" or RB["kit"]) else ()):
        covered |= regs[nm][0](V) < (-0.02 if (nm == "shorts" and a.body == "rocketbox") else
                                     SINGLET_HIDE if a.body == "rocketbox" else -0.004)
    hide = covered[Fc].sum(1) >= (1 if a.body == "rocketbox" else 2)   # also the edge rows: they only stretch into strips under the strap edges
    Fb = parts[0]["F"]          # same face order as Fc (split at UV seams for the textured body)
    parts[0]["F"], parts[0]["F_hidden"] = Fb[~hide], Fb[hide]
    print(f"body: {hide.sum()} of {len(Fc)} triangles hidden under the kit", file=sys.stderr)
    eyes, ec = eye_meshes(segs, world_eyes)
    head = next(i for i, s in enumerate(segs) if s["name"] == "head")
    head_seg = segs[head]
    Je = np.zeros((len(eyes.vertices), 4), np.uint8); Je[:, 0] = head
    We = np.zeros((len(eyes.vertices), 4), np.float32); We[:, 0] = 1
    if a.body == "makehuman":
        import bake
        from PIL import Image
        # iris: MakeHuman's brown eye texture (CC0, assets/makehuman/brown_eye.png), one eye cropped.
        # Map: angle from the gaze axis -> radius in the image (iris edge at 0.52 rad, ~12 mm iris)
        src = Image.open(os.path.join(os.path.dirname(__file__), "..", "assets", "makehuman", "brown_eye.png")).convert("RGB")
        cx, cy, R = 720, 305, 285
        img = src.crop((cx - R, cy - R, cx + R, cy + R)).resize((512, 512), Image.LANCZOS)
        a_ = np.asarray(img).astype(float) / 255
        lum = a_.mean(2, keepdims=True)
        iris = np.clip((a_[..., 0:1] - a_[..., 2:3]) * 3, 0, 1)        # the red-brown iris -> darker hazel brown
        a_ = a_ * (1 - iris) + iris * lum * np.array([1.25, 0.95, 0.62]) * 0.9
        img = Image.fromarray(np.clip(a_ * 255, 0, 255).astype(np.uint8))
        Vl = (eyes.vertices - head_seg["o"]) @ head_seg["R"]
        uvs, tans = np.zeros((len(Vl), 2)), np.zeros((len(Vl), 4))
        nE = len(Vl) // 2
        for k_, (c_, r_) in enumerate([((cw - head_seg["o"]) @ head_seg["R"], rr) for cw, rr in world_eyes]):
            sl = slice(k_ * nE, (k_ + 1) * nE)
            d_ = (Vl[sl] - c_) / r_
            al = np.arccos(np.clip(d_[:, 0], -1, 1)); ph = np.arctan2(d_[:, 2], d_[:, 1])
            rr_ = np.minimum(al / 0.52 * (117 / R), 1.0) * 0.5
            uvs[sl] = np.c_[0.5 + rr_ * np.cos(ph), 0.5 - rr_ * np.sin(ph)]
        tans = uvmesh.tangents(eyes.vertices, eyes.vertex_normals, eyes.faces, uvs)
        flat = np.full((4, 4, 3), [128, 128, 255], np.uint8)
        ormi = np.zeros((4, 4, 3)); ormi[..., 0] = 1; ormi[..., 1] = 0.08
        parts.append(dict(name="eyes", V=eyes.vertices, N=eyes.vertex_normals, F=eyes.faces, J=Je, W=We, C=None, UV=uvs, T=tans,
                          tex={"baseColor": bake.png_bytes(np.dstack([np.asarray(img), np.full((512, 512), 255, np.uint8)])),
                               "normal": bake.png_bytes(flat), "orm": bake.png_bytes(ormi)},
                          material={"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 1}}))
    else:
        parts.append(dict(name="eyes", V=eyes.vertices, N=eyes.vertex_normals, F=eyes.faces, J=Je, W=We, C=ec,
                          material={"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0.15}}))
    if a.body == "rocketbox":   # eyes are part of the Rocketbox head mesh
        parts = [p_ for p_ in parts if p_["name"] != "eyes"]
    anims = {}
    for spec in a.anim:
        name, p = spec.split("=", 1); anims[name] = json.load(open(p))
    report = {"voxel_m": h, "triangles": int(len(Fc)), "vertices": int(len(V)), "components_before_cleanup": len(comps),
              "watertight": bool(m.is_watertight), "mesh_volume_L": float(m.volume * 1000),
              "girth_scale": {segs[i]["name"]: float(scales[i]) for i in range(n)}, "segments": []}
    # whole-body checks from the voxel model
    Mtot = sum(r["mass"] for r in mp)
    com = sum(r["mass"] * r["com_world"] for r in mp) / Mtot
    Mphys = sum(s["mass"] for s in segs)
    comp = sum(s["mass"] * (s["o"] + s["R"] @ s["com"]) for s in segs) / Mphys
    def body_inertia(use_mesh):
        I = np.zeros((3, 3))
        c = com if use_mesh else comp
        for i, s in enumerate(segs):
            if use_mesh:
                P = mp[i]["P"] - c; w = mp[i]["rho"] * h ** 3 * mp[i].get("w", np.ones(len(P)))
                I += np.eye(3) * (w * (P ** 2).sum(1)).sum() - (P * w[:, None]).T @ P
            else:
                r = s["o"] + s["R"] @ s["com"] - c
                I += s["R"] @ np.diag(s["inertia"]) @ s["R"].T + s["mass"] * (np.eye(3) * (r @ r) - np.outer(r, r))
        return np.diag(I)
    report["whole_body"] = {"mass_mesh": float(Mtot), "mass_physics": float(Mphys),
                            "com_mesh": com.tolist(), "com_physics": comp.tolist(),
                            "inertia_mesh_xyz": body_inertia(True).tolist(), "inertia_physics_xyz": body_inertia(False).tolist()}
    for i, s in enumerate(segs):
        L = np.linalg.norm(s["distal"]) or 1
        report["segments"].append({"name": s["name"], "mass_physics": s["mass"], "mass_mesh": mp[i]["mass"],
                                   "com_physics_local": s["com"].tolist(), "com_mesh_local": mp[i]["com_local"].tolist(), "length": L,
                                   "inertia_physics": s["inertia"].tolist(), "inertia_mesh": mp[i]["I"].tolist()})
    extras = {"physics": "16-segment de Leva body, see tumbling/code; bone i == tumble::Seg i",
              "bind_pose": "tumble_figure::bindPose() (A-pose), physics frame z-up converted to glTF y-up by root node",
              "girth_scale": report["girth_scale"]}
    write_glb(a.out, parts, segs, anims, extras, meta)
    if a.report: json.dump(report, open(a.report, "w"), indent=1)
    print(json.dumps({k: report[k] for k in ("triangles", "vertices", "components_before_cleanup", "watertight", "mesh_volume_L")}), file=sys.stderr)

if __name__ == "__main__":
    main()
