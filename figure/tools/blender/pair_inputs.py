#!/usr/bin/env python3
"""sha256 of what out/gymnast.glb + shoulder_correction.bin are made from (build.sh), so make_all.sh can
tell when the pair is stale without tripping on things the pair doesn't use (the preview clips embedded in
the plain glb, the old offset-shell kit).

Hashes: the plain glb's body POSITION, JOINTS_0, WEIGHTS_0, triangles and hidden faces; skeleton.json;
shape.py (KIT), cloth.py, make_figure.py's kit_regions(); every file in tools/blender (scripts and clips).
    pair_inputs.py <plain glb> <skeleton.json>"""
import hashlib, os, re, sys
here = os.path.dirname(os.path.abspath(__file__)); tools = os.path.dirname(here)
sys.path.insert(0, here)
from game_skin import read_glb, accessor, primitives

def main(glb, skeleton):
    h = hashlib.sha256()
    g, b = read_glb(glb); p = primitives(g)["body"]
    idx = [p["attributes"][k] for k in ("POSITION", "JOINTS_0", "WEIGHTS_0")] + [p["indices"]]
    if "hidden_faces_accessor" in p.get("extras", {}): idx.append(p["extras"]["hidden_faces_accessor"])
    for i in idx:
        h.update(accessor(g, b, i).tobytes())
    src = open(os.path.join(tools, "make_figure.py")).read()
    m = re.search(r"^def kit_regions\(.*?(?=^\S)", src, re.S | re.M)
    h.update(m.group(0).encode())
    files = [skeleton, os.path.join(tools, "shape.py"), os.path.join(tools, "cloth.py")]
    for root, _, fs in sorted(os.walk(here)):
        files += [os.path.join(root, f) for f in sorted(fs) if not f.endswith(".pyc")]
    for f in files:
        h.update(os.path.relpath(f, tools).encode()); h.update(open(f, "rb").read())
    print(h.hexdigest())

if __name__ == "__main__":
    main(*sys.argv[1:3])
