"""Singlet and shorts cut straight out of the full body surface: smooth edges and the skin's own weights.

    cut_kit.py <figure.glb> <work dir>      writes kit_singlet.npz, kit_shorts.npz, body_faces.npz and textures

The input is a glb from make_figure.py (its old kit is ignored). Plain Python, no Blender.
"""
import collections
import os
import sys

import fast_simplification
import numpy as np
import trimesh
from scipy.sparse import coo_matrix
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import cloth  # noqa: E402
import make_figure as mf  # noqa: E402
import uvmesh  # noqa: E402
from game_skin import SKELETON, dense, keep_chain, load_part, top4  # noqa: E402

KIT = {'singlet': dict(offset=.0035, rounds=50, triangles=14000), 'shorts': dict(offset=.006, rounds=120, triangles=12000)}
LONGER = .030   # the shorts' legs reach this much further down than kit_regions says (m) [GUESS]
TEXTURES = (('baseColor', 'base'), ('normal', 'normal'), ('orm', 'orm'))


def region(name, V, arm, base):
    """Signed field over the body vertices, negative where the garment covers the skin."""
    x, y, z = V[:, 0], np.abs(V[:, 1]), V[:, 2]
    if name == 'shorts':
        return np.maximum(z - mf.KIT['shorts']['waist_z'], base - LONGER)
    armhole = (arm - .42) * .12
    r = np.maximum(base, np.where(z < 1.41, armhole, armhole - np.clip((z - 1.41) / .02, 0, 1) * .2))
    strap = np.maximum(np.abs(y - .092) - .021, (1.385 - z) * .5)         # 4 cm strap over the shoulder
    r = np.where((z > 1.375) & (z < 1.5) & (np.abs(x) < .11), np.minimum(r, strap), r)
    return np.maximum(r, .965 - z)                                        # tucked 3 cm into the shorts


def stretched(V, F, N, offset, rounds):
    """Cloth over the body: pulled straight across hollows (chest, small of the back, seat, crotch), never under the skin."""
    e = np.unique(np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), axis=1), axis=0)
    link = coo_matrix((np.ones(2 * len(e)), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (len(V), len(V))).tocsr()
    link = link.multiply(1 / np.maximum(np.asarray(link.sum(1)), 1)).tocsr()
    q = V + offset * N
    for _ in range(rounds):
        q = q + .6 * (link @ q - q)
        q += np.maximum(offset - ((q - V) * N).sum(1), 0)[:, None] * N
    return q


def cut(V, F, D, field):
    """Part of the surface with field < 0; triangles are split along the zero line."""
    inside = field < 0
    points, weights, cache, out = list(V), list(D), {}, []

    def crossing(a, b):
        a, b = min(a, b), max(a, b)
        if (a, b) not in cache:
            u = np.clip(field[a] / (field[a] - field[b]), .02, .98)
            cache[a, b] = len(points)
            for lst, src in ((points, V), (weights, D)):
                lst.append(src[a] + (src[b] - src[a]) * u)
        return cache[a, b]

    for f in F[inside[F].any(1)]:
        poly = []
        for a, b in zip(f, np.roll(f, -1)):
            if inside[a]:
                poly.append(a)
            if inside[a] != inside[b]:
                poly.append(crossing(a, b))
        out += [[poly[0], poly[i], poly[i + 1]] for i in range(1, len(poly) - 1)]
    used, faces = np.unique(np.array(out), return_inverse=True)
    return np.array(points)[used], faces.reshape(-1, 3), np.array(weights)[used]


def largest_piece(V, F, D):
    m = trimesh.Trimesh(V, F, process=False)
    label = trimesh.graph.connected_component_labels(m.face_adjacency, node_count=len(F))
    used, faces = np.unique(F[label == np.bincount(label).argmax()], return_inverse=True)
    return V[used], faces.reshape(-1, 3), D[used]


def decimate(V, F, D, triangles):
    v, f = fast_simplification.simplify(V.astype(np.float32), F.astype(np.int32), 1 - triangles / len(F), agg=2)
    d, i = cKDTree(V).query(v, k=3)
    w = 1 / (d + 1e-5)
    w /= w.sum(1, keepdims=True)
    return v.astype(float), f.astype(int), (D[i] * w[..., None]).sum(1)


def open_edges(F):
    count = collections.Counter(tuple(sorted(e)) for t in F.tolist() for e in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])))
    return np.array([e for e, n in count.items() if n == 1])


def even_out(V, edges, rounds=12):
    """Smooth the cut line along itself."""
    near = collections.defaultdict(list)
    for a, b in edges:
        near[a].append(b)
        near[b].append(a)
    for _ in range(rounds):
        new = V.copy()
        for a, n in near.items():
            if len(n) == 2:
                new[a] = .5 * V[a] + .25 * (V[n[0]] + V[n[1]])
        V = new
    return V


def main(glb, work):
    os.makedirs(work, exist_ok=True)
    _, segs = mf.load_skeleton(SKELETON)
    body = load_part(glb, 'body')
    V, F, D = body['V'], body['F'], dense(body['J'], body['W'])
    N = uvmesh.vertex_normals(V, F)
    arm = D[:, [4, 5, 6, 7, 8, 9, 16, 17]].sum(1)
    regions = mf.kit_regions(segs)
    hide = np.zeros(len(V), bool)
    for name, cfg in KIT.items():
        field = mf.neighbours_avg(region(name, V, arm, regions[name][0](V))[:, None], F, 14)[:, 0]
        v, f, w = largest_piece(*cut(stretched(V, F, N, cfg['offset'], cfg['rounds']), F, D, field))
        if len(f) > cfg['triangles'] * 1.1:
            v, f, w = decimate(v, f, w, cfg['triangles'])
        J, W = top4(keep_chain(w), .02)
        edges = open_edges(f)
        v = even_out(v, edges)

        # textures: binding and stitches follow the distance to the cut edge (not the singlet's tucked-in end)
        seam = edges[v[edges[:, 0], 2] > 1.0] if name == 'singlet' else edges
        line = cKDTree(np.concatenate([v[seam[:, 0]] * (1 - u) + v[seam[:, 1]] * u for u in np.linspace(0, 1, 24)]))
        shorts = mf.KIT['shorts']
        baked = cloth.bake_part(name, v, uvmesh.vertex_normals(v, f), f, 1024, lambda p: -line.query(p)[0],
                                dict(zt=segs[3]['o'][2], waist_z=shorts['waist_z'], band=shorts['band'], head=segs[3], ao=None))
        for key, short in TEXTURES:
            with open(os.path.join(work, f'{name}_{short}.png'), 'wb') as out:
                out.write(baked['tex'][key])
        assert (baked['vmap'][baked['F']] == f).all()
        np.savez(os.path.join(work, f'kit_{name}.npz'), V=v, F=f, J=J, W=W, split_faces=baked['F'],
                 split_vertex=baked['vmap'], uv=baked['UV'], tangent=baked['T'])
        print(f'{name}: {len(f)} triangles, {len(v)} vertices')

        # skin well inside the garment is not drawn
        # (more of it stays under the shorts' loose legs, which one can look into)
        rim = v[np.unique(edges)]
        hem = rim[rim[:, 2] < .9] if name == 'shorts' else rim[:0]
        well = cKDTree(rim).query(V)[0] > .022
        if len(hem):
            well &= cKDTree(hem).query(V)[0] > .075
        hide |= (field < -.004) & well
    visible = ~hide[F].all(1)
    np.savez(os.path.join(work, 'body_faces.npz'), visible=visible)
    print(f'body: {(~visible).sum()} of {len(F)} faces hidden')


if __name__ == '__main__':
    main(*sys.argv[1:3])
