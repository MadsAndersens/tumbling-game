"""Bring a Rocketbox avatar from the Hugging Face glb conversion into the form fit_rocketbox.py reads.

    rocketbox_hf.py <avatar>.glb <model name> [assets dir]

Source: https://huggingface.co/datasets/codepawl/rocketbox-avatars-glb (engine/ files, MIT, Copyright (c) 2020
Microsoft). Writes <assets>/<model>.glb (mesh, skin weights and joints in the Biped's own z-up centimetres; no blend
shapes) and <assets>/<model>/<tag>_{body,head,opacity}_{color,normal}.png. That conversion has no specular maps: an
even one stands in (its value is the middle of Sports_Male_01's skin).
"""
import json
import os
import struct
import sys

import numpy as np
from PIL import Image

ASSETS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'rocketbox')
DTYPE = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTH = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
SPECULAR = {'body': 7, 'head': 14}
BACK = np.array([[100, 0, 0], [0, 0, -100], [0, 100, 0]], float)      # glTF metres, y up -> Biped cm, z up, facing -y


def read(path):
    with open(path, 'rb') as f:
        b = f.read()
    n = struct.unpack('<I', b[12:16])[0]
    return json.loads(b[20:20 + n]), b[28 + n:]


def accessor(g, binary, i):
    a = g['accessors'][i]
    v = g['bufferViews'][a['bufferView']]
    dt, w = np.dtype(DTYPE[a['componentType']]), WIDTH[a['type']]
    size = w * dt.itemsize
    raw = np.frombuffer(binary, np.uint8, offset=v.get('byteOffset', 0) + a.get('byteOffset', 0))
    return np.lib.stride_tricks.as_strided(raw, (a['count'], size), (v.get('byteStride') or size, 1)).copy().view(dt).reshape(a['count'], w)


def main(src, model, assets=ASSETS):
    g, binary = read(src)
    out, chunks, n = {'asset': {'version': '2.0'}, 'accessors': [], 'bufferViews': [], 'materials': [], 'nodes': [],
                      'meshes': [{'primitives': []}], 'skins': [{}]}, [], 0

    def put(a, kind):
        nonlocal n
        data = np.ascontiguousarray(a).tobytes()
        data += b'\0' * (-len(data) % 4)
        out['bufferViews'].append({'buffer': 0, 'byteOffset': n, 'byteLength': len(data)})
        ct = {np.dtype(v): k for k, v in DTYPE.items()}[a.dtype]
        out['accessors'].append({'bufferView': len(out['bufferViews']) - 1, 'componentType': ct, 'count': len(a), 'type': kind})
        chunks.append(data)
        n += len(data)
        return len(out['accessors']) - 1

    for p in g['meshes'][0]['primitives']:
        at = p['attributes']
        out['materials'].append({'name': g['materials'][p['material']]['name']})
        out['meshes'][0]['primitives'].append({'material': len(out['materials']) - 1, 'attributes': {
            'POSITION': put(np.float32(accessor(g, binary, at['POSITION']) @ BACK.T), 'VEC3'),
            'TEXCOORD_0': put(accessor(g, binary, at['TEXCOORD_0']), 'VEC2'),
            'JOINTS_0': put(np.uint16(accessor(g, binary, at['JOINTS_0'])), 'VEC4'),
            'WEIGHTS_0': put(accessor(g, binary, at['WEIGHTS_0']), 'VEC4')},
            'indices': put(np.uint32(accessor(g, binary, p['indices'])), 'SCALAR')})
    sk = g['skins'][0]
    M = np.eye(4)
    M[:3, :3] = BACK
    bind = np.linalg.inv(accessor(g, binary, sk['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1).astype(float))
    ibm = np.linalg.inv(M @ bind)
    out['nodes'] = [{'name': g['nodes'][j]['name']} for j in sk['joints']]
    out['skins'][0] = {'joints': list(range(len(sk['joints']))), 'inverseBindMatrices': put(np.float32(ibm.transpose(0, 2, 1).reshape(-1, 16)), 'MAT4')}
    out['buffers'] = [{'byteLength': n}]
    js = json.dumps(out, separators=(',', ':')).encode()
    js += b' ' * (-len(js) % 4)
    os.makedirs(os.path.join(assets, model), exist_ok=True)
    with open(os.path.join(assets, model + '.glb'), 'wb') as f:
        f.write(struct.pack('<4sII', b'glTF', 2, 28 + len(js) + n) + struct.pack('<I4s', len(js), b'JSON') + js + struct.pack('<I4s', n, b'BIN\0') + b''.join(chunks))
    for im in g['images']:
        v = g['bufferViews'][im['bufferView']]
        o = v.get('byteOffset', 0)
        name = im['name'].replace('.tga', '')
        with open(os.path.join(assets, model, name + '.png'), 'wb') as f:
            f.write(binary[o:o + v['byteLength']])
        if name.endswith(('body_color', 'head_color')):
            part = name.split('_')[1]
            Image.new('RGB', (64, 64), (SPECULAR[part],) * 3).save(os.path.join(assets, model, name.replace('color', 'specular') + '.png'))
    print(model, [m['name'] for m in out['materials']])


if __name__ == '__main__':
    main(*sys.argv[1:])
