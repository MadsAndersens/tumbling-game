"""Fit a Microsoft Rocketbox avatar (MIT licence, github.com/microsoft/Microsoft-Rocketbox)
to the physics skeleton's bind pose.

The avatar comes as FBX; convert it once with assimp to glb
(`assimp export Sports_Male_01.fbx sports_male_01.glb -fglb2`, done by tools/get_rocketbox.sh).
Rocketbox meshes are skinned to a 3ds Max Biped (80 bones). Each Biped bone is
assigned to one physics segment; the artist's skin weights, summed per segment,
attach each vertex to the segments, and every segment's affine map (MakeHuman
fit, fit_makehuman.py) takes the mesh from the Biped frames onto the physics
bind frames. Head and body are separate meshes in the source with separate
2048 textures; they are welded at the neck and their UVs packed side by side
into one 4096 x 2048 atlas (body left, head right).
"""
import os, json, struct
import numpy as np
import fit_makehuman as fm

RAW_TO_PHYS = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1.0]]) * 0.01   # Biped raw (z-up, cm, -y forward) -> physics m

def _seg_of(bone):
    b = bone.replace("Bip01 ", "")
    side = "_l" if b.startswith("L ") else "_r" if b.startswith("R ") else ""
    b2 = b[2:] if side else b
    if b2.startswith(("UpperArm",)): return "upperarm" + side
    if b2.startswith("Forearm"): return "forearm" + side
    if b2.startswith(("Hand", "Finger")): return "hand" + side
    if b2.startswith("Thigh"): return "thigh" + side
    if b2.startswith("Calf"): return "shank" + side
    if b2.startswith(("Foot", "Toe")): return "foot" + side
    if b2.startswith("Clavicle"): return "thorax"
    if b in ("Pelvis", "Bip01"): return "pelvis"
    if b == "Spine": return "abdomen"
    if b == "Spine1": return "abdomen"
    if b == "Spine2": return "thorax"
    return "head"   # Neck, Head, face and eye bones


def load(glb):
    b = open(glb, "rb").read()
    jl = struct.unpack("<I", b[12:16])[0]
    gl = json.loads(b[20:20 + jl]); bin_ = b[20 + jl + 8:]
    def acc(i):
        a = gl["accessors"][i]; v = gl["bufferViews"][a["bufferView"]]
        dt = {5126: np.float32, 5125: np.uint32, 5121: np.uint8, 5123: np.uint16}[a["componentType"]]
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        return np.frombuffer(bin_, dt, a["count"] * n, v["byteOffset"] + a.get("byteOffset", 0)).reshape(a["count"], n)
    sk = gl["skins"][0]
    names = [gl["nodes"][j]["name"] for j in sk["joints"]]
    IBM = acc(sk["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)
    Bw = np.linalg.inv(IBM)
    joints = {n: Bw[i][:3, 3] @ RAW_TO_PHYS.T for i, n in enumerate(names)}
    prims = []
    for p, m in zip(gl["meshes"][0]["primitives"], gl["materials"]):
        P = acc(p["attributes"]["POSITION"]).astype(float) @ RAW_TO_PHYS.T
        UV = acc(p["attributes"]["TEXCOORD_0"]).astype(float)
        Jn = acc(p["attributes"]["JOINTS_0"]).astype(int); Wt = acc(p["attributes"]["WEIGHTS_0"]).astype(float)
        F = acc(p["indices"]).reshape(-1, 3).astype(int)
        prims.append(dict(name=m["name"], P=P, UV=UV, J=Jn, W=Wt, F=F))
    return names, joints, prims


# Relaxed hand (QA v7: the avatar's open, splayed hands look like claws in motion). Curl per
# finger joint (knuckle, middle, end), degrees, and how much of the spread to take out.
HAND_POSE = {"curl": (14, 30, 18), "thumb_curl": (0, 12, 12), "close": 0.5}

def _axis_rot(axis, deg):
    a = axis / np.linalg.norm(axis); t = np.radians(deg)
    K = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]])
    return np.eye(3) + np.sin(t) * K + (1 - np.cos(t)) * K @ K

def pose_fingers(prims, names, joints):
    """Pose the Biped finger bones (linear blend with the artist weights) into a relaxed hand."""
    T = {}   # bone name -> (R, t): x -> R x + t
    for S in "LR":
        jn = lambda b: joints[f"Bip01 {S} {b}"]
        fdir = jn("Finger22") - jn("Finger2"); fdir /= np.linalg.norm(fdir)
        lat = jn("Finger4") - jn("Finger1"); lat -= (lat @ fdir) * fdir; lat /= np.linalg.norm(lat)
        pn = np.cross(fdir, lat)
        if (jn("Finger02") - jn("Finger1")) @ pn < 0: pn = -pn       # palm side: where the thumb sits
        for f in "01234":
            chain = [f"Finger{f}", f"Finger{f}1", f"Finger{f}2"]
            d = jn(chain[2]) - jn(chain[0]); d /= np.linalg.norm(d)
            R = np.eye(3); t = np.zeros(3)
            if f != "0":   # take out part of the spread: turn the finger about the palm normal towards fdir
                dp = d - (d @ pn) * pn; dp /= np.linalg.norm(dp)
                ang = np.degrees(np.arctan2(np.cross(dp, fdir) @ pn, dp @ fdir)) * HAND_POSE["close"]
                Rs = _axis_rot(pn, ang); o = jn(chain[0]); R, t = Rs, o - Rs @ o
                d = Rs @ d
            curls = HAND_POSE["thumb_curl"] if f == "0" else HAND_POSE["curl"]
            for b, deg in zip(chain, curls):
                o = R @ jn(b) + t                       # the joint where it is now
                ax = np.cross(R @ d, pn) if f != "0" else np.cross(R @ d, fdir)
                Rc = _axis_rot(ax, deg)
                R, t = Rc @ R, Rc @ (t - o) + o
                T[f"Bip01 {S} {b}"] = (R.copy(), t.copy())
    for p in prims:
        P = p["P"]; out = np.zeros_like(P)
        for k in range(4):
            Rk = np.stack([T.get(names[j], (np.eye(3), np.zeros(3)))[0] for j in p["J"][:, k]])
            tk = np.stack([T.get(names[j], (np.eye(3), np.zeros(3)))[1] for j in p["J"][:, k]])
            out += p["W"][:, k:k + 1] * (np.einsum("nij,nj->ni", Rk, P) + tk)
        p["P"] = out / np.maximum(p["W"].sum(1, keepdims=True), 1e-9)
    return prims

# The face, in degrees about the axis from ear to ear unless said otherwise. The avatars stare wide-eyed with the
# lips apart; "rest" lets the upper lids down a little and closes the mouth. "blink" and "effort" become morph
# targets (make_figure.py): effort is the strained face of a jump, eyes narrowed, brows drawn down, jaw set.
FACES = {
    "rest": {"lid_top": 7, "lid_bottom": 2, "jaw": -2.0, "corner": (0.0, 0.0008), "brow": 0.0},
    "blink": {"lid_top": 34, "lid_bottom": 5, "jaw": -2.0, "corner": (0.0, 0.0008), "brow": -0.0005},
    "effort": {"lid_top": 14, "lid_bottom": 8, "jaw": -1.0, "corner": (0.003, -0.001), "brow": -0.0045},
}
FACE = dict(FACES["rest"])

def pose_face(prims, names, joints):
    """Moves the lids, jaw, corners of the mouth and brows with the avatar's own face bones (linear blend)."""
    y = np.array([0, 1.0, 0]); T = {}
    def turn(bone, about, deg):
        if bone in joints and about in joints:
            R = _axis_rot(y, deg); o = joints[about]; T[bone] = (R, o - R @ o)          # + = front goes down
    for S in "LR":
        turn(f"Bip01 {S}EyeBlinkTop", f"Bip01 {S}Eye", FACE["lid_top"])
        turn(f"Bip01 {S}EyeBlinkBottom", f"Bip01 {S}Eye", -FACE["lid_bottom"])
        sg = 1 if S == "L" else -1; out, up = FACE["corner"]
        T[f"Bip01 {S}MouthCorner"] = (np.eye(3), np.array([-0.3 * out, sg * out, up]))
        T[f"Bip01 {S}InnerEyebrow"] = (np.eye(3), np.array([0, 0.4 * sg * FACE["brow"], FACE["brow"]]))
        T[f"Bip01 {S}OuterEyebrow"] = (np.eye(3), np.array([0, 0, 0.5 * FACE["brow"]]))
    T["Bip01 MMiddleEyebrow"] = (np.eye(3), np.array([0, 0, FACE["brow"]]))
    for b in ("MJaw", "MBottomLip", "LMouthBottom", "RMouthBottom", "MTongue"):
        turn("Bip01 " + b, "Bip01 MJaw", FACE["jaw"])
    for p in prims:
        if "body" in p["name"]: continue
        P = p["P"]; out = np.zeros_like(P); one = (np.eye(3), np.zeros(3))
        for k in range(4):
            Rk = np.stack([T.get(names[j], one)[0] for j in p["J"][:, k]]); tk = np.stack([T.get(names[j], one)[1] for j in p["J"][:, k]])
            out += p["W"][:, k:k + 1] * (np.einsum("nij,nj->ni", Rk, P) + tk)
        p["P"] = out / np.maximum(p["W"].sum(1, keepdims=True), 1e-9)
    return prims

# parts of an avatar's own clothes that lie on the skin as loose strips: (primitive, uv box) of the faces left out
DROP = {"sports_female_01": [("body", (0.30, 0.785, 0.70, 0.826))]}

def drop_strips(prims, model):
    for name, (u0, v0, u1, v1) in DROP.get(model, []):
        for p in prims:
            if name not in p["name"]: continue
            c = p["UV"][p["F"]].mean(1)
            on = (c[:, 0] > u0) & (c[:, 0] < u1) & (c[:, 1] > v0) & (c[:, 1] < v1)
            p["F"] = p["F"][~on]
            print(f"{model}: {int(on.sum())} faces of the avatar's own straps left out", flush=True)
            keep, F = np.unique(p["F"], return_inverse=True)
            p["F"] = F.reshape(-1, 3)
            for k in ("P", "UV", "J", "W"): p[k] = p[k][keep]
    return athletic_chest(zip_slits(prims) if model in DROP else prims, model)

# An athlete's chest under a tight leotard: (z from, z to, half width, share of the relief taken out), source metres
CHEST = {"sports_female_01": (1.13, 1.34, 0.17, 0.55)}

def athletic_chest(prims, model):
    if model not in CHEST: return prims
    lo, hi, half, share = CHEST[model]
    from scipy import sparse
    for p in prims:
        if "body" not in p["name"]: continue
        P = p["P"]; key = np.round(P / 1e-5).astype(np.int64)
        _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True); inv = inv.ravel()
        X = P[first]; F = inv[p["F"]]
        up = np.clip(np.minimum(X[:, 2] - lo, hi - X[:, 2]) / 0.05, 0, 1); side = np.clip((half - np.abs(X[:, 1])) / 0.05, 0, 1)
        w = up * side * np.clip(X[:, 0] / 0.03, 0, 1); w = w * w * (3 - 2 * w)
        E = np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]); n = len(X)
        A = sparse.coo_matrix((np.ones(2 * len(E)), (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), shape=(n, n)).tocsr(); A.data[:] = 1
        M = sparse.diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A
        Y = X.copy()
        for _ in range(60): Y += w[:, None] * 0.5 * (M @ Y - Y)
        X = X + share * (Y - X)
        p["P"] = X[inv]
    return prims

def zip_slits(prims, reach=0.010, below=1.55):
    """The strips were sewn into slits in the skin: draw the two lips of each slit together (weld() then joins them)."""
    from scipy.spatial import cKDTree
    P = np.vstack([p["P"] for p in prims]); off = np.cumsum([0] + [len(p["P"]) for p in prims])
    F = np.vstack([p["F"] + o for p, o in zip(prims, off)])
    key = np.round(P / 1e-5).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True); inv = inv.ravel()
    E = np.sort(np.vstack([inv[F[:, [0, 1]]], inv[F[:, [1, 2]]], inv[F[:, [2, 0]]]]), 1)
    u, c = np.unique(E, axis=0, return_counts=True)
    edge = u[c == 1]; edge = edge[P[first][edge][:, :, 2].max(1) < below]          # (not the eye sockets)
    joined = {tuple(e) for e in u.tolist()}
    b = np.unique(edge); X = P[first].copy(); tree = cKDTree(X[b])
    group = {int(v): int(v) for v in b}
    def root(v):
        while group[v] != v: v = group[v]
        return v
    for i, v in enumerate(b):                                                      # its nearest neighbour on the other lip
        near = sorted((np.linalg.norm(X[b[j]] - X[v]), int(b[j])) for j in tree.query_ball_point(X[v], reach) if j != i)
        near = [w for _, w in near if tuple(sorted((int(v), w))) not in joined]
        if near: group[root(int(v))] = root(near[0])
    sets = {}
    for v in b: sets.setdefault(root(int(v)), []).append(int(v))
    for m in sets.values(): X[m] = X[m].mean(0)
    X = X[inv]
    for p, o in zip(prims, off): p["P"] = X[o:o + len(p["P"])]
    print(f"slits: {len(b)} edge vertices drawn into {len(sets)}", flush=True)
    return prims

def weld(prims, atlas_u):
    """One welded vertex set across primitives (position match), faces with per-corner atlas UVs."""
    P = np.vstack([p["P"] for p in prims])
    key = np.round(np.vstack([p.get("P0", p["P"]) for p in prims]) / 1e-5).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    inv = inv.ravel()
    off = np.cumsum([0] + [len(p["P"]) for p in prims])
    F, FUV, part = [], [], []
    for k, p in enumerate(prims):
        F.append(inv[p["F"] + off[k]])
        u0, du = atlas_u[k]
        uv = p["UV"].copy(); uv[:, 0] = u0 + du * uv[:, 0]
        FUV.append(uv[p["F"]]); part.append(np.full(len(p["F"]), k))
    for k, f in enumerate(F):                                    # (faces that zip_slits closed up)
        ok = (f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 2] != f[:, 0])
        F[k], FUV[k], part[k] = f[ok], FUV[k][ok], part[k][ok]
    return P[first], np.vstack(F), np.vstack(FUV), np.concatenate(part), first


def _rot(a, b):
    """Rotation matrix taking unit vector a onto unit vector b."""
    v = np.cross(a, b); c = float(a @ b)
    K = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + K + K @ K / (1 + c)

TAGS = {"sports_male_01": "m021", "sports_male_02": "m301", "sports_male_03": "m300", "sports_male_04": "m026", "sports_female_01": "f021"}
EYE_LOOK = np.array([1.0, 0.0, -0.09])   # straight ahead, a touch down (physics bind: facing +x, z up)

def aim_eyes(V, F, FUV, glb):
    """The avatar's eyeballs are posed glancing sideways (QA v7: a side-eye stare). Turn each
    eyeball about its centre so its pupil (darkest texels) looks where the head faces."""
    import os, trimesh
    from PIL import Image
    tex = np.asarray(Image.open(os.path.join(os.path.dirname(glb), os.path.basename(glb)[:-4],
                                             TAGS[os.path.basename(glb)[:-4]] + "_head_color.png")).convert("L"), float) / 255
    m = trimesh.Trimesh(V, F, process=False)
    lab = trimesh.graph.connected_component_labels(m.face_adjacency, node_count=len(F))
    V = V.copy(); look = EYE_LOOK / np.linalg.norm(EYE_LOOK)
    for c in np.unique(lab):
        fi = np.where(lab == c)[0]
        if len(fi) > 1000: continue          # the body
        uv = FUV[fi].reshape(-1, 2)         # atlas: head in the right half
        hu = np.c_[(uv[:, 0] - 0.5) * 2, uv[:, 1]]
        h, w = tex.shape
        # the pupil: dark pixels near the middle of the eye's texture island (its rim is dark too)
        lo_, hi_ = hu.min(0), hu.max(0); mid = (lo_ + hi_) / 2; half = (hi_ - lo_) * 0.3
        x0, x1 = int((mid[0] - half[0]) * w), int((mid[0] + half[0]) * w)
        y0, y1 = int((mid[1] - half[1]) * h), int((mid[1] + half[1]) * h)
        win = tex[y0:y1, x0:x1]; ys, xs = np.where(win < np.quantile(win, 0.03))
        puv = np.array([(xs.mean() + x0) / w, (ys.mean() + y0) / h])
        vi = F[fi].reshape(-1)
        ctr = V[np.unique(vi)].mean(0)
        near = np.argsort(np.linalg.norm(hu - puv, axis=1))[:3]
        d = V[vi[near]].mean(0) - ctr; d /= np.linalg.norm(d)
        lk = look - np.array([0, ctr[1] / 3.0, 0]); lk /= np.linalg.norm(lk)   # both eyes on a point ~3 m ahead
        R = _rot(d, lk)
        ids = np.unique(vi); V[ids] = (V[ids] - ctr) @ R.T + ctr
        print(f"eye at {np.round(ctr, 3)}: pupil turned {np.degrees(np.arccos(np.clip(d @ look, -1, 1))):.1f} deg", flush=True)
    return V

def _bind_turn(Bm, Bp, n):
    """Rotation that takes a segment from the avatar's pose to the physics bind pose."""
    return fm.frame(*Bp[n][1:3]) @ fm.frame(*Bm[n][1:3]).T

def pronate(X, axis, length, R_arm, R_hand):
    """Turn the forearm about its own axis, none at the elbow, all of it at the wrist, so that its lower end
    meets the hand. The avatars stand with the palms down and the physics bind has the thumbs forward: the hand
    turns 111 deg (man) or 121 deg (woman) against the forearm. Blended across the wrist alone, that wrung it thin."""
    D = R_arm.T @ R_hand
    w = np.array([D[2, 1] - D[1, 2], D[0, 2] - D[2, 0], D[1, 0] - D[0, 1]]) @ axis
    t = 2 * np.arctan2(w, 1 + np.trace(D))                     # the part of the turn about the axis
    t = t * np.clip(X @ axis / length, 0, 1)[:, None]
    along = (X @ axis)[:, None] * axis
    return along + (X - along) * np.cos(t) + np.cross(axis, X) * np.sin(t)

def upright(glb, joints):
    """How far forward (m) the trunk and head go at source height z. The women of the library stand leaning back: their
    shoulder joints are 6 cm behind the hips, where the physics has them straight above. Left as it was, the arms
    hung that far in front of the ribcage and the shoulder blades. The men's 2.5 cm are left alone."""
    hip = joints["Bip01 L Thigh"]; sh = joints["Bip01 L UpperArm"]
    name = os.path.basename(glb)
    lean = hip[0] - sh[0] if "female" in name or name.startswith("woman") else 0.0
    def shift(z):
        t = np.clip((z - hip[2] - 0.17) / (sh[2] - hip[2] - 0.17), 0, 1)       # from the waist up, as the spine bends
        return lean * t * t * (3 - 2 * t)
    return shift

def fit(segs, girth, glb, atlas_u=((0.0, 0.5), (0.5, 0.5)), order=("body", "head")):
    """Returns V (physics bind pose), tris, eye centres (l, r: (centre, radius)), segment weights W (n,16),
    per-corner atlas UVs FUV, face part index (0 body, 1 head)."""
    names, joints, prims = load(glb)
    prims = drop_strips(prims, os.path.basename(glb)[:-4])
    prims = sorted(prims, key=lambda p: [o in p["name"] for o in order].index(True) if any(o in p["name"] for o in order) else 9)
    for p in prims: p["P0"] = p["P"].copy()   # weld on the unposed positions: same vertex order for any hand pose
    prims = pose_face(pose_fingers(prims, names, joints), names, joints)
    V, F, FUV, part, first = weld(prims, atlas_u)
    seg_names = [s["name"] for s in segs]
    # artist weights summed per physics segment
    Wsrc = np.zeros((sum(len(p["P"]) for p in prims), len(seg_names)))
    off = 0
    for p in prims:
        for k in range(4):
            seg = np.array([seg_names.index(_seg_of(names[j])) for j in p["J"][:, k]])
            np.add.at(Wsrc, (off + np.arange(len(p["P"])), seg), p["W"][:, k])
        off += len(p["P"])
    W = Wsrc[first]; W /= W.sum(1, keepdims=True)
    # toe share of each vertex (Biped Toe0 bones), for the visual-only toe bones
    # and collarbone share (Biped Clavicle bones), for the visual-only collarbones
    Tsrc = np.zeros((len(Wsrc), 4)); off = 0
    for p in prims:
        for k in range(4):
            for c, S in enumerate("LR"):
                is_toe = np.array([names[j].startswith(f"Bip01 {S} Toe") for j in p["J"][:, k]])
                is_cl = np.array([names[j] == f"Bip01 {S} Clavicle" for j in p["J"][:, k]])
                Tsrc[off + np.arange(len(p["P"])), c] += p["W"][:, k] * is_toe
                Tsrc[off + np.arange(len(p["P"])), 2 + c] += p["W"][:, k] * is_cl
        off += len(p["P"])
    TOE = Tsrc[first]
    # Biped joints in MakeHuman's names, so fit_makehuman's frames apply
    J = {}
    for s, S in (("l", "L"), ("r", "R")):
        J[f"{s}-shoulder"] = joints[f"Bip01 {S} UpperArm"]; J[f"{s}-elbow"] = joints[f"Bip01 {S} Forearm"]
        J[f"{s}-hand"] = joints[f"Bip01 {S} Hand"]; J[f"{s}-finger-3-4"] = joints[f"Bip01 {S} Finger22"]
        J[f"{s}-finger-1-3"] = joints[f"Bip01 {S} Finger02"]
        J[f"{s}-upper-leg"] = joints[f"Bip01 {S} Thigh"]; J[f"{s}-knee"] = joints[f"Bip01 {S} Calf"]
        J[f"{s}-ankle"] = joints[f"Bip01 {S} Foot"]
        fi = seg_names.index("foot_" + s)
        fv = V[W[:, fi] > 0.5]
        J[f"{s}-foot-2"] = fv[np.argmax(fv[:, 0])]                  # toe tip
    Bm = fm.mh_bones(J, V[:, 2].max())
    # hands: Finger22 is the middle finger's last joint; mh_bones lengthens by 1.08 as for MakeHuman
    Bp = fm.phys_bones(segs)
    out = np.zeros_like(V); maps = {}
    shift = upright(glb, joints); fwd = np.array([1.0, 0, 0])
    for i, n in enumerate(seg_names):
        om, am, sm, Lm = Bm[n]; op, ap, spp, Lp = Bp[n]
        Fm, Fp = fm.frame(am, sm), fm.frame(ap, spp)
        M = Fp @ np.diag([Lp / Lm, girth[i], girth[i]]) @ Fm.T
        maps[n] = (M, om, op)
        X = V - om
        if n in fm.TRUNK: X = X + shift(V[:, 2])[:, None] * fwd
        if n.startswith("forearm"):
            X = pronate(X, am, Lm, Fp @ Fm.T, _bind_turn(Bm, Bp, "hand" + n[7:]))
        out += W[:, i:i + 1] * (X @ M.T + op)
    out = aim_eyes(out, F, FUV, glb)
    global LAST_TOE
    LAST_TOE = {"share": TOE, "mtp": {}, "sc": {}}
    M, om, op = maps["thorax"]
    for s, S in (("l", "L"), ("r", "R")):
        c = joints[f"Bip01 {S} Clavicle"].copy(); c[1] *= 0.5   # Biped's clavicle starts off the midline; the SC joint is ~3.5 cm out
        LAST_TOE["sc"][s] = M @ (c + shift(c[2]) * fwd - om) + op
    for c, (s, S) in enumerate((("l", "L"), ("r", "R"))):
        M, om, op = maps["foot_" + s]
        LAST_TOE["mtp"][s] = M @ (joints[f"Bip01 {S} Toe0"] - om) + op
    eyes = {}
    for s, S in (("l", "L"), ("r", "R")):
        M, om, op = maps["head"]
        c = joints[f"Bip01 {S}Eye"]
        eyes[s] = (M @ (c + shift(c[2]) * fwd - om) + op, 0.012)
    return out, F, eyes, W, FUV, part
