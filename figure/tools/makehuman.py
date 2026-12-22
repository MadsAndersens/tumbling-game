"""Load the MakeHuman base mesh (CC0, see assets/makehuman/README.md) and apply macro targets.
MakeHuman units are decimetres, y up, facing +z. Returned in metres in the physics frame
(x forward, y left, z up): x = z_mh, y = x_mh, z = y_mh."""
import os
import numpy as np

ASSETS = os.path.join(os.path.dirname(__file__), "..", "assets", "makehuman")

def load_obj(path, uv=False):
    V, VT, faces, ftex, groups, g = [], [], [], [], [], None
    for line in open(path):
        if line.startswith("v "):
            V.append([float(x) for x in line.split()[1:4]])
        elif line.startswith("vt "):
            VT.append([float(x) for x in line.split()[1:3]])
        elif line.startswith("g "):
            g = line.split()[1]
        elif line.startswith("f "):
            tok = line.split()[1:]
            faces.append([int(t.split("/")[0]) - 1 for t in tok])
            ftex.append([int(t.split("/")[1]) - 1 if "/" in t and t.split("/")[1] else -1 for t in tok])
            groups.append(g)
    if uv:
        return np.array(V), faces, groups, np.array(VT), ftex
    return np.array(V), faces, groups

def load_target(path, n):
    d = np.zeros((n, 3))
    for line in open(path):
        if line.startswith("#") or not line.strip(): continue
        p = line.split(); d[int(p[0])] = [float(x) for x in p[1:4]]
    return d

def to_physics(V):
    return np.c_[V[:, 2], V[:, 0], V[:, 1]] * 0.1

# Athletic detail targets from MakeHuman 2 (CC0, assets/makehuman/mh2_targets): name -> weight.
# Chosen by eye against Worlds 2025/2026 footage: a compact power tumbler, broad lats and
# shoulders, defined arms and calves, flat stomach, thick neck; lean, not a bodybuilder.
ATHLETE = {
    "male-young-averagemuscle-minweight-ideal": 0.6,   # ideal proportions
    "bodyshapes-elvs-man-invert-triangle": 0.8,        # V: broad shoulders and back over narrow hips
    "torso-muscle-dorsi-incr": 0.8, "torso-muscle-pectoral-incr": 0.15, "torso-vshape-incr": 0.8,
    "torso-scale-horiz-incr": 0.3, "torso-scale-depth-decr": 0.2, "hip-scale-horiz-decr": 0.3,
    "breast-point-decr": 1.0, "nipple-point-decr": 0.8, "breast-volume-vert-up": 0.5,   # flat, hard chest
    "stomach-pregnant-decr": 0.8, "stomach-tone-incr": 0.8, "buttocks-volume-incr": 0.0, "pelvis-tone-incr": 0.6,
    "neck-scale-horiz-incr": 0.7, "neck-scale-depth-incr": 0.5, "neck-scale-vert-decr": 1.0, "neck-trans-backward": 0.6,
    "head-square": 0.3, "head-fat-decr": 0.35, "chin-width-incr": 0.4, "chin-bones-incr": 0.4,
    **{f"{s}-{t}": w for s in "lr" for t, w in (("upperarm-muscle-incr", 0.9), ("upperarm-fat-decr", 0.7),
        ("upperarm-shoulder-muscle-incr", 0.5), ("lowerarm-muscle-incr", 0.7), ("lowerarm-fat-decr", 0.6),
        ("upperleg-muscle-incr", 0.9), ("upperleg-fat-decr", 0.7), ("lowerleg-muscle-incr", 1.0), ("lowerleg-fat-decr", 0.5))},
}
MUSCLE = 0.85
# Visual girth on top of the mass calibration (mesh mass = de Leva mass x girth^2). The
# physics uses average-male de Leva fractions; an elite power tumbler carries more of his
# mass in the shoulders, arms and legs than that. QA v4: "a slim teenager". Mads allows
# shying away from strict realism where it looks wrong; the physics masses are unchanged.
VIS_GIRTH = {"upperarm": 1.26, "forearm": 1.16, "hand": 1.0, "thorax": 1.10, "abdomen": 0.95, "pelvis": 0.96,
             "head": 1.12, "thigh": 1.10, "shank": 1.20, "foot": 0.92}
import json as _json
if os.environ.get("FIG_SHAPE"):      # experiments: {"ATHLETE": {...}, "MUSCLE": x, "VIS_GIRTH": {...}}
    _o = _json.loads(os.environ["FIG_SHAPE"])
    ATHLETE.update(_o.get("ATHLETE", {})); MUSCLE = _o.get("MUSCLE", MUSCLE); VIS_GIRTH.update(_o.get("VIS_GIRTH", {}))

def build(muscle=0.7, weight=0.0, extras=None, uv=False):
    """Young male; muscle in [0,1] (0.5 average, 1 max), weight 0 (min) or 0.5 (average).
    extras: {mh2 target name: weight}. uv=True also returns (VT, per-face texture indices)."""
    V, faces, groups, VT, ftex = load_obj(os.path.join(ASSETS, "base.obj"), uv=True)
    n = len(V)
    t = lambda name: load_target(os.path.join(ASSETS, name + ".target"), n)
    m = (muscle - 0.5) / 0.5                     # 0 = average, 1 = max muscle
    w = (0.5 - weight) / 0.5                     # 0 = average, 1 = min weight
    D = ((1 - m) * (1 - w) * t("universal-male-young-averagemuscle-averageweight")
         + m * (1 - w) * t("universal-male-young-maxmuscle-averageweight")
         + (1 - m) * w * t("universal-male-young-averagemuscle-minweight")
         + m * w * t("universal-male-young-maxmuscle-minweight"))
    V = V + D
    for name, wt in (extras or {}).items():
        V = V + wt * load_target(os.path.join(ASSETS, "mh2_targets", name + ".target"), n)
    joints = {}
    for f, g in zip(faces, groups):
        if g and g.startswith("joint-"): joints.setdefault(g[6:], set()).update(f)
    joints = {k: to_physics(V[sorted(v)]).mean(0) for k, v in joints.items()}
    body = [f for f, g in zip(faces, groups) if g == "body"]
    body_t = [t for t, g in zip(ftex, groups) if g == "body"]
    eyes = {s: to_physics(V[sorted({i for f, g in zip(faces, groups) if g == f"helper-{s}-eye" for i in f})]) for s in "lr"}
    if uv:
        return to_physics(V), body, joints, eyes, VT, body_t
    return to_physics(V), body, joints, eyes
