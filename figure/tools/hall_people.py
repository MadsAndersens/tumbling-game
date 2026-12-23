"""Packs the people of the hall (Microsoft Rocketbox avatars and motion clips, MIT) into one file
the game reads: figure/out/props/people.bin.

  python3 hall_people.py SRC OUT [--debug DIR]

SRC/avatars/<id>.glb  from huggingface.co/datasets/codepawl/rocketbox-avatars-glb  (engine/ tier)
SRC/clips/<id>.glb    from huggingface.co/datasets/codepawl/rocketbox-motions-glb  (engine/ tier)

Every avatar: 32 bones (fingers to their first joint, no face bones), two levels of detail, one
colour atlas with cut-out alpha (body | head over hair cards) and a clothing mask (red = upper
garment, green = lower garment) so the game can dress him in other colours and leave skin and hair
alone. Clips are local bone rotations at 15 or 30 fps that loop, shared by all avatars; folded arms,
hands on hips and raised arms are made here on top of an idle clip.
Game frame: x forward, y left, z up, metres, feet at z = 0."""
import io, json, os, struct, sys
import numpy as np
from PIL import Image, ImageFilter
import ctypes
import meshoptimizer as mo
from meshoptimizer import simplifier as _ms
from scipy import ndimage

BONES = ["Pelvis", "Spine", "Spine1", "Spine2", "Neck", "Head",
         "L Clavicle", "L UpperArm", "L Forearm", "L Hand", "R Clavicle", "R UpperArm", "R Forearm", "R Hand",
         "L Thigh", "L Calf", "L Foot", "L Toe0", "R Thigh", "R Calf", "R Foot", "R Toe0",
         "L Finger0", "L Finger1", "L Finger2", "L Finger3", "L Finger4", "R Finger0", "R Finger1", "R Finger2", "R Finger3", "R Finger4"]
NB = len(BONES)
ID = {b: i for i, b in enumerate(BONES)}
G = np.array([[0, 0, 1.0, 0], [1.0, 0, 0, 0], [0, 1.0, 0, 0], [0, 0, 0, 1.0]])   # glTF (Y up, facing +Z) -> game frame

AVATARS = [l.split() for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "hall_people.txt")) if l.strip() and l[0] != "#"]

_p, _z = ctypes.c_void_p, ctypes.c_size_t   # the Python package leaves this signature out
_ms.lib.meshopt_simplifyWithAttributes.argtypes = [_p, _p, _z, _p, _z, _z, _p, _z, _p, _z, _p, _z, ctypes.c_float, ctypes.c_uint, _p]
_ms.lib.meshopt_simplifyWithAttributes.restype = _z

def glb(p):
    b = open(p, "rb").read(); n = struct.unpack("<I", b[12:16])[0]
    return json.loads(b[20:20 + n]), b[20 + n + 8:]

def acc(g, B, i):
    a = g["accessors"][i]; v = g["bufferViews"][a["bufferView"]]
    dt = {5126: np.float32, 5125: np.uint32, 5121: np.uint8, 5123: np.uint16}[a["componentType"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
    o = v.get("byteOffset", 0) + a.get("byteOffset", 0); sz = np.dtype(dt).itemsize
    r = np.ndarray((a["count"], n), dt, B, o, (v.get("byteStride", n * sz), sz)).copy()
    if a.get("normalized"): r = r.astype(np.float32) / np.iinfo(dt).max
    return r

def q2m(q):
    x, y, z, w = np.moveaxis(q / np.linalg.norm(q, axis=-1, keepdims=True), -1, 0)
    return np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z),
                     2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], -1).reshape(q.shape[:-1] + (3, 3))

def m2q(M):
    M = M.reshape(-1, 3, 3); out = np.zeros((len(M), 4))
    for k, m in enumerate(M):   # Shepperd
        t = np.trace(m); c = [m[0, 0], m[1, 1], m[2, 2], t]; i = int(np.argmax(c))
        if i == 3: q = [m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], 1 + t]
        else:
            j, l = (i + 1) % 3, (i + 2) % 3; q = [0, 0, 0, 0]
            q[i] = 1 + 2 * m[i, i] - t; q[j] = m[j, i] + m[i, j]; q[l] = m[l, i] + m[i, l]; q[3] = m[l, j] - m[j, l]
        out[k] = np.array(q) / np.linalg.norm(q)
    return out

def rot(M):   # rotation part without scale
    u, _, v = np.linalg.svd(M[..., :3, :3]); return u @ v

def parents(g):
    N = g["nodes"]; par = {c: i for i, n in enumerate(N) for c in n.get("children", [])}
    idx = {n.get("name", "")[6:]: i for i, n in enumerate(N) if n.get("name", "").startswith("Bip01 ")}
    def up(i):
        p = par.get(i)
        while p is not None:
            nm = N[p].get("name", "")[6:]
            if nm in ID: return ID[nm]
            p = par.get(p)
        return -1
    return [up(idx[b]) for b in BONES], par, idx

# ---------------------------------------------------------------- avatars
def load_avatar(path):
    g, B = glb(path); sk = g["skins"][0]; N = g["nodes"]
    ibm = acc(g, B, sk["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1).astype(float)
    par, npar, idx = parents(g)
    j2i = {j: k for k, j in enumerate(sk["joints"])}
    # bind pose from the inverse bind matrices: bone to mesh space, mesh space to the game frame
    bind = [np.linalg.inv(ibm[j2i[idx[b]]]) for b in BONES]
    def mat(n):
        M = np.eye(4); M[:3, :3] = q2m(np.array(n.get("rotation", [0, 0, 0, 1.0]), float)) * np.array(n.get("scale", [1, 1, 1.0])); M[:3, 3] = n.get("translation", [0, 0, 0]); return M
    def world(i):
        M = mat(N[i]);
        while i in npar: i = npar[i]; M = mat(N[i]) @ M
        return M
    # mesh space -> world, from the pelvis node in the rest pose
    A = G @ world(idx["Pelvis"]) @ np.linalg.inv(bind[0])
    prims = []
    for p in g["meshes"][0]["primitives"]:
        at = p["attributes"]; J = acc(g, B, at["JOINTS_0"]).astype(int); W = acc(g, B, at["WEIGHTS_0"]).astype(float)
        P = acc(g, B, at["POSITION"]).astype(float); Nn = acc(g, B, at["NORMAL"]).astype(float)
        keep = []
        for jn in sk["joints"]:
            i = jn
            while N[i].get("name", "")[6:] not in ID: i = npar.get(i, idx["Pelvis"])
            keep.append(ID[N[i]["name"][6:]])
        J = np.array(keep)[J]
        # same bone twice after dropping bones: add up
        D = np.zeros((len(P), NB)); np.add.at(D, (np.arange(len(P))[:, None].repeat(J.shape[1], 1), J), W)
        o = np.argsort(-D, 1)[:, :4]; w = np.take_along_axis(D, o, 1); w /= np.maximum(w.sum(1, keepdims=True), 1e-9)
        Pg = P @ A[:3, :3].T + A[:3, 3]; Ng = Nn @ A[:3, :3].T; Ng /= np.maximum(np.linalg.norm(Ng, axis=1, keepdims=True), 1e-9)
        m = g["materials"][p["material"]]
        if m["name"].split("_")[-1] not in ("body", "head", "opacity"): continue   # spectacles
        im = g["images"][g["textures"][m["pbrMetallicRoughness"]["baseColorTexture"]["index"]]["source"]]
        bv = g["bufferViews"][im["bufferView"]]
        img = Image.open(io.BytesIO(B[bv.get("byteOffset", 0):bv.get("byteOffset", 0) + bv["byteLength"]]))
        prims.append(dict(kind=m["name"].split("_")[-1], P=Pg, N=Ng, UV=acc(g, B, at["TEXCOORD_0"]).astype(float), J=o, W=w,
                          F=acc(g, B, p["indices"]).reshape(-1, 3).astype(np.uint32), img=img))
    eyes = [(A @ np.linalg.inv(ibm[j2i[idx[e]]]))[:3, 3] for e in ("LEye", "REye")]
    for p in prims:      # eyelash cards: only dark smudges at this size
        if p["kind"] == "opacity":
            c = p["P"][p["F"]].mean(1); p["F"] = p["F"][np.minimum(*[np.linalg.norm(c - e, axis=1) for e in eyes]) > 0.036]
    prims = [p for p in prims if len(p["F"])]
    zmin = min(p["P"][:, 2].min() for p in prims)
    for p in prims: p["P"][:, 2] -= zmin
    bw = []
    for b in bind:
        M = A @ b; R = rot(M); m = np.eye(4); m[:3, :3] = R; m[:3, 3] = M[:3, 3]; m[2, 3] -= zmin; bw.append(m)
    return prims, bw, par

def raster(uv, F, attr, w, h):
    """Per texel the interpolated attribute (nan where the unwrap is empty)."""
    out = np.full((h, w, attr.shape[1]), np.nan, np.float32); T = uv * [w, h] - 0.5
    for f in F:
        a, b, c = T[f]; lo = np.floor(np.minimum(np.minimum(a, b), c)).astype(int); hi = np.ceil(np.maximum(np.maximum(a, b), c)).astype(int)
        x0, y0 = max(lo[0], 0), max(lo[1], 0); x1, y1 = min(hi[0], w - 1), min(hi[1], h - 1)
        if x1 < x0 or y1 < y0: continue
        X, Y = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        d = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(d) < 1e-9: continue
        l1 = ((X - a[0]) * (c[1] - a[1]) - (Y - a[1]) * (c[0] - a[0])) / d; l2 = ((b[0] - a[0]) * (Y - a[1]) - (b[1] - a[1]) * (X - a[0])) / d
        k = (l1 >= -0.02) & (l2 >= -0.02) & (l1 + l2 <= 1.02)
        out[Y[k], X[k]] = (1 - l1 - l2)[k][:, None] * attr[f[0]] + l1[k][:, None] * attr[f[1]] + l2[k][:, None] * attr[f[2]]
    return out

def lab(rgb):
    c = np.where(rgb <= 0.04045, rgb / 12.92, ((rgb + 0.055) / 1.055) ** 2.4)
    X = c @ np.array([[0.4124, 0.3576, 0.1805], [0.2126, 0.7152, 0.0722], [0.0193, 0.1192, 0.9505]]).T / [0.9505, 1, 1.089]
    f = np.where(X > 0.008856, np.cbrt(X), 7.787 * X + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)

ARMS = [ID[s + b] for s in ("L ", "R ") for b in ("UpperArm", "Forearm")]
HANDS = [i for i, b in enumerate(BONES) if "Finger" in b or "Hand" in b]
LEGS = [ID[s + b] for s in ("L ", "R ") for b in ("Calf", "Foot", "Toe0")]

def clothing(prims, hem, flags, n=512):
    """Clothing mask of the body texture (n x n, two channels) and its 3D position map."""
    body = next(p for p in prims if p["kind"] == "body"); head = next(p for p in prims if p["kind"] == "head")
    im = np.asarray(body["img"].convert("RGB").resize((n, n), Image.LANCZOS), np.float32) / 255
    D = np.zeros((len(body["P"]), NB)); np.put_along_axis(D, body["J"], body["W"], 1)
    groups = np.stack([D[:, ARMS].sum(1), D[:, HANDS].sum(1), D[:, LEGS].sum(1), D[:, [ID["Neck"], ID["Head"]]].sum(1), D[:, [ID["L Thigh"], ID["R Thigh"]]].sum(1)], 1)
    A = raster(body["UV"], body["F"], np.hstack([body["P"], groups]), n, n); ok = ~np.isnan(A[..., 0])
    z = A[..., 2]; arm, hand, leg, neck = [A[..., 3 + k] for k in range(4)]
    L = lab(ndimage.gaussian_filter(im, (1.2, 1.2, 0)))
    # his skin colour: hands (never covered) and the face
    hs = L[ok & (hand > 0.7)]
    if len(hs) < 50: hs = L[ok & (hand > 0.3)]
    med = np.median(hs, 0)
    d = np.sqrt(((L - med) / [22, 9, 11]) ** 2).max(-1)      # lightness may vary more than hue
    chest = float(np.nanmax(np.where(neck > 0.3, z, np.nan)))
    skin = d < 1.0
    thigh = A[..., 7]
    can = ((arm > 0.35) & ("sleeves" not in flags)) | (leg > 0.4) | ((thigh > 0.3) & (z < 0.75) & ("legs" in flags)) | (neck > 0.25) | (z > chest - 0.32)   # bare parts of this wardrobe
    if "covered" in flags: can = np.zeros_like(can)          # cloth of the colour of his skin
    skin = ok & ((skin & can) | (hand > 0.6))
    skin = ndimage.binary_opening(skin, iterations=1); skin = ndimage.binary_closing(skin, iterations=2) & ok
    shoe = ok & (z < 0.09)
    up = ok & ~skin & ~shoe & ((z >= hem) | (arm + hand > 0.5)); lo = ok & ~skin & ~shoe & ~up
    M = np.stack([up, lo], -1).astype(np.float32)
    if "plain" in flags:     # no print on the shirt: only its broad folds
        k = up.astype(np.float32); g = lambda a: ndimage.gaussian_filter(a, 16)
        soft = np.dstack([g(im[..., c] * k) for c in range(3)]) / np.maximum(g(k), 1e-3)[..., None]
        im = np.where(up[..., None], soft * 0.75 + 0.25 * np.median(im[up], 0) + 0.08, im)
    # grow into the gutter so that filtering does not lose the edge
    i = ndimage.distance_transform_edt(~ok, return_distances=False, return_indices=True); M = M[i[0], i[1]]
    return ndimage.gaussian_filter(M, (0.6, 0.6, 0)), A, im

def fill(img, ok):
    i = ndimage.distance_transform_edt(~ok, return_distances=False, return_indices=True); return img[i[0], i[1]]

def simplify(P, N, UV, F, target):
    F = np.ascontiguousarray(F.reshape(-1), np.uint32); P32 = np.ascontiguousarray(P, np.float32)
    if len(F) <= target * 3: return F.reshape(-1, 3)
    at = np.ascontiguousarray(np.hstack([N * 0.35, UV]), np.float32); out = np.zeros(len(F), np.uint32)
    n = mo.simplify_with_attributes(out, F, P32, at, np.array([1, 1, 1, 0.6, 0.6], np.float32), target_index_count=int(target) * 3, target_error=0.25)
    return out[:n].reshape(-1, 3)

def pack_avatar(aid, floor, hem, flags, src, dbg):
    prims, bind, par = load_avatar(f"{src}/avatars/{aid}.glb")
    H = 512 if floor else 256                       # atlas 2H x H: body | head over cards
    M, A, im = clothing(prims, hem, flags)
    atlas = np.zeros((H, 2 * H, 4), np.float32); atlas[..., 3] = 1; mask = np.zeros((H // 2, H, 3), np.uint8)
    box = {"body": (0, 0, H, H), "head": (H, 0, H, H * 3 // 4), "opacity": (H, H * 3 // 4, H, H // 4)}
    V = []; lods = [[], []]; base = 0
    for p in prims:
        kind = p["kind"]; x, y, w, h = box[kind]; uv = p["UV"].copy(); mode = "RGBA" if kind == "opacity" else "RGB"
        im4 = np.asarray(p["img"].convert("RGBA"), np.float32) / 255
        if kind == "opacity":     # hair colour into the transparent part, then shrink premultiplied-safe
            okh = im4[..., 3] > 0.5
            rgb = fill(im4[..., :3], okh) if okh.any() else im4[..., :3]
            im4 = np.dstack([rgb, im4[..., 3]])
        small = np.dstack([np.asarray(Image.fromarray((im4[..., c] * 255).astype(np.uint8)).resize((w, h), Image.LANCZOS)) for c in range(4)]) / 255.0
        if kind != "opacity": small[..., 3] = 1
        if kind == "body" and "plain" in flags: small[..., :3] = np.asarray(Image.fromarray((im * 255).clip(0, 255).astype(np.uint8)).resize((w, h), Image.LANCZOS)) / 255.0
        atlas[y:y + h, x:x + w] = small
        if kind == "opacity":     # cards tile past the edge in a few avatars
            uv = np.clip(uv, 0.002, 0.998)
        uv = uv - np.floor(uv.min(0) + 1e-3) if (uv.min() < -0.01 or uv.max() > 1.01) else uv
        e = 0.75 / np.array([w, h]); uv = np.clip(uv, e, 1 - e)
        uv = (uv * [w, h] + [x, y]) / [2 * H, H]
        V.append((p["P"], p["N"], uv, p["J"], p["W"]))
        n = len(p["F"]); want = {"body": (2300, 800), "head": (1500, 480), "opacity": (700, 330)}[kind]
        for k in (0, 1): lods[k].append(simplify(p["P"], p["N"], p["UV"], p["F"], want[k]) + base)
        base += len(p["P"])
    m = np.asarray(Image.fromarray((np.dstack([M, M[..., :1] * 0]) * 255).astype(np.uint8)).resize((H // 2, H // 2), Image.BOX)); mask[:, :H // 2] = m
    P, N, UV, J, W = [np.concatenate([v[k] for v in V]) for k in range(5)]
    F0, F1 = [np.concatenate(l) for l in lods]
    used = np.unique(np.concatenate([F0.ravel(), F1.ravel()])); re = np.full(len(P), -1); re[used] = np.arange(len(used))
    P, N, UV, J, W = P[used], N[used], UV[used], J[used], W[used]; F0, F1 = re[F0], re[F1]
    assert len(P) < 65536
    vb = np.zeros(len(P), [("p", "<i2", 4), ("n", "i1", 4), ("uv", "<u2", 2), ("j", "u1", 4), ("w", "u1", 4)])
    vb["p"][:, :3] = np.round(P * 10000); vb["n"][:, :3] = np.round(N * 127); vb["uv"] = np.round(UV * 65535); vb["j"] = J
    w8 = np.floor(W * 255).astype(int); w8[:, 0] += 255 - w8.sum(1); vb["w"] = w8
    bi = io.BytesIO(); Image.fromarray((atlas[..., :3] * 255).clip(0, 255).astype(np.uint8)).save(bi, "JPEG", quality=88, subsampling=0)
    al = io.BytesIO(); Image.fromarray((atlas[H * 3 // 4:, H:, 3] * 255).astype(np.uint8)).save(al, "PNG", optimize=True)
    mk = io.BytesIO(); Image.fromarray(mask // 16 * 17).save(mk, "PNG", optimize=True)
    # rest pose: offset of a bone in its parent, and inverse bind (game frame)
    off = np.zeros((NB, 3), np.float32); inv = np.zeros((NB, 3, 4), np.float32); rest = np.zeros((NB, 4), np.float32)
    for b in range(NB):
        L = bind[b] if par[b] < 0 else np.linalg.inv(bind[par[b]]) @ bind[b]
        off[b] = L[:3, 3]; rest[b] = m2q(L[:3, :3])[0]; inv[b] = np.linalg.inv(bind[b])[:3]
    if dbg:   # front view painted from the texels: photo, mask
        im2 = np.full((420, 420, 3), 0.9, np.float32); ma = im2.copy(); ok = ~np.isnan(A[..., 0]); c = im
        o = np.argsort(A[..., 0][ok]); Y = A[..., 1][ok][o]; Z = A[..., 2][ok][o]; col = c[ok][o]; mc = np.dstack([M, np.zeros(M.shape[:2])])[ok][o]
        px = (210 - Y * 200).astype(int).clip(0, 418); py = (410 - Z * 200).astype(int).clip(0, 418)
        for dx in (0, 1):
            for dy in (0, 1): im2[py + dy, px + dx] = col; ma[py + dy, px + dx] = mc * 0.7 + 0.3 * col
        for zz in np.arange(0.2, 1.8, 0.2): ma[int(410 - zz * 200), :12] = 0
        ma[int(410 - hem * 200), 380:] = [0, 0, 1]
        Image.fromarray((np.hstack([im2, ma])[:, 60:780] * 255).astype(np.uint8)).save(f"{dbg}/{aid}.png")
    lin = np.where(im <= 0.04045, im / 12.92, ((im + 0.055) / 1.055) ** 2.4) @ [0.2126, 0.7152, 0.0722]; seen = ~np.isnan(A[..., 0])
    grey = [float(lin[seen & (M[..., k] > 0.7)].mean()) for k in (0, 1)]   # how light the garments are in the photo
    blob = [np.array([1 if floor else 0, len(P), F0.size, F1.size, len(bi.getvalue()), len(al.getvalue()), len(mk.getvalue())], "<u4").tobytes(), np.array(grey, "<f4").tobytes(),
            off.astype("<f4").tobytes(), rest.astype("<f4").tobytes(), inv.astype("<f4").tobytes(), vb.tobytes(), F0.astype("<u2").tobytes(), F1.astype("<u2").tobytes(),
            bi.getvalue(), al.getvalue(), mk.getvalue()]
    print(f"{aid}: {len(P)} vertices, {len(F0)}/{len(F1)} triangles, {sum(map(len, blob)) / 1e3:.0f} kB, height {P[:, 2].max():.2f}")
    return blob, par, P[:, 2].max()

# ---------------------------------------------------------------- clips
def load_clip(path):
    """World rotations (game frame) of the bones, bone positions, 30 fps."""
    g, B = glb(path); N = g["nodes"]; an = g["animations"][0]; T = {}
    par, npar, idx = parents(g); nf = max(g["accessors"][s["input"]]["count"] for s in an["samplers"])
    for ch in an["channels"]:
        o = acc(g, B, an["samplers"][ch["sampler"]]["output"]).astype(float)
        T[(ch["target"]["node"], ch["target"]["path"])] = o if len(o) == nf else np.repeat(o[:1], nf, 0)
    W = {}
    def world(i):
        if i in W: return W[i]
        n = N[i]; get = lambda k, d: T.get((i, k), np.repeat(np.array([n.get(k, d)], float), nf, 0))
        M = np.zeros((nf, 4, 4)); M[:, :3, :3] = q2m(get("rotation", [0, 0, 0, 1.0])) * get("scale", [1, 1, 1.0])[:, None]; M[:, :3, 3] = get("translation", [0, 0, 0.0]); M[:, 3, 3] = 1
        W[i] = world(npar[i]) @ M if i in npar else M
        return W[i]
    R = np.stack([rot(G @ world(idx[b])) for b in BONES], 1); X = np.stack([(G @ world(idx[b]))[:, :3, 3] for b in BONES], 1)
    return R, X, par

def turn_to(u, v):
    u = u / np.linalg.norm(u); v = v / np.linalg.norm(v); a = np.cross(u, v); s = np.linalg.norm(a); c = u @ v
    if s < 1e-8: return np.eye(3)
    a /= s; K = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]]); return np.eye(3) + s * K + (1 - c) * K @ K

def subtree(par, b):
    out = [b]
    for i in range(NB):
        p = par[i]
        while p >= 0:
            if p == b: out.append(i); break
            p = par[p]
    return out

class Clip:
    def __init__(s, name, fps, R, X, par): s.name, s.fps, s.R, s.X, s.par = name, fps, R.copy(), X.copy(), par
    def aim(s, f, b, child, d):
        b, child = ID[b], ID[child]; M = turn_to(s.X[f, child] - s.X[f, b], np.asarray(d, float)); s.spin(f, b, M)
    def spin(s, f, b, M):
        o = s.X[f, b].copy()
        for i in subtree(s.par, b): s.R[f, i] = M @ s.R[f, i]; s.X[f, i] = M @ (s.X[f, i] - o) + o
    def reach(s, f, side, target, elbow):
        """Two-bone reach: wrist to target, elbow towards the hint direction."""
        a, m, h = [ID[side + k] for k in ("UpperArm", "Forearm", "Hand")]
        o = s.X[f, a]; l1 = np.linalg.norm(s.X[f, m] - o); l2 = np.linalg.norm(s.X[f, h] - s.X[f, m]); t = np.asarray(target, float) - o
        d = min(np.linalg.norm(t), (l1 + l2) * 0.995); t = t / np.linalg.norm(t); c = (l1 * l1 + d * d - l2 * l2) / (2 * l1 * d); c = np.clip(c, -1, 1)
        e = np.asarray(elbow, float); e = e - t * (e @ t); e /= np.linalg.norm(e); el = o + l1 * (c * t + np.sqrt(1 - c * c) * e)
        s.aim(f, side + "UpperArm", side + "Forearm", el - o); s.aim(f, side + "Forearm", side + "Hand", o + t * d - s.X[f, m])
    def local(s):
        L = np.zeros_like(s.R)
        for b in range(NB): L[:, b] = s.R[:, b] if s.par[b] < 0 else np.swapaxes(s.R[:, s.par[b]], 1, 2) @ s.R[:, b]
        return L
    def data(s, loop=True):
        L = s.local(); n = len(L); q = m2q(L.reshape(-1, 3, 3)).reshape(n, NB, 4); t = s.X[:, 0].copy()
        for i in range(1, n): q[i] *= np.sign((q[i] * q[i - 1]).sum(-1, keepdims=True) + 1e-12)
        k = min(12, n // 4) if loop else 0
        for i in range(k):      # ease the end into the start
            a = 0.5 - 0.5 * np.cos(np.pi * (i + 1) / (k + 1)); j = n - k + i; m = i - k
            q0 = q[0] * np.sign((q[0] * q[j]).sum(-1, keepdims=True) + 1e-12)
            q[j] = (1 - a) * q[j] + a * q0; t[j] = (1 - a) * t[j] + a * t[0]
        q /= np.linalg.norm(q, axis=-1, keepdims=True); t[:, :2] -= t[:, :2].mean(0)
        nm = s.name.encode()[:31].ljust(32, b"\0")
        return [nm, struct.pack("<If", n, s.fps), t.astype("<f4").tobytes(), np.round(q * 32767).astype("<i2").tobytes()]

THINK = {"m": 173, "f": 85}     # frame with the hand at the chin

def build_clips(src):
    out = []; cache = {}
    def get(n):
        if n not in cache: cache[n] = load_clip(f"{src}/clips/{n}.glb")
        return cache[n]
    def cut(name, clip, start, frames, step=2, **k):
        R, X, par = get(clip); sel = np.arange(start, start + frames * step, step); sel = sel[sel < len(R)]
        c = Clip(name, 30.0 / step, R[sel], X[sel], par); out.append(c); return c
    def calmest(clip, frames, step=2):   # quietest window
        X = get(clip)[1]; v = np.abs(np.diff(X[:, [ID["Head"], ID["L Hand"], ID["R Hand"]]], axis=0)).sum((1, 2)); n = frames * step
        if len(v) <= n + 20: return 0
        s = np.convolve(v, np.ones(n), "valid"); return int(np.argmin(s[10:]) + 10)
    for g in "mf":
        # standing on the floor
        for k, src_clip, start in [("idle1", f"{g}-idle-neutral-02", 20), ("idle2", f"{g}-idle-neutral-04", 200),
                                   ("look", f"{g}-idle-look-around-03", 0), ("wait1", f"{g}-idle-waiting-01", 250),
                                   ("talk1", f"{g}-gestic-talk-neutral-0{1 if g == 'm' else 2}", 200), ("talk2", f"{g}-gestic-talk-relaxed-0{1 if g == 'm' else 2}", 300),
                                   ("listen", "m-gestic-listen-neutral-03" if g == "m" else "f-gestic-listen-self-assured-01", 300)]:
            cut(f"{g}-{k}", src_clip, start, 90)
        X = get(f"{g}-documents-note")[1]; cut(f"{g}-note", f"{g}-documents-note", 90, 70)
        cut(f"{g}-photo", f"{g}-take-picture", 60, 45, 2)
        # clapping: longest run with the hands close together
        for i in (1, 2):
            X = get(f"{g}-claphands-0{i}")[1]; d = np.linalg.norm(X[:, ID["L Hand"]] - X[:, ID["R Hand"]], axis=1); near = d < 0.36
            lab_, n = ndimage.label(near); sz = ndimage.sum(near, lab_, range(1, n + 1)); r = np.where(lab_ == 1 + int(np.argmax(sz)))[0]
            a, b = r[0] + 3, r[-1] - 3; c = cut(f"{g}-clap{i}", f"{g}-claphands-0{i}", a, min(b - a, 90), 1)
            print(f"{g}-clap{i}: frames {a}-{b}, hands {d[a:b].min():.2f}..{d[a:b].max():.2f} m")
        # folded arms and both hands on the hips, over the breathing idle
        for k in ("fold", "hips"):
            c = cut(f"{g}-{k}", f"{g}-idle-neutral-02", 40, 90)
            for f in range(len(c.R)):
                sp = c.X[f, ID["Spine2"]]; pv = c.X[f, ID["Pelvis"]]; w = 1.0 if g == "m" else 0.88
                fwd = c.X[f, ID["Neck"]] * 0; fwd[0] = 1; left = c.X[f, ID["L UpperArm"]] - c.X[f, ID["R UpperArm"]]; left[2] = 0; left /= np.linalg.norm(left); fwd = np.cross(left, [0, 0, 1.0])
                sh = 0.5 * (c.X[f, ID["L UpperArm"]] + c.X[f, ID["R UpperArm"]])
                for s_, sg in (("L ", 1), ("R ", -1)):
                    if k == "fold":
                        up = 0.02 if sg > 0 else -0.03
                        t = sh + fwd * (0.245 * w + 0.03 * (sg < 0)) - left * sg * 0.10 * w + np.array([0, 0, -0.29 + up]); c.reach(f, s_, t, left * sg * 0.7 - fwd * 0.05 + np.array([0, 0, -1.0]))
                        c.aim(f, s_ + "Hand", s_ + "Finger2", -left * sg + fwd * -0.35 + np.array([0, 0, 0.25 * (1 if sg > 0 else -0.6)]))
                    else:
                        t = pv + left * sg * 0.205 * w + fwd * 0.03 + np.array([0, 0, 0.10]); c.reach(f, s_, t, left * sg * 1.0 - fwd * 0.75)
                        c.aim(f, s_ + "Hand", s_ + "Finger2", fwd * 0.8 - left * sg * 0.45 + np.array([0, 0, -0.35]))
        # arms in the air, cheering: wave between two heights
        for k, wide in (("up1", 0.34), ("up2", 0.16)):
            c = cut(f"{g}-{k}", f"{g}-idle-neutral-04", 100, 30, 1)
            for f in range(len(c.R)):
                ph = 2 * np.pi * f / 30; sh = 0.5 * (c.X[f, ID["L UpperArm"]] + c.X[f, ID["R UpperArm"]])
                for s_, sg in (("L ", 1), ("R ", -1)):
                    lift = 0.44 + 0.07 * np.sin(ph + (0.6 if sg > 0 else 0)); t = sh + np.array([0.05 + 0.03 * np.cos(ph), sg * (wide + 0.05 * np.sin(ph)), lift])
                    c.reach(f, s_, t, [0.25, sg * 1.0, 0.1]); c.aim(f, s_ + "Hand", s_ + "Finger2", [0.05, sg * (0.25 if wide > 0.2 else 0.05), 1])
        # sitting
        for i, n in enumerate(["idle-neutral-01", "idle-relaxed-01", "idle-neutral-02", "breathe-01"]):
            cl = f"{g}-sit-chair-{n}"; cut(f"{g}-sit{i + 1}", cl, calmest(cl, 40), 40)
        cl = f"{g}-sit-table-idle-neutral-02"; cut(f"{g}-table1", cl, calmest(cl, 90), 90)
        cl = f"{g}-sit-table-idle-neutral-01"; cut(f"{g}-table2", cl, 300, 90)
        # sitting and clapping / cheering: arms of one clip on the seated body of another
        cl = f"{g}-sit-chair-gestic-thoughtful"; cut(f"{g}-think", cl, THINK[g] - 10, 10)
        for nm, top in (("sitclap", f"{g}-clap1"), ("sitfold", f"{g}-fold"), ("sitfilm", f"{g}-photo")):
            s = next(c for c in out if c.name == f"{g}-sit1"); a = next(c for c in out if c.name == top); n = len(a.R)
            c = Clip(f"{g}-{nm}", a.fps, np.repeat(s.R[:1], n, 0), np.repeat(s.X[:1], n, 0), s.par); La = a.local()
            for b in range(NB):
                if BONES[b][2:].startswith(("Clav", "Upper", "Fore", "Hand", "Fing")): c.R[:, b] = np.einsum("nij,njk->nik", c.R[:, c.par[b]], La[:, b])
            out.append(c)
    c = cut("m-crouch", "m-crouch-idle", 20, 80)
    R, X, par = get("m-crouch-idle"); P = next(k for k in out if k.name == "m-photo"); La = P.local(); s = Clip("m-crouchphoto", 15.0, c.R[:40], c.X[:40], par)
    for f in range(40):
        for b in range(NB):
            if BONES[b][2:].startswith(("Clav", "Upper", "Fore", "Hand", "Fing")): s.R[f, b] = s.R[f, par[b]] @ La[f % len(La), b]
    out.append(s)
    return out

def main():
    src, dst = sys.argv[1:3]; dbg = sys.argv[4] if len(sys.argv) > 4 else None
    av = []; par0 = None
    for aid, floor, hem, *flags in AVATARS:
        blob, par, _ = pack_avatar(aid, floor == "floor", float(hem), flags, src, dbg); assert par0 in (None, par); par0 = par; av.append((aid, blob))
    clips = build_clips(src)
    with open(dst, "wb") as f:
        f.write(struct.pack("<4sIII", b"PPL1", NB, len(av), len(clips))); f.write(np.array(par0, "<i4").tobytes())
        for aid, blob in av:
            f.write(aid.encode()[:31].ljust(32, b"\0"));
            for b in blob: f.write(b)
        for c in clips:
            for b in c.data(): f.write(b)
    print(f"{dst}: {len(av)} people, {len(clips)} clips, {os.path.getsize(dst) / 1e6:.1f} MB")

if __name__ == "__main__": main()
