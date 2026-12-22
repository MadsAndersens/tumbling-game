"""Static, posed Rocketbox people (MIT) for the hall: officials standing, judges seated.
Writes Y-up glbs facing +Z, feet at y = 0, one baseColor texture (1024 atlas, alpha MASK
where the avatar has hair/eyelash cards)."""
import sys, json, struct, io, os
import numpy as np
from PIL import Image
import trimesh

RAW = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1.0]]) * 0.01   # Biped raw (z-up cm, -y fwd) -> x fwd, y left, z up (m)

def load(path):
    b = open(path, "rb").read(); jl = struct.unpack("<I", b[12:16])[0]
    gl = json.loads(b[20:20 + jl]); bin_ = b[20 + jl + 8:]
    def acc(i):
        a = gl["accessors"][i]; v = gl["bufferViews"][a["bufferView"]]
        dt = {5126: np.float32, 5125: np.uint32, 5121: np.uint8, 5123: np.uint16}[a["componentType"]]
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        return np.frombuffer(bin_, dt, a["count"] * n, v["byteOffset"] + a.get("byteOffset", 0)).reshape(a["count"], n)
    sk = gl["skins"][0]; joints = sk["joints"]
    names = [gl["nodes"][j]["name"] for j in joints]
    IBM = acc(sk["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)
    pos = {n: np.linalg.inv(IBM[i])[:3, 3] @ RAW.T for i, n in enumerate(names)}
    parent = {}
    for ni, nd in enumerate(gl["nodes"]):
        for c in nd.get("children", []): parent[gl["nodes"][c].get("name")] = nd.get("name")
    prims = []
    for p in gl["meshes"][0]["primitives"]:
        prims.append(dict(mat=gl["materials"][p["material"]]["name"],
                          P=acc(p["attributes"]["POSITION"]).astype(float) @ RAW.T,
                          UV=acc(p["attributes"]["TEXCOORD_0"]).astype(float),
                          J=acc(p["attributes"]["JOINTS_0"]).astype(int), W=acc(p["attributes"]["WEIGHTS_0"]).astype(float),
                          F=acc(p["indices"]).reshape(-1, 3).astype(int)))
    return names, pos, parent, prims

def rot(a, t):
    a = np.asarray(a, float); a /= np.linalg.norm(a); c, s = np.cos(t), np.sin(t)
    K = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]])
    return np.eye(3) + s * K + (1 - c) * K @ K

def rot_to(u, v):
    u = u / np.linalg.norm(u); v = v / np.linalg.norm(v); ax = np.cross(u, v)
    if np.linalg.norm(ax) < 1e-9: return np.eye(3)
    return rot(ax, np.arccos(np.clip(u @ v, -1, 1)))

class Poser:
    def __init__(self, names, pos, parent):
        self.names, self.pos, self.parent = names, pos, parent
        self.T = {n: (np.eye(3), np.zeros(3)) for n in names}
    def desc(self, b):
        out = []
        for n in self.names:
            m = n
            while m is not None:
                if m == b: out.append(n); break
                m = self.parent.get(m)
        return out
    def where(self, b):   # current position of a joint
        R, t = self.T[b]; return R @ self.pos[b] + t
    def aim(self, b, child, target_dir):
        """Turn bone b about its joint so the direction to joint `child` points along target_dir."""
        p = self.where(b); d = self.where(child) - p
        R = rot_to(d, np.asarray(target_dir, float)); self.turn(b, R)
    def turn(self, b, R):
        p = self.where(b)
        for n in self.desc(b):
            Rn, tn = self.T[n]; self.T[n] = (R @ Rn, R @ (tn - p) + p)
    def skin(self, pr):
        out = np.zeros_like(pr["P"])
        for k in range(4):
            R = np.stack([self.T[self.names[j]][0] for j in pr["J"][:, k]]); t = np.stack([self.T[self.names[j]][1] for j in pr["J"][:, k]])
            out += pr["W"][:, k:k + 1] * (np.einsum("nij,nj->ni", R, pr["P"]) + t)
        return out / np.maximum(pr["W"].sum(1, keepdims=True), 1e-9)

def pose_standing(ps, S):
    for s, sg in (("L", 1), ("R", -1)):
        ps.aim(f"Bip01 {s} UpperArm", f"Bip01 {s} Forearm", [0.02, sg * 0.14, -1])
        ps.aim(f"Bip01 {s} Forearm", f"Bip01 {s} Hand", [0.18, sg * 0.10, -1])

def pose_seated(ps, S):
    for s, sg in (("L", 1), ("R", -1)):
        ps.aim(f"Bip01 {s} Thigh", f"Bip01 {s} Calf", [1, sg * 0.12, -0.05])
        ps.aim(f"Bip01 {s} Calf", f"Bip01 {s} Foot", [0.12, 0.0, -1])
        ps.aim(f"Bip01 {s} UpperArm", f"Bip01 {s} Forearm", [0.45, sg * 0.18, -0.88])
        ps.aim(f"Bip01 {s} Forearm", f"Bip01 {s} Hand", [1, -sg * 0.18, 0.02])
    ps.turn("Bip01 Spine1", rot([0, 1, 0], np.radians(6)))   # lean a little towards the table

def atlas(srcdir, tag, has_op, size=1024):
    """2x2 grid of 512: body | head / opacity cards | (unused). Alpha from the opacity map."""
    h = size // 2
    def im(k, mode="RGBA"): return Image.open(os.path.join(srcdir, f"{tag}_{k}.tga")).convert(mode).resize((h, h), Image.LANCZOS)
    A = Image.new("RGBA", (size, size), (128, 128, 128, 255))
    A.paste(im("body_color"), (0, 0)); A.paste(im("head_color"), (h, 0))
    if has_op:
        op = Image.open(os.path.join(srcdir, f"{tag}_opacity_color.tga"))
        A.paste(op.convert("RGBA").resize((h, h), Image.LANCZOS), (0, h))
    return A, {"body": (0.0, 0.0), "head": (0.5, 0.0), "opacity": (0.0, 0.5)}

def write(path, V, N, UV, F, png, mask, mime="image/png"):
    C = np.array([[0, 1.0, 0], [0, 0, 1.0], [1.0, 0, 0]])   # (x fwd, y left, z up) -> glTF (X left, Y up, Z fwd)
    V = V @ C.T; N = N @ C.T
    bin_ = bytearray(); views = []; accs = []
    def add(arr, ctype, typ, target=None, mm=False):
        while len(bin_) % 4: bin_.append(0)
        b = np.ascontiguousarray(arr).tobytes(); views.append({"buffer": 0, "byteOffset": len(bin_), "byteLength": len(b), **({"target": target} if target else {})})
        bin_.extend(b); a = {"bufferView": len(views) - 1, "componentType": ctype, "count": len(arr), "type": typ}
        if mm: a["min"] = arr.min(0).tolist(); a["max"] = arr.max(0).tolist()
        accs.append(a); return len(accs) - 1
    pa = add(V.astype(np.float32), 5126, "VEC3", 34962, True); na = add(N.astype(np.float32), 5126, "VEC3", 34962)
    ua = add(UV.astype(np.float32), 5126, "VEC2", 34962); ia = add(F.astype(np.uint32).reshape(-1), 5125, "SCALAR", 34963)
    while len(bin_) % 4: bin_.append(0)
    views.append({"buffer": 0, "byteOffset": len(bin_), "byteLength": len(png)}); bin_.extend(png)
    mat = {"name": "person", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0, "roughnessFactor": 0.8}}
    if mask: mat.update(alphaMode="MASK", alphaCutoff=0.5, doubleSided=True)
    gl = {"asset": {"version": "2.0", "generator": "tumbling/figure/tools/props.py (Microsoft Rocketbox, MIT)"},
          "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": os.path.basename(path)[:-4], "mesh": 0}],
          "meshes": [{"primitives": [{"attributes": {"POSITION": pa, "NORMAL": na, "TEXCOORD_0": ua}, "indices": ia, "material": 0}]}],
          "materials": [mat], "textures": [{"sampler": 0, "source": 0}],
          "images": [{"bufferView": len(views) - 1, "mimeType": mime}],
          "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071}],
          "buffers": [{"byteLength": len(bin_)}], "bufferViews": views, "accessors": accs}
    js = json.dumps(gl, separators=(",", ":")).encode(); js += b" " * ((4 - len(js) % 4) % 4)
    while len(bin_) % 4: bin_.append(0)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(bin_)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack("<II", len(bin_), 0x004E4942)); f.write(bytes(bin_))

def make(glb, srcdir, tag, out, seated):
    names, pos, parent, prims = load(glb)
    ps = Poser(names, pos, parent)
    (pose_seated if seated else pose_standing)(ps, None)
    has_op = any(p["mat"].endswith("opacity") for p in prims)
    A, off = atlas(srcdir, tag, has_op)
    Vs, Ns, UVs, Fs = [], [], [], []; n0 = 0
    for p in prims:
        kind = p["mat"].split("_")[-1]
        V = ps.skin(p)
        N = trimesh.Trimesh(V, p["F"], process=False).vertex_normals
        uv = p["UV"] * 0.5 + np.array(off[kind])
        Vs.append(V); Ns.append(N); UVs.append(uv); Fs.append(p["F"] + n0); n0 += len(V)
    V = np.vstack(Vs); N = np.vstack(Ns); UV = np.vstack(UVs); F = np.vstack(Fs)
    V[:, 2] -= V[:, 2].min()                       # feet on the floor
    V[:, :2] -= [np.median(V[:, 0]), np.median(V[:, 1])]
    buf = io.BytesIO()
    if has_op:   # hair/lash cards need alpha: 256-colour PNG keeps it small
        A.quantize(256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE).save(buf, "PNG")
        mime = "image/png"
    else:
        A.convert("RGB").save(buf, "JPEG", quality=88); mime = "image/jpeg"
    write(out, V, N, UV, F, buf.getvalue(), has_op, mime)
    print(f"{os.path.basename(out)}: {len(F)} triangles, {os.path.getsize(out)/1e6:.2f} MB, height {V[:,2].max():.2f} m, alpha {'MASK' if has_op else 'none'}")

if __name__ == "__main__":
    make(*sys.argv[1:5], sys.argv[5] == "seated")
