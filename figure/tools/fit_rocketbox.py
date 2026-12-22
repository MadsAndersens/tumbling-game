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


def weld(prims, atlas_u):
    """One welded vertex set across primitives (position match), faces with per-corner atlas UVs."""
    P = np.vstack([p["P"] for p in prims])
    key = np.round(P / 1e-5).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    inv = inv.ravel()
    off = np.cumsum([0] + [len(p["P"]) for p in prims])
    F, FUV, part = [], [], []
    for k, p in enumerate(prims):
        F.append(inv[p["F"] + off[k]])
        u0, du = atlas_u[k]
        uv = p["UV"].copy(); uv[:, 0] = u0 + du * uv[:, 0]
        FUV.append(uv[p["F"]]); part.append(np.full(len(p["F"]), k))
    return P[first], np.vstack(F), np.vstack(FUV), np.concatenate(part), first


def fit(segs, girth, glb, atlas_u=((0.0, 0.5), (0.5, 0.5)), order=("body", "head")):
    """Returns V (physics bind pose), tris, eye centres (l, r: (centre, radius)), segment weights W (n,16),
    per-corner atlas UVs FUV, face part index (0 body, 1 head)."""
    names, joints, prims = load(glb)
    prims = sorted(prims, key=lambda p: [o in p["name"] for o in order].index(True) if any(o in p["name"] for o in order) else 9)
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
    for i, n in enumerate(seg_names):
        om, am, sm, Lm = Bm[n]; op, ap, spp, Lp = Bp[n]
        Fm, Fp = fm.frame(am, sm), fm.frame(ap, spp)
        M = Fp @ np.diag([Lp / Lm, girth[i], girth[i]]) @ Fm.T
        maps[n] = (M, om, op)
        out += W[:, i:i + 1] * ((V - om) @ M.T + op)
    eyes = {}
    for s, S in (("l", "L"), ("r", "R")):
        M, om, op = maps["head"]
        c = joints[f"Bip01 {S}Eye"]
        eyes[s] = (M @ (c - om) + op, 0.012)
    return out, F, eyes, W, FUV, part
