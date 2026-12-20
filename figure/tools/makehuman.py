"""Load the MakeHuman base mesh (CC0, see assets/makehuman/README.md) and apply macro targets.
MakeHuman units are decimetres, y up, facing +z. Returned in metres in the physics frame
(x forward, y left, z up): x = z_mh, y = x_mh, z = y_mh."""
import os
import numpy as np

ASSETS = os.path.join(os.path.dirname(__file__), "..", "assets", "makehuman")

def load_obj(path):
    V, faces, groups, g = [], [], [], None
    for line in open(path):
        if line.startswith("v "):
            V.append([float(x) for x in line.split()[1:4]])
        elif line.startswith("g "):
            g = line.split()[1]
        elif line.startswith("f "):
            idx = [int(t.split("/")[0]) - 1 for t in line.split()[1:]]
            faces.append(idx); groups.append(g)
    return np.array(V), faces, groups

def load_target(path, n):
    d = np.zeros((n, 3))
    for line in open(path):
        if line.startswith("#") or not line.strip(): continue
        p = line.split(); d[int(p[0])] = [float(x) for x in p[1:4]]
    return d

def to_physics(V):
    return np.c_[V[:, 2], V[:, 0], V[:, 1]] * 0.1

def build(muscle=0.7, weight=0.0):
    """Young male; muscle in [0,1] (0.5 average, 1 max), weight 0 (min) or 0.5 (average)."""
    V, faces, groups = load_obj(os.path.join(ASSETS, "base.obj"))
    n = len(V)
    t = lambda name: load_target(os.path.join(ASSETS, name + ".target"), n)
    m = (muscle - 0.5) / 0.5                     # 0 = average, 1 = max muscle
    w = (0.5 - weight) / 0.5                     # 0 = average, 1 = min weight
    D = ((1 - m) * (1 - w) * t("universal-male-young-averagemuscle-averageweight")
         + m * (1 - w) * t("universal-male-young-maxmuscle-averageweight")
         + (1 - m) * w * t("universal-male-young-averagemuscle-minweight")
         + m * w * t("universal-male-young-maxmuscle-minweight"))
    V = V + D
    joints = {}
    for f, g in zip(faces, groups):
        if g and g.startswith("joint-"): joints.setdefault(g[6:], set()).update(f)
    joints = {k: to_physics(V[sorted(v)]).mean(0) for k, v in joints.items()}
    body = [f for f, g in zip(faces, groups) if g == "body"]
    eyes = {s: to_physics(V[sorted({i for f, g in zip(faces, groups) if g == f"helper-{s}-eye" for i in f})]) for s in "lr"}
    return to_physics(V), body, joints, eyes
