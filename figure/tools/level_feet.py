#!/usr/bin/env python3
"""Put the drawn feet where the physics has them.

  level_feet.py <in.glb> <out.glb>      (the two may be the same file; a figure that is right is left alone)

Until 2026-12-24 the fit laid the line from the ankle to the tip of the toes, which slopes down, along
the foot's level axis (mh_bones() in fit_makehuman.py; a figure built since then comes in level to
about a degree, and only its size is corrected here). The whole foot came out turned up by that slope: 26 degrees, in every pose. The ankle
joint also sat 9.7 cm over the sole instead of the physics foot's 6.75, and the toes ended 2.5 cm
short of its toe. This tool works on the finished figure, in the bind pose:

  1. the foot is turned back about the ankle joint, and the skin round the ankle, which the fit had
     bent along with it, is bent straight again by the same skin weights
  2. the height over the sole is taken up gradually, most of it round the ankle bones, nothing
     above 17 cm; in front of the ankle the foot is stretched to the physics foot's length
  3. the toe bones sit at the ball of the foot, the same place for every figure (kToes in
     bone_pose.hpp); toe weights that lie elsewhere are laid across the ball again
  4. normals and tangents turn with the skin, and the toes of the clips in the file are bent again

Only vertices of the feet and the lower shanks move. Their number and order stay, which is what
shoulder_correction.bin goes by.
"""
import json, os, re, struct, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "blender"))
from game_skin import toe_bend

SOLE = 0.0675          # m, ankle joint over the sole      (code/src/body.cpp, the foot's contacts)
BALL, TIP = 0.1239, 0.1912   # m, ball and toe in front of the ankle joint (same place)
TOE_END = TIP + 0.005  # the skin goes on a little past the point the toes stand on
FADE = 0.17            # m over the sole: nothing above moves

CT = {5121: ("u1", 1), 5123: ("<u2", 2), 5125: ("<u4", 4), 5126: ("<f4", 4)}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


class Glb:
    def __init__(self, path):
        b = open(path, "rb").read()
        n = struct.unpack("<I", b[12:16])[0]
        self.j = json.loads(b[20:20 + n]); self.bin = bytearray(b[28 + n:])

    def view(self, k):
        a = self.j["accessors"][k]; v = self.j["bufferViews"][a["bufferView"]]
        t, size = CT[a["componentType"]]; n = NC[a["type"]]
        return np.ndarray((a["count"], n), t, self.bin, v.get("byteOffset", 0) + a.get("byteOffset", 0),
                          (v.get("byteStride", size * n), size))

    def write(self, path):
        js = json.dumps(self.j, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(js) + len(self.bin)))
            f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
            f.write(struct.pack("<II", len(self.bin), 0x004E4942)); f.write(bytes(self.bin))


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def sole_tilt(x, z):
    """Slope (rad, toes up +) of the line the foot stands on: the edge of the lower hull under the instep."""
    p = np.unique(np.round(np.c_[x, z], 6), axis=0); hull = []
    for q in p:
        while len(hull) > 1:
            (ax, az), (bx, bz) = hull[-1] - hull[-2], q - hull[-2]
            if ax * bz - az * bx > 0: break
            hull.pop()
        hull.append(q)
    for a, b in zip(hull, hull[1:]):
        if a[0] <= 0.03 < b[0]: return np.arctan2(b[1] - a[1], b[0] - a[0])
    raise SystemExit("no sole found")


def turn(t):
    """Rotation about the foot's y axis, toes down for t > 0."""
    c, s = np.cos(t), np.sin(t)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def squeeze(height):
    """(function height over the sole -> new height): the ankle joint, `height` over the sole, comes to
    lie as if it were SOLE over it; toes a little flatter, the ankle most, nothing above FADE."""
    h = np.linspace(0, 0.6, 6001)
    shape = np.interp(h, [0, 0.02, 0.06, 0.10, FADE], [0.45, 0.45, 1, 1, 0])
    shape = np.convolve(np.pad(shape, 100, mode="edge"), np.hanning(201) / np.hanning(201).sum(), "valid")
    total = np.concatenate([[0], np.cumsum((shape[1:] + shape[:-1]) / 2 * np.diff(h))])
    k = (height - SOLE) / total[-1]
    if not -0.1 < k < 0.45: raise SystemExit(f"the ankle is {100 * height:.1f} cm over the sole: not a figure this tool knows")
    return lambda x: np.where(x < 0, x, np.interp(x, h, h - k * total))


def frames(P, nb, w, n):
    """Per vertex the images of two directions of its tangent plane, from its neighbours, as a frame."""
    t = np.cross(n, np.where(np.abs(n[:, :1]) < 0.7, [[1.0, 0, 0]], [[0, 1.0, 0]])); t /= np.linalg.norm(t, axis=1)[:, None]
    return t, np.cross(n, t)


def main(src, dst):
    g = Glb(src); j = g.j; skin = j["skins"][0]
    names = [j["nodes"][i]["name"] for i in skin["joints"]]; bone = {n: i for i, n in enumerate(names)}
    ibm = g.view(skin["inverseBindMatrices"])
    M = ibm.reshape(-1, 4, 4).transpose(0, 2, 1).astype(float)
    prims = [p for m in j["meshes"] for p in m["primitives"]]
    body = [p for p in prims if np.isin(g.view(p["attributes"]["JOINTS_0"])[g.view(p["attributes"]["WEIGHTS_0"]) > 0],
                                        [bone["foot_l"], bone["foot_r"]]).any()]
    if len(body) != 1: raise SystemExit("expected one part with feet")
    at = {k: g.view(v) for k, v in body[0]["attributes"].items()}
    faces = g.view(body[0]["indices"]).reshape(-1, 3).astype(int)
    P = at["POSITION"].astype(float); J = at["JOINTS_0"]; W = at["WEIGHTS_0"]
    new = P.copy(); table = {}; done = 0
    for sd, side in (("l", 1), ("r", -1)):
        f, t, s = bone["foot_" + sd], bone["toe_" + sd], bone["shank_" + sd]
        share = lambda b: np.where(J == b, W, 0).sum(1).astype(float)
        wf = share(f) + share(t); leg = wf + share(s)
        R, o = M[f][:3, :3], M[f][:3, 3]                       # mesh -> foot frame
        v = P @ R.T + o
        only = wf > 0.98
        tilt = sole_tilt(v[only, 0], v[only, 2])
        height = -(v[only] @ turn(tilt).T)[:, 2].min()
        end = (v[only] @ turn(tilt).T)[:, 0].max()
        print(f"foot_{sd}: sole turned up by {np.degrees(tilt):.1f} deg, ankle joint {100 * height:.2f} cm over it, toes end {100 * end:.1f} cm in front")
        if abs(tilt) < np.radians(1) and abs(height - SOLE) < 0.002 and abs(end - TOE_END) < 0.004:
            done += 1; continue
        T = turn(tilt); a = np.where(leg > 0.5, wf / np.maximum(leg, 1e-9), 0)
        # what the fit made is (1 - a) S + a F with F = T^-1 S about the joint: solve for S
        A = (1 - a)[:, None, None] * T + a[:, None, None] * np.eye(3)
        near = (leg > 0.5) & (v[:, 2] < FADE)
        S = v.copy(); S[near] = np.linalg.solve(A[near], v[near][:, :, None])[:, :, 0] @ T.T
        h = S[:, 2] + height; up = squeeze(height)
        reach = lambda x: np.maximum(x, 0) ** 2 / (np.maximum(x, 0) + 0.02)
        stretch = (TOE_END - end) / reach(end)

        def fit(x, y, h):                                      # level foot -> the physics foot's size
            return np.c_[x + stretch * reach(x) * (1 - smooth(0.045, 0.12, h)), y, up(h) - SOLE]
        S[near] = fit(S[near][:, 0], S[near][:, 1], h[near])
        new[near] = (S[near] - o) @ np.linalg.inv(R).T
        table[sd] = np.array([[BALL, side * 0.0139, 0.002 - SOLE], [TIP - 0.004, side * 0.0257, -SOLE]])
        # toe weights: half way at the ball of the foot, as the toe bone turns there
        x = S[:, 0]; toe = share(t); k = near & (wf > 0.02); part = np.where(k, toe / np.maximum(wf, 1e-9), 0)
        across = smooth(BALL - 0.045, BALL + 0.045, x)
        half = np.median(x[k & (np.abs(part - 0.5) < 0.15)])
        print(f"        toe weights are half at {100 * half:.1f} cm (the toe joint: {100 * BALL:.1f})")
        if abs(half - BALL) > 0.012:
            for i in np.nonzero(k & (h < 0.09))[0]:
                w, b = W[i].astype(float), J[i].copy()
                keep = [(b[c], w[c]) for c in range(4) if w[c] > 0 and b[c] not in (f, t)]
                pair = [(f, wf[i] * (1 - across[i])), (t, wf[i] * across[i])]
                pair = [q for q in pair if q[1] > 0.02 * wf[i]]
                four = sorted(keep + pair, key=lambda q: -q[1])[:4]; tot = sum(q[1] for q in four)
                J[i] = [q[0] for q in four] + [0] * (4 - len(four)); W[i] = [q[1] / tot for q in four] + [0] * (4 - len(four))
    if done == 2:
        print("the feet are right already")
        if os.path.abspath(src) != os.path.abspath(dst): g.write(dst)
        return
    # normals and tangents: turned as the skin round the vertex turned
    key = np.unique(np.round(P, 6), axis=0, return_inverse=True)[1].ravel(); nk = key.max() + 1
    old_k = np.zeros((nk, 3)); new_k = np.zeros((nk, 3)); nor_k = np.zeros((nk, 3))
    old_k[key] = P; new_k[key] = new; np.add.at(nor_k, key, at["NORMAL"].astype(float))
    nor_k /= np.maximum(np.linalg.norm(nor_k, axis=1, keepdims=True), 1e-9)
    fk = key[faces]; e = np.concatenate([fk[:, [0, 1]], fk[:, [1, 2]], fk[:, [2, 0]]]); e = np.unique(np.sort(e, axis=1), axis=0); e = e[e[:, 0] != e[:, 1]]
    e = np.r_[e, e[:, ::-1]]
    ax = np.where(np.abs(nor_k[:, :1]) < 0.7, [[1.0, 0, 0]], [[0, 1.0, 0]])
    t1 = np.cross(nor_k, ax); t1 /= np.maximum(np.linalg.norm(t1, axis=1, keepdims=True), 1e-9); t2 = np.cross(nor_k, t1)

    def frame(Q):
        d0 = old_k[e[:, 1]] - old_k[e[:, 0]]; d = Q[e[:, 1]] - Q[e[:, 0]]
        c = np.c_[(d0 * t1[e[:, 0]]).sum(1), (d0 * t2[e[:, 0]]).sum(1)]
        wgt = 1 / np.maximum((d0 ** 2).sum(1), 1e-12)
        A = np.zeros((nk, 2, 2)); B = np.zeros((nk, 2, 3))
        np.add.at(A, e[:, 0], wgt[:, None, None] * c[:, :, None] * c[:, None, :]); np.add.at(B, e[:, 0], wgt[:, None, None] * c[:, :, None] * d[:, None, :])
        X = np.linalg.solve(A + 1e-9 * np.eye(2), B)
        n = np.cross(X[:, 0], X[:, 1]); n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        u = X[:, 0] - n * (n * X[:, 0]).sum(1, keepdims=True); u /= np.maximum(np.linalg.norm(u, axis=1, keepdims=True), 1e-12)
        return np.stack([u, np.cross(n, u), n], 2)
    turned = frame(new_k) @ frame(old_k).transpose(0, 2, 1)
    moved_k = np.linalg.norm(new_k - old_k, axis=1) > 1e-7
    ring = moved_k.copy(); np.logical_or.at(ring, e[:, 0], moved_k[e[:, 1]])
    m = ring[key]
    for name in ("NORMAL", "TANGENT"):
        if name in at:
            q = (turned[key[m]] @ at[name][m, :3].astype(float)[:, :, None])[:, :, 0]
            at[name][m, :3] = q / np.maximum(np.linalg.norm(q, axis=1, keepdims=True), 1e-9)
    at["POSITION"][:] = new
    acc = j["accessors"][body[0]["attributes"]["POSITION"]]
    if "min" in acc: acc["min"] = at["POSITION"].min(0).astype(float).tolist(); acc["max"] = at["POSITION"].max(0).astype(float).tolist()
    # the toe bones
    for sd in "lr":
        mtp, tip = table[sd]; k = bone["toe_" + sd]; node = j["nodes"][skin["joints"][k]]
        node["translation"] = mtp.tolist(); node.setdefault("extras", {})["tip_in_foot_frame"] = tip.tolist()
        F = np.linalg.inv(M[bone["foot_" + sd]]); L = np.eye(4); L[:3, 3] = mtp
        ibm[k] = np.linalg.inv(F @ L).T.ravel()
    bend_clips(g, skin, bone, table)
    print(f"{int((np.linalg.norm(new - P, axis=1) > 1e-6).sum())} of {len(P)} vertices moved, up to {100 * np.linalg.norm(new - P, axis=1).max():.1f} cm")
    header(table)
    g.write(dst)


def header(table):
    """bone_pose.hpp has the same toe joints for the game: say so if it does not."""
    text = open(os.path.join(HERE, "..", "include", "tumble_figure", "bone_pose.hpp")).read()
    for sd, a, b in re.findall(r"\{tumble::Foot([LR]), \{([^}]*)\}, \{([^}]*)\}\}", text):
        has = np.array([[float(x) for x in q.split(",")] for q in (a, b)])
        if np.abs(has - table[sd.lower()]).max() > 5e-4:
            print(f"warning: kToes in bone_pose.hpp has {has.tolist()} for foot {sd}, the figure {np.round(table[sd.lower()], 4).tolist()}")


def bend_clips(g, skin, bone, table):
    """The clips in the file hold the toes' bend, which goes by the toe joints: work it out again."""
    j = g.j; parent = {c: i for i, n in enumerate(j["nodes"]) for c in n.get("children", [])}
    for anim in j.get("animations", []):
        tracks = {(c["target"]["node"], c["target"]["path"]): anim["samplers"][c["sampler"]] for c in anim["channels"]}
        for sd in "lr":
            foot, toe = skin["joints"][bone["foot_" + sd]], skin["joints"][bone["toe_" + sd]]
            if (toe, "rotation") not in tracks: continue
            out = g.view(tracks[(toe, "rotation")]["output"])
            chain = [foot]
            while chain[-1] in parent: chain.append(parent[chain[-1]])
            for k in range(len(out)):
                R, o = np.eye(3), np.zeros(3)
                for n in reversed(chain):
                    get = lambda path, dflt: (g.view(tracks[(n, path)]["output"])[k].astype(float) if (n, path) in tracks else np.array(j["nodes"][n].get(path, dflt), float))
                    q = get("rotation", [0, 0, 0, 1]); q = q / np.linalg.norm(q)
                    o = o + R @ get("translation", [0, 0, 0]); R = R @ rot(q)
                Z = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], float)       # glTF's y up -> z up
                th = toe_bend(table[sd][0], table[sd][1], Z @ R, Z @ o)
                out[k] = [0, np.sin(th / 2), 0, np.cos(th / 2)]


def rot(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                     [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


if __name__ == "__main__":
    if len(sys.argv) != 3: sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
