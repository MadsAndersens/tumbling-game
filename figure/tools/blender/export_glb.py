"""Puts the cut kit into a copy of the glb: same three primitives, 28 bones, four weights, hand morphs.

    export_glb.py <figure.glb> <work dir> <out.glb>

Data nothing refers to any more (the old kit) is left out.
"""
import json
import os
import struct
import sys

import numpy as np
from scipy.spatial import cKDTree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dressed import Dressed, vertex_normals  # noqa: E402
from game_skin import accessor, bones, clip_frames, load_part, primitives, read_glb, skin  # noqa: E402

COMPONENT = {np.dtype('f4'): 5126, np.dtype('u4'): 5125, np.dtype('u1'): 5121}
VERTICES, INDICES = 34962, 34963


def y_up(v):
    return np.c_[v[:, 0], v[:, 2], -v[:, 1]]


class Writer:
    def __init__(self, g, binary):
        self.g = g
        self.chunks = [binary[v.get('byteOffset', 0):v.get('byteOffset', 0) + v['byteLength']] for v in g['bufferViews']]

    def view(self, data, target=None):
        self.g['bufferViews'].append({'buffer': 0, 'byteLength': len(data), **({'target': target} if target else {})})
        self.chunks.append(data)
        return len(self.chunks) - 1

    def accessor(self, a, kind, target=None):
        a = np.ascontiguousarray(a)
        x = {'bufferView': self.view(a.tobytes(), target), 'componentType': COMPONENT[a.dtype], 'count': len(a), 'type': kind}
        if kind == 'VEC3':
            x['min'], x['max'] = a.min(0).tolist(), a.max(0).tolist()
        self.g['accessors'].append(x)
        return len(self.g['accessors']) - 1

    def _accessor_refs(self):
        """(holder, key) of everything that names an accessor."""
        for mesh in self.g['meshes']:
            for p in mesh['primitives']:
                for d in [p['attributes'], *p.get('targets', [])]:
                    yield from ((d, k) for k in d)
                yield p, 'indices'
                if 'hidden_faces_accessor' in p.get('extras', {}):
                    yield p['extras'], 'hidden_faces_accessor'
        yield from ((s, 'inverseBindMatrices') for s in self.g.get('skins', []) if 'inverseBindMatrices' in s)
        for a in self.g.get('animations', []):
            for s in a['samplers']:
                yield s, 'input'
                yield s, 'output'

    def save(self, path):
        g = self.g

        def compact(kind, refs):
            used = sorted({d[k] for d, k in refs})
            new = {old: i for i, old in enumerate(used)}
            for d, k in refs:
                d[k] = new[d[k]]
            g[kind] = [g[kind][i] for i in used]
            return used

        compact('accessors', list(self._accessor_refs()))
        views = compact('bufferViews', [(x, 'bufferView') for x in g['accessors'] + g['images'] if 'bufferView' in x])
        out = bytearray()
        for v, i in zip(g['bufferViews'], views):
            out += b'\0' * (-len(out) % 4)
            v['byteOffset'] = len(out)
            out += self.chunks[i]
        out += b'\0' * (-len(out) % 4)
        g['buffers'][0]['byteLength'] = len(out)
        js = json.dumps(g, separators=(',', ':')).encode()
        js += b' ' * (-len(js) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<4sII', b'glTF', 2, 28 + len(js) + len(out)))
            f.write(struct.pack('<I4s', len(js), b'JSON') + js + struct.pack('<I4s', len(out), b'BIN\0') + out)


def main(src, work, path):
    d = Dressed(src, work)
    g, binary = read_glb(src)
    w, parts = Writer(g, binary), primitives(g)
    for name, k in d.kit.items():
        i, z, p = k.data['split_vertex'], k.data, parts[name]
        tangent = np.c_[y_up(z['tangent'][:, :3]), z['tangent'][:, 3]]
        p['attributes'] = {
            'POSITION': w.accessor(np.float32(y_up(k.V[i])), 'VEC3', VERTICES),
            'NORMAL': w.accessor(np.float32(y_up(vertex_normals(k.V, k.F)[i])), 'VEC3', VERTICES),
            'JOINTS_0': w.accessor(np.uint8(k.J[i]), 'VEC4', VERTICES),
            'WEIGHTS_0': w.accessor(np.float32(k.W[i]), 'VEC4', VERTICES),
            'TEXCOORD_0': w.accessor(np.float32(z['uv']), 'VEC2', VERTICES),
            'TANGENT': w.accessor(np.float32(tangent), 'VEC4', VERTICES)}
        p['indices'] = w.accessor(np.uint32(z['split_faces'].reshape(-1, 1)), 'SCALAR', INDICES)
        for n, short in enumerate(('base', 'normal', 'orm')):              # three images per material, in this order
            with open(os.path.join(work, f'{name}_{short}.png'), 'rb') as f:
                g['images'][3 * p['material'] + n] = {'bufferView': w.view(f.read()), 'mimeType': 'image/png'}

    p = parts['body']
    faces = np.r_[accessor(g, binary, p['indices']).reshape(-1, 3),
                  accessor(g, binary, p['extras']['hidden_faces_accessor']).reshape(-1, 3)].astype(np.uint32)
    visible = np.load(os.path.join(work, 'body_faces.npz'))['visible']
    p['indices'] = w.accessor(faces[visible].reshape(-1, 1), 'SCALAR', INDICES)
    p['extras']['hidden_faces_accessor'] = w.accessor(faces[~visible].reshape(-1, 1), 'SCALAR')
    w.save(path)

    # read back: the file must skin to the same surface
    b = bones(*clip_frames('round_off')[20])
    for name, m in {'body': d, **d.kit}.items():
        r = load_part(path, name)
        gap = cKDTree(skin(r['V'], r['J'], r['W'], b)).query(skin(m.V, m.J, m.W, b))[0].max()
        print(f'{name}: read-back error {gap * 1e3:.4f} mm')
        assert gap < 1e-5 and r['J'].max() < 28
    print(path, os.path.getsize(path) // 1024, 'KB')


if __name__ == '__main__':
    main(*sys.argv[1:4])
