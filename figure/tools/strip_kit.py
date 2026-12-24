"""The woman for the game: only her skin and its shoulder correction, without the cut kit (she is dressed in the game).

    strip_kit.py <dir with gymnast.glb and shoulder_correction.bin> <out dir> <name>

Writes <name>.glb and <name>_shoulders.bin. The two belong together, as always.
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'blender'))
from export_glb import Writer  # noqa: E402
from game_skin import accessor, read_glb  # noqa: E402


def main(src, out, name):
    g, binary = read_glb(os.path.join(src, 'gymnast.glb'))
    w = Writer(g, binary)
    mesh = g['meshes'][0]
    body = next(p for p in mesh['primitives'] if g['materials'][p['material']]['name'] == 'body')
    faces = np.r_[accessor(g, binary, body['indices']).reshape(-1, 1), accessor(g, binary, body['extras']['hidden_faces_accessor']).reshape(-1, 1)]
    body['indices'] = w.accessor(np.uint32(faces), 'SCALAR', 34963)
    del body['extras']['hidden_faces_accessor']
    m = g['materials'][body['material']]
    pictures = [m['pbrMetallicRoughness']['baseColorTexture'], m['normalTexture'], m['pbrMetallicRoughness']['metallicRoughnessTexture']]
    used = [g['textures'][t['index']]['source'] for t in pictures]
    order = sorted(set(used))
    images = [g['images'][i] for i in order]
    tex = [dict(g['textures'][t['index']], source=order.index(u)) for t, u in zip(pictures, used)]
    for k, t in enumerate(pictures):
        t['index'] = k
    if 'occlusionTexture' in m:
        m['occlusionTexture']['index'] = 2
    body['material'] = 0
    g['materials'], g['textures'], g['images'], mesh['primitives'], g['meshes'], g['animations'] = [m], tex, images, [body], [mesh], []
    del g['animations']
    os.makedirs(out, exist_ok=True)
    w.save(os.path.join(out, name + '.glb'))
    with open(os.path.join(src, 'shoulder_correction.bin'), 'rb') as f:
        b = f.read()
    k, parts = struct.unpack('<II', b[4:12])
    at = 12 + 4 * 48 + 4 * 4 * 24 * k
    assert b[:4] == b'TSC1' and b[at:at + 16].rstrip(b'\0') == b'body'
    end = at + 20
    for _ in range(2):
        n, = struct.unpack('<I', b[end:end + 4])
        end += 4 + 4 * n + 2 * (4 * k + 2 * k * n * 3)
    with open(os.path.join(out, name + '_shoulders.bin'), 'wb') as f:
        f.write(b[:8] + struct.pack('<I', 1) + b[12:end])
    print({n: os.path.getsize(os.path.join(out, name + n)) // 1024 for n in ('.glb', '_shoulders.bin')}, 'KB')


if __name__ == '__main__':
    main(*sys.argv[1:4])
