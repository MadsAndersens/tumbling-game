"""The figure's skin as point clouds fixed to the 16 physics segments, for clearance checks of a clip
(is anything under the floor?) and for resting a pose on the floor.

Each vertex of figure/out/gymnast.glb goes with the bone that weighs most on it; helper bones count as the
segment on the body side of their joint (shoulder helpers -> thorax, hip helpers -> pelvis, elbow helpers ->
upper arm, knee helpers -> thigh), toes -> foot, collar bones -> thorax. Rigid per segment, so within about
2 cm of the real skin away from strongly bent joints.

    from surface import Surface
    s = Surface(); z, seg = s.lowest(R, o)            # lowest point (m) and its segment for frames R, o of Body.fk
    python3 surface.py clip.json [--feet]             # lowest point over time; --feet counts the feet too
"""
import os, sys, json, struct
import numpy as np
from paths import SKELETON, OUT
from tumble_body import SEG, S, Body

GLB = os.path.join(os.path.dirname(SKELETON), 'gymnast.glb')
CACHE = OUT + 'surface.npz'
ATTACH = dict(helper_shoulder_l='thorax', helper_shoulder_r='thorax', helper_hip_l='pelvis', helper_hip_r='pelvis',
              helper_elbow_l='upperarm_l', helper_elbow_r='upperarm_r', helper_knee_l='thigh_l', helper_knee_r='thigh_r',
              toe_l='foot_l', toe_r='foot_r', clav_l='thorax', clav_r='thorax')
FEET = (S['foot_l'], S['foot_r'])


def _quat_mat_xyzw(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _load_glb(path, keep=4):
    f = open(path, 'rb')
    f.read(12)
    n, _ = struct.unpack('<I4s', f.read(8)); js = json.loads(f.read(n))
    n, _ = struct.unpack('<I4s', f.read(8)); blob = f.read(n)
    COMP = {5120: 'i1', 5121: 'u1', 5122: 'i2', 5123: 'u2', 5125: 'u4', 5126: 'f4'}
    NUM = dict(SCALAR=1, VEC2=2, VEC3=3, VEC4=4, MAT4=16)

    def acc(i):
        a = js['accessors'][i]; bv = js['bufferViews'][a['bufferView']]
        k = NUM[a['type']]; dt = np.dtype('<' + COMP[a['componentType']])
        off = bv.get('byteOffset', 0) + a.get('byteOffset', 0); stride = bv.get('byteStride', 0) or dt.itemsize * k
        raw = np.frombuffer(blob, np.uint8, count=stride * (a['count'] - 1) + dt.itemsize * k, offset=off)
        if stride == dt.itemsize * k:
            out = raw.view(dt).reshape(a['count'], k)
        else:
            out = np.lib.stride_tricks.as_strided(raw, (a['count'], dt.itemsize * k), (stride, 1)).copy().view(dt).reshape(a['count'], k)
        if a.get('normalized'):
            out = out / float(np.iinfo(dt).max)
        return np.asarray(out, float) if dt.kind == 'f' or a.get('normalized') else np.asarray(out)

    skin = js['skins'][0]; joints = skin['joints']; nodes = js['nodes']
    ibm = acc(skin['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1)
    parent = {c: i for i, nd in enumerate(nodes) for c in nd.get('children', [])}
    world = {}

    def bind(i):                                   # in the physics frame (z up), i.e. below the y-up root node
        if i in world: return world[i]
        nd = nodes[i]; T = np.eye(4)
        T[:3, :3] = _quat_mat_xyzw(nd.get('rotation', [0, 0, 0, 1])); T[:3, 3] = nd.get('translation', [0, 0, 0])
        if parent.get(i) in joints: T = bind(parent[i]) @ T
        world[i] = T
        return T

    clouds = [[] for _ in SEG]
    for prim in js['meshes'][0]['primitives']:
        at = prim['attributes']
        v = acc(at['POSITION']); jn = acc(at['JOINTS_0']).astype(int); w = acc(at['WEIGHTS_0'])
        top = jn[np.arange(len(v)), w.argmax(1)]
        vh = np.c_[v, np.ones(len(v))]
        for j in np.unique(top):
            name = nodes[joints[j]]['name']; seg = ATTACH.get(name, name)
            m = top == j
            local = (ibm[j] @ vh[m].T).T                                   # in the bone's own frame
            inbind = (bind(joints[j]) @ local.T).T                         # in the physics frame, bind pose
            sb = [k for k in joints if nodes[k]['name'] == seg][0]
            clouds[S[seg]].append((np.linalg.inv(bind(sb)) @ inbind.T).T[:, :3])
    out = []
    for c in clouds:
        c = np.concatenate(c)
        out.append(np.ascontiguousarray(c[::keep]) if len(c) > 4000 else c)     # contiguous, as the cache gives them: a strided array is multiplied by another routine, and the last bit can differ
    return out


class Surface:
    def __init__(self):
        if os.path.exists(CACHE) and os.path.getmtime(CACHE) > os.path.getmtime(GLB):
            z = np.load(CACHE); self.pts = [np.asarray(z['s%d' % i], float) for i in range(16)]
        else:
            self.pts = _load_glb(GLB); os.makedirs(OUT, exist_ok=True)
            np.savez_compressed(CACHE, **{'s%d' % i: p for i, p in enumerate(self.pts)})   # (as computed: a rebuild gives the same numbers with or without the cache)

    def world(self, R, o, seg):
        return o[seg] + self.pts[seg] @ R[seg].T

    def lowest(self, R, o, segs=None, feet=False):
        """(lowest z, segment index) over the given segments (default: all but the feet)."""
        best = (9.0, -1)
        for s in (segs if segs is not None else range(16)):
            if not feet and segs is None and s in FEET: continue
            z = (self.pts[s] @ R[s, 2]).min() + o[s, 2]
            if z < best[0]: best = (float(z), s)
        return best


if __name__ == '__main__':
    B = Body(); sf = Surface()
    print('points per segment:', {SEG[i]: len(p) for i, p in enumerate(sf.pts)})
    if len(sys.argv) > 1 and sys.argv[1].endswith('.json'):
        c = json.load(open(sys.argv[1])); worst = (9, 0, -1)
        for f in c['frames']:
            R, o = B.fk(np.array(f['p']), np.array(f['q']), f['a'])
            z, s = sf.lowest(R, o, feet='--feet' in sys.argv)
            z -= f.get('floor', 0.0) if '--floor' in sys.argv else 0.0
            if z < worst[0]: worst = (z, f['t'], s)
        print('%s: lowest point %.3f m at %.3f s (%s)' % (c.get('clip', '?'), worst[0], worst[1], SEG[worst[2]]))
    else:
        R, o = B.fk(np.array([0, 0, 0.887]), np.array([1., 0, 0, 0]), np.zeros((16, 3)))
        print('standing, arms down: lowest of all %.3f (%s), without the feet %.3f (%s)' % (*[(z, SEG[s]) for z, s in [sf.lowest(R, o, feet=True)]][0], *[(z, SEG[s]) for z, s in [sf.lowest(R, o)]][0]))
        for i, p in enumerate(sf.pts):
            print('  %-11s x %.3f..%.3f  y %.3f..%.3f  z %.3f..%.3f' % (SEG[i], p[:, 0].min(), p[:, 0].max(), p[:, 1].min(), p[:, 1].max(), p[:, 2].min(), p[:, 2].max()))
