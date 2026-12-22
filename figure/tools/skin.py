"""Procedural skin maps for the MakeHuman body (UV set of hm08), baked per texel.

Outputs (glTF v4 contract agreed with the game thread):
  baseColor RGBA: sRGB albedo, alpha = subsurface/thickness mask (1 = thin, light passes:
                  ears, nose, fingers, toes), material alphaMode stays OPAQUE.
  normal:         tangent space, OpenGL (green up): muscle definition (high-pass of a more
                  defined MakeHuman shape) + skin micro-relief + knuckle creases.
  ORM:            R = ambient occlusion, G = roughness, B = metallic (0).

Colours and amplitudes are by eye against the Worlds 2025/2026 footage (light-skinned
male athlete under arena light). Feature positions are relative to landmarks found on
the fitted mesh (eye centres, nose tip), so they follow the body if its shape changes.
"""
import numpy as np
from scipy.spatial import cKDTree
from bake import fbm, vnoise, cells, smoothstep, height_to_normal, linear_to_srgb


def srgb2lin(c):
    c = np.asarray(c, float)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


SKIN_BASE = srgb2lin([0.83, 0.63, 0.51])      # light, slightly tanned
SKIN_RED = srgb2lin([0.84, 0.54, 0.48])       # flushed (knees, elbows, knuckles, cheeks)
SKIN_PALE = srgb2lin([0.90, 0.76, 0.68])      # palms and soles
LIP = srgb2lin([0.72, 0.47, 0.43])
BROW = srgb2lin([0.16, 0.10, 0.07])
STUBBLE = srgb2lin([0.52, 0.42, 0.38])
NAIL = srgb2lin([0.88, 0.72, 0.66])
HAIR_FINE = srgb2lin([0.40, 0.28, 0.20])


def landmarks(V, W16, segs, eyes_w):
    """Face/hand landmarks on the fitted bind-pose mesh (physics frame, x forward, z up)."""
    names = [s["name"] for s in segs]
    head = segs[names.index("head")]
    L = (V - head["o"]) @ head["R"]
    hv = W16[:, names.index("head")] > 0.5
    mid = hv & (np.abs(L[:, 1]) < 0.004)
    nose = L[np.argmax(np.where(mid, L[:, 0], -1))]
    eye = (eyes_w["l"][0] - head["o"]) @ head["R"]
    lm = {"nose": nose, "eye": eye, "eye_r": eyes_w["l"][1]}
    # hands: palm side = the side the relaxed fingers curl towards
    for sd in "lr":
        hs = segs[names.index("hand_" + sd)]
        Lh = (V - hs["o"]) @ hs["R"]
        sel = W16[:, names.index("hand_" + sd)] > 0.5
        P = Lh[sel]
        c = P.mean(0); U, S, Vt = np.linalg.svd(P - c, full_matrices=False)
        axis = Vt[0] if (P @ Vt[0]).mean() > 0 else -Vt[0]          # wrist -> fingers
        if (P @ axis).max() < -(P @ axis).min(): axis = -axis
        thin = Vt[2]
        s = (P - c) @ axis
        tips = s > np.percentile(s, 85)
        palm = thin if ((P[tips] - c) @ thin).mean() > 0 else -thin
        lm["hand_" + sd] = dict(axis=axis, palm=palm, c=c, len=s.max())
    return lm


def body_maps(bk, V, N, W16, segs, eyes_w, hp, ao, thick, size):
    """bk: bake.Bake of the body. Per-vertex inputs: W16 (n,16) physics-bone weights,
    hp (n,) muscle-definition height (m), ao (n,) ambient occlusion [0..1], thick (n,) m."""
    names = [s["name"] for s in segs]
    idx = {n: i for i, n in enumerate(names)}
    P, Nt = bk.P, bk.N
    w = bk.interp(W16)                       # texel bone weights
    own = w.argmax(1)
    lm = landmarks(V, W16, segs, eyes_w)
    head = segs[idx["head"]]
    Lh = (P - head["o"]) @ head["R"]
    Nh = Nt @ head["R"]
    k = len(P)

    # ---------------- albedo
    blot = fbm(P, 7.0, 3, seed=1)            # broad colour variation
    mott = fbm(P, 90.0, 3, seed=2)           # fine mottling
    C = np.tile(SKIN_BASE, (k, 1))
    C *= (1 + 0.05 * blot + 0.025 * mott)[:, None]
    red = 0.18 * smoothstep(0.1, 0.8, fbm(P, 4.0, 2, seed=3))   # broad blotchy redness
    def near(seg, centre, r):
        s = segs[idx[seg]]; d = np.linalg.norm((P - s["o"]) @ s["R"] - centre, axis=1)
        return smoothstep(r, 0.3 * r, d)
    # knees (front of the knee joint), elbows (back), heels, knuckles
    for sd in "lr":
        sh = segs[idx["shank_" + sd]]
        Lk = (P - sh["o"]) @ sh["R"]
        red += 0.45 * smoothstep(0.07, 0.0, np.linalg.norm(Lk - [0.045, 0, -0.01], axis=1)) * (own == idx["shank_" + sd]) \
             + 0.35 * smoothstep(0.06, 0.0, np.linalg.norm(Lk - [0.04, 0, 0.03], axis=1)) * (own == idx["thigh_" + sd])
        fo = segs[idx["forearm_" + sd]]
        Le = (P - fo["o"]) @ fo["R"]
        red += 0.40 * smoothstep(0.05, 0.0, np.linalg.norm(Le - [-0.03, 0, 0.0], axis=1))
        h = lm["hand_" + sd]; hs = segs[idx["hand_" + sd]]
        Lhd = (P - hs["o"]) @ hs["R"] - h["c"]
        s_ax = Lhd @ h["axis"]; s_pl = Lhd @ h["palm"]
        onhand = w[:, idx["hand_" + sd]]
        palm = onhand * smoothstep(-0.002, 0.006, s_pl) * smoothstep(-0.02, 0.0, (Nt @ hs["R"]) @ h["palm"])
        C = C * (1 - 0.8 * palm[:, None]) + 0.8 * palm[:, None] * SKIN_PALE
        dors = onhand * (1 - palm)
        red += 0.35 * dors * np.exp(-((s_ax - 0.18 * h["len"]) / (0.12 * h["len"])) ** 2)   # knuckles
        red += 0.25 * onhand * smoothstep(0.75 * h["len"], h["len"], s_ax + h["c"] @ h["axis"] * 0)  # finger tips
        # nails: dorsal side of the last ~1 cm of each finger (local extremities), found on
        # the vertices (texels are too many for the neighbour search) and interpolated
        selv = np.nonzero(W16[:, idx["hand_" + sd]] > 0.5)[0]
        nm = np.zeros(len(V))
        if len(selv):
            Lv = (V[selv] - hs["o"]) @ hs["R"] - h["c"]
            Nv = (N[selv] @ hs["R"])
            d0 = np.linalg.norm(Lv, axis=1)
            nb = cKDTree(Lv).query_ball_point(Lv, 0.018)
            dmax = np.array([d0[j].max() for j in nb])
            nm[selv] = smoothstep(0.011, 0.006, dmax - d0) * smoothstep(0.2, 0.6, -(Nv @ h["palm"]))
        nail = bk.interp(nm)[:, 0]
        C = C * (1 - nail[:, None]) + nail[:, None] * NAIL
        ft = segs[idx["foot_" + sd]]
        Lf = (P - ft["o"]) @ ft["R"]
        sole = (own == idx["foot_" + sd]) * smoothstep(-0.2, -0.6, Nt[:, 2])
        C = C * (1 - 0.7 * sole[:, None]) + 0.7 * sole[:, None] * SKIN_PALE
        red += 0.3 * (own == idx["foot_" + sd]) * smoothstep(0.05, 0.0, np.linalg.norm(Lf - [-0.03, 0, -0.05], axis=1))
    # face
    nose, eye = lm["nose"], lm["eye"]
    ez = eye[2]
    onh = w[:, idx["head"]]
    front = smoothstep(0.0, 0.4, Nh[:, 0]) * onh
    y, z = Lh[:, 1], Lh[:, 2]
    red += front * 0.35 * smoothstep(0.022, 0.0, np.linalg.norm(np.c_[np.abs(y) - 0.045, z - (nose[2] + 0.004)], axis=1))   # cheeks
    red += onh * 0.35 * smoothstep(0.018, 0.0, np.linalg.norm(Lh - nose, axis=1))                                          # nose tip
    ears = onh * smoothstep(0.055, 0.068, np.abs(y)) * smoothstep(0.08, 0.04, np.abs(Lh[:, 0] - 0.03))
    red += 0.35 * ears
    lipc = np.array([nose[2] - 0.024, 0.0])
    lip = front * smoothstep(1.0, 0.75, np.sqrt((y / 0.024) ** 2 + ((z - lipc[0]) / 0.0095) ** 2)) * smoothstep(nose[0] - 0.03, nose[0] - 0.012, Lh[:, 0])
    # stubble shadow: jaw, chin, upper lip; fades up the cheeks and down the neck
    jaw = onh * smoothstep(nose[2] - 0.003, nose[2] - 0.02, z) * smoothstep(-0.25, 0.1, Nh[:, 0]) * smoothstep(0.065, 0.05, np.abs(y))
    jaw = np.maximum(jaw, onh * smoothstep(nose[2] + 0.025, nose[2] - 0.01, z) * smoothstep(0.035, 0.055, np.abs(y)) * smoothstep(0.065, 0.055, np.abs(y)) * smoothstep(0.0, 0.3, Nh[:, 0] + 0.2))
    jaw *= (1 - lip) * (0.75 + 0.25 * vnoise(P, 900, 7))
    C = C * (1 - 0.35 * jaw[:, None]) + 0.35 * jaw[:, None] * STUBBLE
    # brows: tapered bands above the eyes, made of short angled hair strokes
    ay = np.abs(y)
    t = np.clip((ay - 0.010) / 0.048, 0, 1)                  # 0 medial -> 1 lateral
    zc = ez + 0.019 + 0.006 * np.sin(np.pi * np.clip(t * 1.1, 0, 1)) - 0.004 * t
    half = 0.0055 * (1 - 0.55 * t)
    band = smoothstep(half + 0.0015, half - 0.001, np.abs(z - zc)) * smoothstep(0.0, 0.05, t) * smoothstep(1.0, 0.92, t)
    strokes = 0.5 + 0.5 * vnoise(np.c_[ay * 0.4 + z * 1.0, z * 0.25 - ay, Lh[:, 0]], 1800, 11)
    brow = front * band * smoothstep(0.35, 0.75, strokes * 0.6 + 0.4 * band)
    C = C * (1 - 0.85 * brow[:, None]) + 0.85 * brow[:, None] * BROW
    # scalp shadow: very short hair below and around the cap edge (the cap feathers into it)
    from shape import hairline_z
    hz = hairline_z(Lh)
    below = hz - z
    scalp = onh * smoothstep(0.024, 0.0, below) * (0.75 + 0.25 * vnoise(P, 1500, 13))
    scalp *= 1 - smoothstep(0.0, 0.3, Nh[:, 0] - 0.7)     # not over the forehead's front-most skin
    C = C * (1 - 0.7 * scalp[:, None]) + 0.7 * scalp[:, None] * BROW
    # eyelid crease / eye socket slightly darker and redder
    eyed = np.linalg.norm(np.c_[ay - abs(eye[1]), z - ez], axis=1)
    sock = front * smoothstep(0.022, 0.012, eyed) * smoothstep(0.004, 0.012, eyed)
    C *= (1 - 0.10 * sock)[:, None]
    red += 0.15 * sock
    # redness, then lips over it
    red = np.clip(red, 0, 1)
    C = C * (1 - red[:, None]) + red[:, None] * SKIN_RED * (C / SKIN_BASE)
    C = C * (1 - lip[:, None]) + lip[:, None] * LIP * (1 + 0.04 * mott[:, None])
    # fine body hair on forearms and shins (low contrast, along the limb)
    hair = np.zeros(k)
    for seg, amt in (("forearm", 0.55), ("shank", 0.8), ("thigh", 0.35)):
        for sd in "lr":
            s = segs[idx[seg + "_" + sd]]
            Ls = (P - s["o"]) @ s["R"]
            st = vnoise(Ls * np.array([1.0, 1.0, 0.08]), 2600, 21 + len(seg))
            hair += amt * (own == idx[seg + "_" + sd]) * smoothstep(0.55, 0.85, st)
    C = C * (1 - 0.30 * hair[:, None]) + 0.30 * hair[:, None] * HAIR_FINE
    # a few moles / freckles
    mole = smoothstep(0.10, 0.04, cells(P, 22.0, 31)) * smoothstep(0.55, 0.9, vnoise(P, 22.0, 33))
    C = C * (1 - 0.55 * mole[:, None]) + 0.55 * mole[:, None] * srgb2lin([0.42, 0.28, 0.20])

    # ---------------- subsurface / thickness mask
    thick_t = bk.interp(thick)[:, 0]
    sss = smoothstep(0.07, 0.012, thick_t)
    sss = np.maximum(sss, 0.9 * ears)
    sss = np.maximum(sss, 0.6 * lip)

    # ---------------- roughness and occlusion
    rough = 0.50 + 0.04 * fbm(P, 30, 2, seed=41)
    tz = front * smoothstep(0.03, 0.0, np.abs(y)) * smoothstep(nose[2] - 0.01, nose[2] + 0.01, z)
    rough -= 0.08 * tz                                          # oilier T-zone
    rough = rough * (1 - lip) + 0.36 * lip
    rough += 0.10 * hair + 0.06 * jaw + 0.08 * brow
    for sd in "lr":
        rough += 0.08 * w[:, idx["hand_" + sd]] + 0.08 * w[:, idx["foot_" + sd]]
    occ = bk.interp(ao)[:, 0]
    # ---------------- height (normal map): muscle definition + micro relief + creases
    H = 0.55 * bk.interp(hp)[:, 0]
    micro = 0.00004 * fbm(P, 1400, 2, seed=51) + 0.00003 * (cells(P, 900, 52) - 0.5)
    micro *= (1 + 1.5 * onh)
    H += micro
    # knuckle creases (dorsal, across the finger joints) and palm lines
    for sd in "lr":
        h = lm["hand_" + sd]; hs = segs[idx["hand_" + sd]]
        Lhd = (P - hs["o"]) @ hs["R"] - h["c"]
        s_ax = Lhd @ h["axis"]
        onhand = w[:, idx["hand_" + sd]]
        for f in (0.44, 0.62, 0.80):
            H -= onhand * 0.00025 * np.exp(-((s_ax - f * h["len"]) / 0.0012) ** 2) * (0.6 + 0.4 * vnoise(P, 600, 60))
    # skin over the knees and elbows folds slightly
    for sd in "lr":
        sh = segs[idx["shank_" + sd]]
        Lk = (P - sh["o"]) @ sh["R"]
        H -= 0.00015 * smoothstep(0.05, 0.0, np.linalg.norm(Lk - [0.05, 0, 0.0], axis=1)) * (0.5 + 0.5 * np.sin(Lk[:, 2] * 900 + 3 * vnoise(P, 200, 61)))

    # ---------------- images
    albedo = bk.image(linear_to_srgb(np.clip(C, 0, 1)))
    alpha = bk.image(sss)[..., 0]
    Himg = bk.image(H)[..., 0]
    mpt = bk.image(bk.mpt)[..., 0]
    nrm = height_to_normal(Himg, mpt)
    orm = np.dstack([bk.image(occ)[..., 0], bk.image(np.clip(rough, 0.2, 0.9))[..., 0], np.zeros((size, size))])
    return np.dstack([albedo, alpha]), nrm, orm
