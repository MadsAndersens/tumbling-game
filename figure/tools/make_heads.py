"""Heads to choose from: the head and hair of another Rocketbox avatar, set on the neck of our man or woman.

    make_heads.py <body glb> <model> <name> <out dir> [assets dir] [--sheet]
    make_heads.py --own <body glb> <man|woman> <out dir>        only the mask (below) for the body's own head

<model> is an avatar brought into fit_rocketbox.py's form by rocketbox_hf.py. Writes <out dir>/<name>.glb with the
parts "head" and, where the avatar has loose strands, "strands" (cut-out cards), and prints its skin and hair colour,
which go into the glb too. The game (game/src/wardrobe.cpp) draws it instead of the body's own head.

The neck: below a sloping cut the new head lies on the skin of the body (0.4 mm outside it) and takes its colour,
normals, relief, shading and bone weights; within 3 cm above the cut all of that goes over into the head's own. The body's own head is
dropped above the cut, so nothing shows of the change.
Every colour map has a mask beside it: red = hair (gets the hair colour), green = eyes and mouth (stay as they are),
blue = how far light passes through (as the alpha of the body's texture).
"""
import glob
import io
import json
import os
import struct
import sys

import numpy as np
import trimesh
from PIL import Image
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, 'blender')]
import fit_rocketbox as fr  # noqa: E402
import make_figure as mf  # noqa: E402
import uvmesh  # noqa: E402
from bake import Bake, smoothstep  # noqa: E402
from game_skin import SKELETON, accessor, dense, load_part, primitives, read_glb, top4  # noqa: E402

SIZE = 2048                                        # colour; normals and mask are half of it
# the cut z = z0 - 0.45 (x - x0); wardrobe.cpp has the same numbers (kCut)
CUT = {'man': (1.480, .010), 'woman': (1.464, .040)}
HEAD = 3
# how the hair is told from the skin: hairline height above the eyes at the forehead (m), and how different in
# colour from the skin it has to be there (Lab); tail: the lower right of the map is all hair; temple: how steeply
# the hairline falls towards the ears (steep for fair hair, which is too like the skin to go by colour);
# beard: 0 keeps a beard in its own colour, whose shadow under the chin took the hair colour in patches
HAIR = {'default': dict(line=.062, colour=17., behind=.075, light=12, tail=False, temple=.25, front=-.02, ear=(.022, .115), ear_hair=1, beard=1),
        'woman_ponytail': dict(colour=10., light=60, tail=True, line=.058, temple=1.3, ear=(.010, .115)), 'woman_short': dict(colour=9., light=60, tail=True, line=.046, behind=.060, temple=1.5, front=.0, ear=(.010, .092)),
        'man': dict(ear=(.008, .115), ear_hair=0, beard=0), 'man_afro': dict(ear_hair=0, beard=0), 'man_dreads': dict(temple=1.5, front=0., ear=(-.02, .092), ear_hair=0),              # dark ears are not hair
        'woman': dict(colour=12., light=40, tail=True)}


# pieces left out, by their box on the map (u0, u1, v0, v1): hoop earrings
DROP = {'woman_curls': (.40, .50, .76, .81)}


def cut_height(P, who):
    z0, x0 = CUT[who]
    return z0 - .45 * (P[:, 0] - x0)


def nearest(mesh, P, below=1.62):
    """Closest point, distance and triangle for each of P; only the part of the mesh round the neck is looked at."""
    some = np.nonzero((mesh.triangles[..., 2] > 1.34).all(1) & (mesh.triangles[..., 2] < below).all(1))[0]
    m = trimesh.Trimesh(mesh.vertices, mesh.faces[some], process=False)
    out = [trimesh.proximity.closest_point(m, p) for p in np.array_split(P, len(P) // 8000 + 1)]
    q, d, t = (np.concatenate([o[i] for o in out]) for i in range(3))
    return q, d, some[t]


def lab(rgb):
    from skimage.color import rgb2lab
    return rgb2lab(rgb)


def to_linear(c):
    c = np.asarray(c, float)
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= .0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - .055)


def straight_eyes(V, F, FUV, joints, tex):
    """As fit_rocketbox.aim_eyes, but it knows the eyeballs by their place (strands are small pieces too)."""
    m = trimesh.Trimesh(V, F, process=False)
    label = trimesh.graph.connected_component_labels(m.face_adjacency, node_count=len(F))
    grey = np.asarray(Image.fromarray(tex).convert('L'), float)
    h, w = grey.shape
    V, balls = V.copy(), []
    for c in np.unique(label):
        fi = np.nonzero(label == c)[0]
        ids = np.unique(F[fi])
        ctr, size = (V[ids].min(0) + V[ids].max(0)) / 2, np.ptp(V[ids], axis=0).max()
        if size > .05 or size < .015 or min(np.linalg.norm(ctr - j) for j in joints) > .02:
            continue
        uv = FUV[fi].reshape(-1, 2)
        lo, hi = uv.min(0), uv.max(0)
        mid, half = (lo + hi) / 2, (hi - lo) * .3
        x0, x1, y0, y1 = int((mid[0] - half[0]) * w), int((mid[0] + half[0]) * w), int((mid[1] - half[1]) * h), int((mid[1] + half[1]) * h)
        win = grey[y0:y1, x0:x1]
        if win.size < 50:
            continue
        ys, xs = np.nonzero(win < np.quantile(win, .03))
        pupil = np.array([(xs.mean() + x0) / w, (ys.mean() + y0) / h])
        vi = F[fi].reshape(-1)
        d = V[vi[np.argsort(np.linalg.norm(uv - pupil, axis=1))[:3]]].mean(0) - ctr
        d /= np.linalg.norm(d)
        look = fr.EYE_LOOK / np.linalg.norm(fr.EYE_LOOK) - [0, ctr[1] / 3., 0]
        look /= np.linalg.norm(look)
        if d @ look > .6:
            V[ids] = (V[ids] - ctr) @ fr._rot(d, look).T + ctr
        balls.append(fi)
    return V, balls


class Glb:
    def __init__(self):
        self.g = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0}], 'meshes': [{'primitives': []}],
                  'accessors': [], 'bufferViews': [], 'images': [], 'textures': [], 'materials': [], 'buffers': [{}]}
        self.b = bytearray()

    def view(self, data):
        self.b += b'\0' * (-len(self.b) % 4)
        self.g['bufferViews'].append({'buffer': 0, 'byteOffset': len(self.b), 'byteLength': len(data)})
        self.b += data
        return len(self.g['bufferViews']) - 1

    def array(self, a, kind):
        a = np.ascontiguousarray(a)
        x = {'bufferView': self.view(a.tobytes()), 'componentType': {'f4': 5126, 'u4': 5125, 'u1': 5121, 'u2': 5123}[a.dtype.str[1:]],
             'count': len(a), 'type': kind}
        if a.dtype == np.uint8 and kind == 'VEC4' and a.max() > 27:
            x['normalized'] = True
        if kind == 'VEC3':
            x['min'], x['max'] = a.min(0).tolist(), a.max(0).tolist()
        self.g['accessors'].append(x)
        return len(self.g['accessors']) - 1

    def picture(self, img, kind, quality=90):
        b = io.BytesIO()
        img.save(b, kind, **({'quality': quality, 'subsampling': 0} if kind == 'JPEG' else {}))
        self.g['images'].append({'bufferView': self.view(b.getvalue()), 'mimeType': 'image/' + kind.lower()})
        self.g['textures'].append({'source': len(self.g['images']) - 1})
        return {'index': len(self.g['textures']) - 1}

    def part(self, name, V, N, T, J, W, UV, F, material, shapes=None):
        up = lambda a: np.float32(np.c_[a[:, 0], a[:, 2], -a[:, 1]])
        self.g['materials'].append({'name': name, **material})
        self.g['meshes'][0]['primitives'].append({'material': len(self.g['materials']) - 1, 'attributes': {
            'POSITION': self.array(up(V), 'VEC3'), 'NORMAL': self.array(up(N), 'VEC3'),
            'TANGENT': self.array(np.float32(np.c_[up(T[:, :3]), T[:, 3]]), 'VEC4'),
            'JOINTS_0': self.array(np.uint8(J), 'VEC4'), 'WEIGHTS_0': self.array(np.float32(W), 'VEC4'),
            'TEXCOORD_0': self.array(np.float32(UV), 'VEC2')}, 'indices': self.array(np.uint32(F.reshape(-1, 1)), 'SCALAR')})
        if shapes:                                                                           # in the order of the body's: blink, -, effort, -
            none = self.array(np.zeros((len(V), 3), np.float32), 'VEC3')
            self.g['meshes'][0]['primitives'][-1]['targets'] = [{'POSITION': none if s is None else self.array(up(s), 'VEC3')} for s in shapes]

    def save(self, path):
        self.b += b'\0' * (-len(self.b) % 4)
        self.g['buffers'][0]['byteLength'] = len(self.b)
        js = json.dumps(self.g, separators=(',', ':')).encode()
        js += b' ' * (-len(js) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<4sII', b'glTF', 2, 28 + len(js) + len(self.b)) + struct.pack('<I4s', len(js), b'JSON') + js)
            f.write(struct.pack('<I4s', len(self.b), b'BIN\0') + self.b)


def hair_mask(P, col, uv, eyes_z, eye_x, cfg):
    """How much each texel of the head is hair, from its place on the head and its colour."""
    L = lab(col)
    x, y, z = P.T
    face = (np.abs(y) < .045) & (np.abs(z - eyes_z + .045) < .03) & (x > eye_x)                  # the cheeks
    s = np.median(L[face], 0)
    far = np.sqrt((.7 * (L[:, 0] - s[0])) ** 2 + (L[:, 1] - s[1]) ** 2 + (L[:, 2] - s[2]) ** 2)
    unlike = smoothstep(cfg['colour'] * .6, cfg['colour'] * 1.4, far)
    # surely hair: the crown and the back of the head; surely skin: the middle of the face, ears aside
    back = smoothstep(eye_x - cfg['behind'], eye_x - cfg['behind'] - .025, x) * smoothstep(eyes_z - .035, eyes_z - .012, z)
    crown = smoothstep(eyes_z + cfg['line'] + .006, eyes_z + cfg['line'] + .022, z + cfg['temple'] * np.maximum(eye_x + cfg['front'] - x, 0))
    sure = np.maximum(back, crown)
    ears = (np.abs(y) > .066) & (z < eyes_z + cfg['ear'][0]) & (z > eyes_z - .06) & (x < eye_x - .055) & (x > eye_x - cfg['ear'][1])
    skin = (x > eye_x - .035) & (z < eyes_z + .012) & (z > eyes_z - .055)                        # eyes, nose, lids
    m = np.maximum(sure, unlike * (L[:, 0] < s[0] + cfg['light']))
    m = np.where(ears, unlike * cfg['ear_hair'], m)
    # brows and beard take part by how dark they are; lips are red, not hair
    k = min(1., s[0] / 62)                                                                       # (less room below a dark skin)
    dark = smoothstep(s[0] - 14 * k, s[0] - 32 * k, L[:, 0]) * smoothstep(s[1] + 16, s[1] + 8, L[:, 1])
    low = (x > eye_x - .07) & (z < eyes_z + .035)
    m = np.where(low & ~ears, np.maximum(np.minimum(m, dark), crown), m)
    m = np.where(skin & (z < eyes_z + .008), 0, m)
    m = np.where((x > eye_x - .10) & (z < eyes_z - .035) & ~ears, m * cfg['beard'], m)
    # every Rocketbox head has its map laid out alike: mouth, teeth and eyeballs at the lower left
    if cfg['tail']:
        m = np.where((uv[:, 0] > .47) & (uv[:, 1] > .72) & (z > eyes_z - .10), 1, m)
    inner = ((uv[:, 0] < .16) & (uv[:, 1] > .61)) | ((uv[:, 0] < .35) & (uv[:, 1] > .855))
    return np.where(inner, 0, m), inner


def main(body, model, name, outdir, assets, sheet=False):
    os.makedirs(outdir, exist_ok=True)
    glb = os.path.join(assets, model + '.glb')
    _, segs = mf.load_skeleton(SKELETON)
    fr.aim_eyes = lambda V, *a: V
    V, F, eyes, _, FUV, part = fr.fit(segs, np.ones(16), glb, atlas_u=((2., 1.), (0., 1.), (4., 1.)), order=('body', 'head', 'opacity'))
    faces = []
    for shape in ('blink', 'effort'):                                                        # morph targets, as on the body's own head
        fr.FACE.update(fr.FACES[shape])
        faces.append(fr.fit(segs, np.ones(16), glb, atlas_u=((2., 1.), (0., 1.), (4., 1.)), order=('body', 'head', 'opacity'))[0] - V)
    fr.FACE.update(fr.FACES['rest'])
    eye = np.array([eyes['l'][0], eyes['r'][0]])
    who = 'woman' if 'female' in model or model.startswith('woman') else 'man'
    pictures = {}
    for kind in ('head_color', 'head_normal', 'opacity_color'):
        p = glob.glob(os.path.join(assets, model, f'*_{kind}.png'))
        if p:
            pictures[kind] = np.asarray(Image.open(p[0]).convert('RGBA' if 'opacity' in kind else 'RGB'))
    tex = np.asarray(Image.fromarray(pictures['head_color']).resize((SIZE, SIZE), Image.LANCZOS))

    base = load_part(body, 'body')
    bN = uvmesh.vertex_normals(base['V'], base['F'])
    mesh = trimesh.Trimesh(base['V'], base['F'], process=False)
    g, binary = read_glb(body)
    prim = primitives(g)['body']
    material = g['materials'][prim['material']]

    def sheet_of(slot, mode):
        bv = g['bufferViews'][g['images'][g['textures'][slot['index']]['source']]['bufferView']]
        return np.asarray(Image.open(io.BytesIO(binary[bv.get('byteOffset', 0):bv.get('byteOffset', 0) + bv['byteLength']])).convert(mode))
    skin_rgba = sheet_of(material['pbrMetallicRoughness']['baseColorTexture'], 'RGBA')
    skin_tex = skin_rgba[..., :3]
    body_nrm, body_orm = sheet_of(material['normalTexture'], 'RGB'), sheet_of(material['occlusionTexture'], 'RGB')
    split_uv = accessor(g, binary, prim['attributes']['TEXCOORD_0'])
    glb_faces = np.r_[accessor(g, binary, prim['indices']).reshape(-1, 3), accessor(g, binary, prim['extras']['hidden_faces_accessor']).reshape(-1, 3)]
    split_pos = accessor(g, binary, prim['attributes']['POSITION'])
    zup = lambda a: np.c_[a[:, 0], -a[:, 2], a[:, 1]]
    split_N, split_T = zup(accessor(g, binary, prim['attributes']['NORMAL'])), accessor(g, binary, prim['attributes']['TANGENT'])
    split_mesh = trimesh.Trimesh(np.c_[split_pos[:, 0], -split_pos[:, 2], split_pos[:, 1]], glb_faces, process=False)
    skin_mean = to_linear(skin_tex[:, :2048][::8, ::8] / 255.).mean((0, 1))

    # ---- the head, smooth as the body is (one Loop step), its eyes straight
    mine = part == 1
    V, balls = straight_eyes(V, F[mine], FUV[mine], eye, tex)
    hF, hUV = F[mine], FUV[mine]
    # faces drawn twice, once each way round, would throw the smoothing off
    _, first = np.unique(np.sort(hF, 1), axis=0, return_index=True)
    single = np.zeros(len(hF), bool)
    single[first] = True
    ball = np.zeros(len(hF), bool)
    for b in balls:
        ball[b] = True
    if name in DROP:
        a, b, c, d = DROP[name]
        mid = hUV.mean(1)
        single &= ~((mid[:, 0] > a) & (mid[:, 0] < b) & (mid[:, 1] > c) & (mid[:, 1] < d))
    hF, hUV, ball = hF[single], hUV[single], ball[single]
    print(name, who, len(balls), 'eyes')
    V2, F2, UV2, moves = uvmesh.loop_subdivide(V, hF, hUV, X=np.hstack(faces))
    ball = np.repeat(ball, 4)
    cut = cut_height(V2, who)
    keep = (V2[:, 2] > cut - .012)[F2].any(1)
    F2, UV2, ball = F2[keep], UV2[keep], ball[keep]
    used, F2 = np.unique(F2, return_inverse=True)
    V2, F2, moves = V2[used], F2.reshape(-1, 3), moves[used]
    N2 = uvmesh.vertex_normals(V2, F2)
    # ---- on the neck of the body
    cut = cut_height(V2, who)
    t = smoothstep(cut + .030, cut + .003, V2[:, 2])
    near = np.nonzero(t > 0)[0]
    q, _, tri = nearest(mesh, V2[near])
    bc = trimesh.triangles.points_to_barycentric(mesh.triangles[tri], q)
    mix = lambda X: np.einsum('ni,nij->nj', bc, X[base['F'][tri]])
    qn = mix(bN)
    qn /= np.linalg.norm(qn, axis=1, keepdims=True)
    gap = np.linalg.norm(q - V2[near], axis=1)
    print('  neck: %d vertices moved by up to %.1f mm (median %.1f)' % (len(near), gap.max() * 1e3, np.median(gap) * 1e3))
    t[near] *= smoothstep(.035, .020, gap)                                                   # a bun or an ear is no neck
    tt = t[near][:, None]
    V2[near] += (q + .0004 * qn - V2[near]) * tt
    N2 = uvmesh.vertex_normals(V2, F2)
    N2[near] += (qn - N2[near]) * tt
    N2 /= np.linalg.norm(N2, axis=1, keepdims=True)
    # bones as the body has them there, all head above the jaw
    D = np.zeros((len(V2), 28))
    D[:, HEAD] = 1
    zone = np.nonzero(V2[:, 2] < cut + .09)[0]
    q2, _, tri2 = nearest(mesh, V2[zone])
    bc2 = trimesh.triangles.points_to_barycentric(mesh.triangles[tri2], q2)
    Db = np.einsum('ni,nij->nj', bc2, dense(base['J'], base['W'])[base['F'][tri2]])
    u = smoothstep(cut[zone] + .09, cut[zone] + .04, V2[zone, 2])[:, None]
    D[zone] = D[zone] * (1 - u) + Db * u
    J2, W2 = top4(D, .01)

    # ---- colours
    vid, Fs, UV = uvmesh.split_by_uv(F2, UV2)
    V3, N3 = V2[vid], N2[vid]
    T3 = uvmesh.tangents(V3, N3, Fs, UV)
    bk = Bake(V3, N3, T3, Fs, UV, 1024)
    c = tex.astype(float)
    grey = c.mean(2, keepdims=True)
    c = grey + (c - grey) * .86
    c[..., 0] *= .97
    c[..., 2] *= 1.03
    c *= 1 - .7 * np.array([.04, .10, .18])                                                   # make_figure's LOOK
    c = np.clip(c, 0, 255) / 255
    small = np.asarray(Image.fromarray(np.uint8(c * 255)).resize((1024, 1024), Image.BOX)) / 255.
    own = small[bk.iy, bk.ix]
    cfg = {**HAIR['default'], **HAIR.get(name, {})}
    ball_texel = ball[bk.tri]
    hair, inner = hair_mask(bk.P, own, bk.interp(UV), eye[:, 2].mean(), eye[:, 0].mean(), cfg)
    hair[ball_texel] = 0
    keep_tx = np.maximum(ball_texel, inner).astype(float)
    ct = cut_height(bk.P, who)
    face = (hair < .05) & (keep_tx == 0) & (bk.P[:, 2] < eye[:, 2].mean() - .02)
    low = face & (bk.P[:, 2] < ct + .035)
    band = low if low.sum() > 200 else face
    mean = np.median(to_linear(own[band]), 0)
    # the body's colour at the same place, in the head's own tone
    lowq = np.nonzero(bk.P[:, 2] < ct + .032)[0]
    qp, away, qt = nearest(split_mesh, bk.P[lowq])
    b3 = trimesh.triangles.points_to_barycentric(split_mesh.triangles[qt], qp)
    uvq = np.einsum('ni,nij->nj', b3, split_uv[glb_faces[qt]])
    there = lambda a: a[np.clip((uvq[:, 1] * a.shape[0]).astype(int), 0, a.shape[0] - 1), np.clip((uvq[:, 0] * a.shape[1]).astype(int), 0, a.shape[1] - 1)] / 255.
    sk = there(skin_tex)
    neck_mean = np.median(to_linear(sk), 0)
    mean = mean * skin_mean / neck_mean                                                      # the same place on the body is this far from its mean
    k = smoothstep(ct[lowq] + .030, ct[lowq] + .010, bk.P[lowq, 2])
    k *= smoothstep(.012, .006, away)
    target = to_srgb(to_linear(sk) / skin_mean * mean)
    share, want = np.zeros(len(bk.P)), own.copy()
    share[lowq], want[lowq] = k, target
    hair *= 1 - share
    # and its relief, shading and thinness: colour alone left a jagged line where the head ends
    blend = lambda a: np.einsum('ni,nij->nj', b3, a[glb_faces[qt]])
    unit = lambda a: a / np.maximum(np.linalg.norm(a, axis=1, keepdims=True), 1e-9)
    nq, tq, side = unit(blend(split_N)), blend(zup(split_T)), np.sign(blend(split_T[:, 3:4]))
    tq = unit(tq - nq * (tq * nq).sum(1, keepdims=True))
    tn = there(body_nrm) * 2 - 1
    world = unit(tq * tn[:, :1] + side * np.cross(nq, tq) * tn[:, 1:2] + nq * tn[:, 2:])
    relief = np.tile([0., 0., 1.], (len(bk.P), 1))
    relief[lowq] = np.c_[[(world * f[lowq]).sum(1) for f in (bk.T, bk.B, bk.N)]].T
    orm = np.tile([1., .6, 0.], (len(bk.P), 1))
    orm[lowq, :2] += (there(body_orm)[:, :2] - orm[lowq, :2]) * k[:, None]
    grow = lambda a: np.asarray(Image.fromarray(np.float32(bk.image(a)[..., 0])).resize((SIZE, SIZE), Image.BILINEAR))
    s_img = grow(share)[..., None]
    w_img = np.dstack([grow(want[:, i]) for i in range(3)])
    c = c * (1 - s_img) + w_img * s_img
    hair_img = ndimage.gaussian_filter(bk.image(hair)[..., 0], 1.2)
    sel = hair > .8
    hair_mean = np.median(to_linear(own[sel]), 0) if sel.sum() > 500 else np.array([.05, .03, .02])
    thin = np.full(len(bk.P), .30)
    ear = (np.abs(bk.P[:, 1]) > .070) & (bk.P[:, 0] < eye[:, 0].mean() - .055)
    thin[ear] = .75
    thin *= 1 - .8 * hair
    thin[lowq] += (there(skin_rgba[..., 3:])[:, 0] - thin[lowq]) * k
    mask = np.dstack([hair_img, bk.image(keep_tx)[..., 0], ndimage.gaussian_filter(bk.image(thin)[..., 0], 4)])
    print('  skin', np.round(to_srgb(mean), 3), 'hair', np.round(to_srgb(hair_mean), 3), 'share of hair %.2f' % hair.mean())

    out = Glb()
    n = pictures.get('head_normal')
    n = np.asarray(Image.fromarray(n).resize((1024, 1024), Image.BOX)).copy()
    if mf.RB['normal_flip_g']:
        n[..., 1] = 255 - n[..., 1]
    s_half = np.asarray(Image.fromarray(np.float32(s_img[..., 0])).resize((1024, 1024)))[..., None]
    n = np.uint8(np.clip(n * (1 - s_half) + (bk.image(relief) * .5 + .5) * 255 * s_half, 0, 255))
    png = lambda a: Image.fromarray(np.uint8(np.clip(a, 0, 1) * 255 + .5))
    shade = out.picture(png(bk.image(orm)).resize((512, 512), Image.BOX), 'JPEG', 90)
    material = {'pbrMetallicRoughness': {'baseColorTexture': out.picture(png(c), 'JPEG', 90), 'metallicFactor': 0, 'roughnessFactor': 1,
                                         'metallicRoughnessTexture': shade}, 'occlusionTexture': shade,
                'normalTexture': out.picture(Image.fromarray(n), 'JPEG', 88), 'emissiveTexture': out.picture(png(mask), 'JPEG', 90)}
    out.part('head', V3, N3, T3, J2[vid], W2[vid], UV, Fs, material, (moves[vid, :3], None, moves[vid, 3:], None))

    # ---- loose strands
    st = part == 2
    if st.any() and 'opacity_color' in pictures:
        sF, sUV = F[st], FUV[st] - [4., 0]
        vid, Fs, UV = uvmesh.split_by_uv(sF, sUV)
        Vs = V[vid]
        # cards belong to the head's shape: normals from its middle outwards look like a full head of hair
        Ns = uvmesh.vertex_normals(V, sF)[vid]
        mid = np.array([eye[0, 0] - .075, 0, eye[0, 2] + .01])
        o = Vs - mid
        o /= np.linalg.norm(o, axis=1, keepdims=True)
        flip = np.where((Ns * o).sum(1) < 0, -1., 1.)[:, None]
        Ns = Ns * flip * .1 + o * .9
        Ns /= np.linalg.norm(Ns, axis=1, keepdims=True)
        a = np.asarray(Image.fromarray(pictures['opacity_color']).resize((1024, 1024), Image.LANCZOS)).astype(float) / 255
        a[..., :3] *= [.97, .98, 1.]
        solid = a[..., 3] > .5
        strand_mean = np.median(to_linear(a[solid][:, :3]), 0)
        _, (iy, ix) = ndimage.distance_transform_edt(~solid, return_indices=True)
        a[..., :3] = a[iy, ix, :3]
        Js = np.zeros((len(Vs), 4), np.uint8)
        Js[:, 0] = HEAD
        out.part('strands', Vs, Ns, uvmesh.tangents(Vs, Ns, Fs, UV), Js, np.tile([1., 0, 0, 0], (len(Vs), 1)), UV, Fs,
                 {'pbrMetallicRoughness': {'baseColorTexture': out.picture(png(a), 'PNG'), 'metallicFactor': 0, 'roughnessFactor': .8},
                  'alphaMode': 'MASK', 'alphaCutoff': .25, 'doubleSided': True})
        print('  strands: %d faces, x %.2f..%.2f z %.2f..%.2f, colour %s' % (len(Fs), Vs[:, 0].min(), Vs[:, 0].max(), Vs[:, 2].min(), Vs[:, 2].max(), np.round(to_srgb(strand_mean), 3)))
    out.g['asset']['extras'] = {'skin': mean.round(5).tolist(), 'hair': hair_mean.round(5).tolist(), 'source': f'Microsoft Rocketbox {model}, MIT'}
    path = os.path.join(outdir, name + '.glb')
    out.save(path)
    print('  %d faces, %d KB' % (len(F2), os.path.getsize(path) // 1024))
    if sheet:
        a = np.uint8(np.clip(c, 0, 1) * 255)[::4, ::4]
        b = np.uint8(np.clip(np.dstack([mask[..., 0], mask[..., 1], mask[..., 0] * 0]), 0, 1) * 255)[::2, ::2]
        cov = bk.mask[::2, ::2, None]
        Image.fromarray(np.hstack([a, np.where(cov, np.uint8(a * .5 + b * .5), 0)])).save(os.path.join(outdir, name + '_mask.jpg'))


def own_mask(body, name, outdir, sheet=False):
    """The same mask for the head a body comes with (right half of its colour map)."""
    g, binary = read_glb(body)
    prim = primitives(g)['body']
    P, UV, N = (accessor(g, binary, prim['attributes'][k]) for k in ('POSITION', 'TEXCOORD_0', 'NORMAL'))
    P, N = (np.c_[a[:, 0], -a[:, 2], a[:, 1]].astype(float) for a in (P, N))
    F = np.r_[accessor(g, binary, prim['indices']).reshape(-1, 3), accessor(g, binary, prim['extras']['hidden_faces_accessor']).reshape(-1, 3)].astype(int)
    F = F[(UV[:, 0] > .5)[F].all(1)]
    UV = np.c_[UV[:, 0] * 2 - 1, UV[:, 1]].astype(float)
    im = g['images'][g['textures'][g['materials'][prim['material']]['pbrMetallicRoughness']['baseColorTexture']['index']]['source']]
    bv = g['bufferViews'][im['bufferView']]
    tex = np.asarray(Image.open(io.BytesIO(binary[bv.get('byteOffset', 0):bv.get('byteOffset', 0) + bv['byteLength']])).convert('RGB'))[:, 2048:]
    small = np.asarray(Image.fromarray(tex).resize((1024, 1024), Image.BOX)) / 255.
    bk = Bake(P, N, np.c_[N, np.ones(len(N))], F, UV, 1024)
    mesh = trimesh.Trimesh(P, F, process=True)
    balls = [c for c in mesh.split(only_watertight=False) if .015 < np.ptp(c.vertices, axis=0).max() < .05]
    eye = np.array([(c.vertices.min(0) + c.vertices.max(0)) / 2 for c in balls])
    eye = eye[np.argsort(-eye[:, 0])][:2] if len(eye) else eye
    print(name, 'eyes', eye.round(3).tolist())
    own = small[bk.iy, bk.ix]
    hair, inner = hair_mask(bk.P, own, bk.interp(UV), eye[:, 2].mean(), eye[:, 0].mean(), {**HAIR['default'], **HAIR.get(name, {})})
    hair[np.min([np.linalg.norm(bk.P - e, axis=1) for e in eye], 0) < .0145] = 0                 # lids and lashes
    mean = np.median(to_linear(own[hair > .8]), 0)
    m = np.dstack([ndimage.gaussian_filter(bk.image(hair)[..., 0], 1.2), bk.image(inner.astype(float))[..., 0], np.zeros((1024, 1024))])
    Image.fromarray(np.uint8(np.clip(m, 0, 1) * 255)).save(os.path.join(outdir, name + '_mask.png'))
    print('  hair', to_srgb(mean).round(3), 'linear', mean.round(5).tolist())
    if sheet:
        a, b = np.uint8(small * 255)[::2, ::2], np.uint8(np.clip(m, 0, 1) * 255)[::2, ::2]
        Image.fromarray(np.hstack([a, np.where(bk.mask[::2, ::2, None], np.uint8(a * .5 + b * .5), 0)])).save(os.path.join(outdir, name + '_sheet.jpg'))


if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if x != '--sheet']
    if a[0] == '--own':
        own_mask(a[1], a[2], a[3], '--sheet' in sys.argv)
        sys.exit()
    main(*a[:4], a[4] if len(a) > 4 else os.path.join(HERE, '..', 'assets', 'rocketbox'), '--sheet' in sys.argv)
