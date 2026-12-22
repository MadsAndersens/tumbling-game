#!/usr/bin/env python3
"""Build the pose tool's data files from the figure glb and passes dumped by export_motion.

usage: build_data.py <passes dir> <real athlete json> <web dir>
Writes figure.json (rig + mesh, base64), body.webp / singlet.webp / shorts.webp + normal maps, motions.json.
"""
import base64, hashlib, io, json, os, struct, sys
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
FIG = os.path.join(HERE, '../../figure/out')
passes, real_path, web = sys.argv[1:4]

# ---------------------------------------------------------------- figure
raw = open(f'{FIG}/gymnast.glb', 'rb').read()
n = struct.unpack('<I', raw[12:16])[0]
g = json.loads(raw[20:20 + n])
blob = raw[28 + n:]
TYPES = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NC = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


def acc(i):
    a = g['accessors'][i]
    v = g['bufferViews'][a['bufferView']]
    t, c = TYPES[a['componentType']], NC[a['type']]
    assert not v.get('byteStride') or v['byteStride'] == t().nbytes * c
    o = v.get('byteOffset', 0) + a.get('byteOffset', 0)
    return np.frombuffer(blob, t, a['count'] * c, o).reshape(a['count'], c)


def b64(a):
    return base64.b64encode(a.tobytes()).decode()


def image(tex, size, name, mode='RGB'):
    v = g['bufferViews'][g['images'][g['textures'][tex]['source']]['bufferView']]
    o = v.get('byteOffset', 0)
    im = Image.open(io.BytesIO(blob[o:o + v['byteLength']])).convert(mode)
    im.resize((size, size * im.height // im.width), Image.LANCZOS).save(f'{web}/{name}.webp', quality=86)


# glb joints -> bone number of bone_pose.hpp (names are in that order in the skin)
prims = []
for p in g['meshes'][0]['primitives']:
    at = p['attributes']
    mat = g['materials'][p['material']]
    pos, nor = acc(at['POSITION']), acc(at['NORMAL'])
    pos = np.c_[pos[:, 0], -pos[:, 2], pos[:, 1]]      # glTF Y-up -> physics Z-up
    nor = np.c_[nor[:, 0], -nor[:, 2], nor[:, 1]]
    w = acc(at['WEIGHTS_0']).astype(np.float64)
    if w.max() > 1.5:
        w /= np.iinfo(acc(at['WEIGHTS_0']).dtype).max
    lo, hi = pos.min(0), pos.max(0)
    prims.append(dict(
        name=mat['name'], count=len(pos), lo=lo.tolist(), hi=hi.tolist(),
        pos=b64(np.round((pos - lo) / (hi - lo) * 65535).astype(np.uint16)),
        nor=b64(np.round(nor * 127).astype(np.int8)),
        uv=b64(acc(at['TEXCOORD_0']).astype(np.float32)),
        joints=b64(acc(at['JOINTS_0']).astype(np.uint8)),
        weights=b64(np.round(w * 255).astype(np.uint8)),
        index=b64(acc(p['indices']).astype(np.uint32))))
    big = mat['name'] == 'body'
    image(mat['pbrMetallicRoughness']['baseColorTexture']['index'], 2048 if big else 512, mat['name'])
    image(mat['normalTexture']['index'], 2048 if big else 512, mat['name'] + '_n')
names = [g['nodes'][j]['name'] for j in g['skins'][0]['joints']]
skel = json.load(open(f'{FIG}/skeleton.json'))
assert names[:16] == [s['name'] for s in skel['segments']], names
assert names[24:] == ['toe_l', 'toe_r', 'clav_l', 'clav_r'], names
json.dump(dict(skeleton=skel, bones=names, prims=prims), open(f'{web}/figure.json', 'w'))

# ---------------------------------------------------------------- motions
HANDS, FEET = 3, 12
# clip name, title, pass file, element index, seconds kept after the landing
CLIPS = [('round_off', 'Round-off', 'p_dbt', 0, 0), ('whip', 'Whip', 'p_dbt', 3, 0),
         ('back_handspring', 'Flic-flac', 'p_back_layout', 1, 0), ('back_tuck', 'Back tuck', 'p_back_tuck', 2, .5),
         ('back_layout', 'Layout', 'p_back_layout', 2, .5), ('full_twist', 'Full twist', 'p_full_twist', 2, .5),
         ('double_full', 'Double full', 'p_double_full', 2, .5),
         ('double_back_tuck', 'Double back', 'p_dbt', 7, .5)]


def intervals(on, gap):
    """[first, last] frame runs of a contact flag, with gaps up to `gap` frames closed."""
    out = []
    for i in np.flatnonzero(on):
        if out and i - out[-1][1] <= gap + 1:
            out[-1][1] = int(i)
        else:
            out.append([int(i), int(i)])
    return out


real = json.load(open(real_path))['frames']
# contact start, contact end, next landing of the real athlete (animation-from-video measurements)
REAL = {'whip': (.42, .55, .95), 'double_back_tuck': (.21, .39, 1.57)}

out = []
for name, title, pf, el, tail in CLIPS:
    d = json.load(open(f'{passes}/{pf}.json'))
    fr = d['frames']
    t = np.array([f['t'] for f in fr])
    sk = np.array([f['skill'] for f in fr])
    i0 = int(np.flatnonzero(sk == el)[0])
    land = int(np.flatnonzero(sk == el + 1)[0])
    i1 = int(np.searchsorted(t, t[land] + tail))      # a linking skill ends on the frame it lands
    sel = fr[i0:i1 + 1]
    # the new element starts with the first contact inside the step, reported on that frame
    c = np.array([f['c'] for f in sel])
    t0, x0, y0 = sel[0]['t'], sel[0]['p'][0], 0
    limb = {}
    for k, bit in (('hand_l', 1), ('hand_r', 2), ('foot_l', 4), ('foot_r', 8)):
        limb[k] = intervals((c & bit) > 0, 14)
        limb[k] = [v if len(c) - 1 - v[1] > 3 or v[0] < land - i0 else [v[0], len(c) - 1] for v in limb[k]]
        if not tail and k[0] == 'f':        # both feet count as landed there
            limb[k] = [v for v in limb[k] if v[1] < len(c) - 4] + [[len(c) - 1, len(c) - 1]]
    # left and right start and stop together within 5 frames: treat them as one event
    for a, b in (('hand_l', 'hand_r'), ('foot_l', 'foot_r')):
        for u, v in zip(limb[a], limb[b]):
            for e in (0, 1):
                if abs(u[e] - v[e]) <= 6:
                    u[e] = v[e] = (min if e == 0 else max)(u[e], v[e])
    phases = []
    allc = sorted([[*iv, 'hands' if k[0] == 'h' else 'feet'] for k in limb for iv in limb[k]])
    for a, b, k in allc:
        if phases and a <= phases[-1][1]:
            phases[-1][1] = max(b, phases[-1][1])
        else:
            phases.append([a, b, k])
    if phases[0][0] <= 2:
        phases[0][0] = 0
        for k in limb:
            for iv in limb[k]:
                if iv[0] <= 2:
                    iv[0] = 0
    full = []
    for i, p in enumerate(phases):
        if i:
            full.append([phases[i - 1][1], p[0], 'air'])
        full.append(p)
    rec = dict(name=name, title=title, version='Game, 22 Dec', source=f"{'+'.join(d['skills'])} at 5.0 m/s, element {el + 1}",
               t=[round(f['t'] - t0, 5) for f in sel],
               p=[[round(f['p'][0] - x0, 5), f['p'][1], f['p'][2]] for f in sel],
               q=[f['q'] for f in sel], a=[f['a'] for f in sel], phases=full, limbs=limb)
    rec['id'] = hashlib.sha1(json.dumps([rec['t'], rec['p'], rec['q'], rec['a']]).encode()).hexdigest()[:10]
    if name in REAL:
        rf = [f for f in real['whip' if name == 'whip' else 'dbt']]
        a, b, e = REAL[name]
        rec['real'] = dict(events=[a, b, e], frames=[f for f in rf if a - .05 <= f['t'] <= e + .12])
    # exact physics values, for tests only
    json.dump(dict(com=[f['com'] for f in sel], L=[f['L'] for f in sel], o=[f['o'] for f in sel], x0=x0),
              open(f'{passes}/truth_{name}.json', 'w'))
    out.append(rec)
    print(name, rec['id'], len(sel), full, limb)
with open(f'{web}/motions.json', 'w') as f:
    f.write('[\n' + ',\n'.join(json.dumps(r, separators=(',', ':')) for r in out) + '\n]\n')
