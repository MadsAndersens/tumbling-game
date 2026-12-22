"""Checks on gymnast.glb (independent of make_figure.py's own code path):
 1. glTF bone world transforms rebuilt from the animation channels match the
    physics segment frames in the exported clips (round trip through glTF).
 2. Linear-blend-skinned mesh volume in each reference pose vs the bind pose
    (volume loss = skin collapsing at joints).
usage: python3 check_figure.py gymnast.glb name=anim.json ...
"""
import json, struct, sys
import numpy as np

def load_glb(path):
    b = open(path, "rb").read()
    jl = struct.unpack("<I", b[12:16])[0]
    gl = json.loads(b[20:20 + jl]); bin_ = b[20 + jl + 8:]
    def acc(i):
        a = gl["accessors"][i]; v = gl["bufferViews"][a["bufferView"]]
        dt = {5126: np.float32, 5125: np.uint32, 5121: np.uint8, 5123: np.uint16}[a["componentType"]]
        n = {"SCALAR": 1, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        return np.frombuffer(bin_, dt, a["count"] * n, v["byteOffset"]).reshape(a["count"], n)
    return gl, acc

def qmat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                     [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                     [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])

def world_mats(gl, local):
    """local: dict node -> 4x4. Returns world 4x4 per node."""
    par = {}
    for i, n in enumerate(gl["nodes"]):
        for c in n.get("children", []): par[c] = i
    W = {}
    def get(i):
        if i in W: return W[i]
        M = local[i] if i not in par else get(par[i]) @ local[i]
        W[i] = M; return M
    for i in range(len(gl["nodes"])): get(i)
    return W

def trs(n, t=None, r=None):
    M = np.eye(4)
    M[:3, :3] = qmat(r if r is not None else n.get("rotation", [0, 0, 0, 1]))
    M[:3, 3] = t if t is not None else n.get("translation", [0, 0, 0])
    return M

def main():
    gl, acc = load_glb(sys.argv[1])
    src = dict(s.split("=", 1) for s in sys.argv[2:])
    prim = gl["meshes"][0]["primitives"][0]
    P = acc(prim["attributes"]["POSITION"]).astype(float)
    J = acc(prim["attributes"]["JOINTS_0"]); Wt = acc(prim["attributes"]["WEIGHTS_0"]).astype(float)
    F = acc(prim["indices"]).reshape(-1, 3)
    if "hidden_faces_accessor" in prim.get("extras", {}):   # skin under the kit: part of the closed body
        F = np.vstack([F, acc(prim["extras"]["hidden_faces_accessor"]).reshape(-1, 3)])
    skin = gl["skins"][0]; joints = skin["joints"]
    IBM = acc(skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)
    def volume(V):
        a, b, c = V[F[:, 0]], V[F[:, 1]], V[F[:, 2]]
        return np.einsum("ij,ij->i", a, np.cross(b, c)).sum() / 6
    V0 = volume(P)
    print(f"bind-pose mesh volume {V0*1000:.2f} L, weights sum to 1 within {np.abs(Wt.sum(1)-1).max():.1e}")
    C = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]], float)
    for an in gl["animations"]:
        name = an["name"]
        chans = [(c["target"]["node"], c["target"]["path"], acc(an["samplers"][c["sampler"]]["input"]).ravel(),
                  acc(an["samplers"][c["sampler"]]["output"])) for c in an["channels"]]
        nkey = len(chans[0][2])
        A = json.load(open(src[name])) if name in src else None
        err_p = err_r = cpp_err = 0; vols = []
        import os
        cpp_skin = json.load(open(src[name] + ".skin.json")) if name in src and os.path.exists(src[name] + ".skin.json") else None
        for k in range(nkey):
            local = {i: trs(n) for i, n in enumerate(gl["nodes"])}
            over = {}
            for node, path, _, out in chans: over.setdefault(node, {})[path] = out[k]
            for node, d in over.items():
                local[node] = trs(gl["nodes"][node], d.get("translation"), d.get("rotation"))
            Wm = world_mats(gl, local)
            if A is not None:
                b = np.array(A["frames"][k]["b"]).reshape(16, 7)
                for i, j in enumerate(joints[:16]):   # physics bones (the rest are helpers)
                    Rp = C.T @ Wm[j][:3, :3]; op = C.T @ Wm[j][:3, 3]
                    err_p = max(err_p, np.linalg.norm(op - b[i, :3]))
                    err_r = max(err_r, np.abs(Rp - qmat(b[i, 3:] / np.linalg.norm(b[i, 3:]))).max())
            if name == "reference_poses" and k % 60 == 15:   # middle of each hold
                S = np.stack([Wm[j] @ IBM[i] for i, j in enumerate(joints)])
                if cpp_skin is not None:   # same matrices from the C++ header (physics frame -> glTF frame)
                    Cs = np.array(cpp_skin[k // 60]).reshape(-1, 4, 4).transpose(0, 2, 1)
                    C4 = np.eye(4); C4[:3, :3] = C
                    Cs = np.einsum("ij,bjk,kl->bil", C4, Cs, C4.T)
                    cpp_err = max(cpp_err, np.abs(Cs - S).max())
                    e = np.abs(Cs - S).max((1, 2))
                    if e.max() > 1e-3: print('    mismatch at pose', k // 60, 'bones', np.nonzero(e > 1e-3)[0].tolist())
                M = np.einsum("vk,vkij->vij", Wt, S[J.astype(int)])
                Vs = np.einsum("vij,vj->vi", M[:, :3, :3], P) + M[:, :3, 3]
                vols.append((A["skills"][k // 60] if A else str(k), volume(Vs) / V0 - 1))
        # 3. helper bones must move smoothly: biggest key-to-key turn of a helper vs of any physics bone
        def max_step(node):
            for nd, path, _, out in chans:
                if nd == node and path == "rotation":
                    d = np.abs((out[1:] * out[:-1]).sum(1)).clip(0, 1); return np.degrees(2 * np.arccos(d)).max()
            return 0
        hs = max(max_step(j) for j in joints[16:]); ps = max(max_step(j) for j in joints[:16])
        print(f"{name}: largest key-to-key turn: helper bones {hs:.1f} deg, physics joints {ps:.1f} deg")
        if A is not None:
            print(f"{name}: {nkey} keys, glTF bone vs physics segment: max position error {err_p*1000:.3f} mm, max rotation-matrix error {err_r:.1e}")
        if cpp_skin is not None:
            print(f"  C++ skinMatrices() vs glb bones x inverseBindMatrices (all {len(joints)} bones, 7 poses): max element difference {cpp_err:.1e}")
        for nm, dv in vols:
            print(f"  pose {nm:11s}: skinned volume change {dv*100:+.1f}%")

if __name__ == "__main__":
    main()
