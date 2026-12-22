"""Blender (bpy): the shoulder shape we want, for a set of arm poses.

    relax_shoulder.py <figure.glb> <work dir> <set>      set: clip:step (e.g. whip:4) or rand1, rand2, rand3

Corrective Smooth, bound to the bind pose, relaxes the skinned body round the shoulders; the singlet is laid
on the relaxed skin. Written to pose_<set>.npz as bind-space offsets of position and normal.
"""
import os
import sys

import bpy
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dressed import Dressed, vertex_normals  # noqa: E402
from game_skin import BIND_O, S, bind_angles, bones, clip_frames, pose, skin, unrotate, unskin  # noqa: E402

ARMS = [S['upperarm_l'], S['upperarm_r']]


class Relax:
    def __init__(self, V, F, mask, iterations=200):
        mesh = bpy.data.meshes.new('body')
        mesh.from_pydata(V.tolist(), [], F.tolist())
        self.o = bpy.data.objects.new('body', mesh)
        bpy.context.scene.collection.objects.link(self.o)
        group = self.o.vertex_groups.new(name='shoulders')
        for i, w in enumerate(mask):
            group.add([i], float(w), 'REPLACE')
        m = self.o.modifiers.new('relax', 'CORRECTIVE_SMOOTH')
        m.factor, m.iterations, m.vertex_group = .5, iterations, 'shoulders'
        m.rest_source, m.smooth_type = 'BIND', 'LENGTH_WEIGHTED'
        bpy.context.view_layer.objects.active = self.o
        with bpy.context.temp_override(object=self.o, active_object=self.o):
            bpy.ops.object.correctivesmooth_bind(modifier='relax')

    def __call__(self, X):
        self.o.data.vertices.foreach_set('co', X.astype(np.float32).ravel())
        self.o.data.update()
        out = np.empty(X.size, np.float32)
        self.o.evaluated_get(bpy.context.evaluated_depsgraph_get()).data.vertices.foreach_get('co', out)
        return out.reshape(-1, 3).astype(float)


def poses(which):
    if ':' in which:
        name, step = which.split(':')
        return clip_frames(name)[::int(step)]
    rng, out = np.random.default_rng(int(which[4:])), []
    for _ in range(28):
        a = bind_angles()
        for arm in ARMS:
            flex = rng.uniform(2.5, 3.6) if which == 'rand3' else rng.uniform(-1.4, 3.4)   # rand3: arms overhead
            a[arm] = [flex, rng.uniform(-.3, 1.), rng.uniform(-1.9, .3)]
        out.append(pose(BIND_O[0], [1, 0, 0, 0], a))
    return out


def main(glb, work, which):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    d = Dressed(glb, work)
    g, relax = d.kit['singlet'], Relax(d.V, d.F, d.mask)
    body, cloth = (d.V, d.J, d.W), (g.V, g.J, g.W)
    cloth_n = vertex_normals(g.V, g.F)
    offsets, normals, arms = [], [], []
    for R, o in poses(which):
        b = bones(R, o)
        Y = relax(skin(*body, b))
        N = vertex_normals(Y, d.F)
        Yc = g.on(Y, N)
        offsets.append(np.r_[unskin(*body, b, Y)[d.sel], unskin(*cloth, b, Yc)[d.singlet_sel]])
        normals.append(np.r_[(unrotate(*body, b, N) - d.N)[d.sel],
                             (unrotate(*cloth, b, vertex_normals(Yc, g.F)) - cloth_n)[d.singlet_sel]])
        arms.append([R[2].T @ R[a] for a in ARMS])
    np.savez(os.path.join(work, f"pose_{which.replace(':', '_')}.npz"),
             offsets=np.float32(offsets), normals=np.float32(normals), arms=np.array(arms))
    print(which, len(arms), 'poses')


if __name__ == '__main__':
    main(*sys.argv[1:4])
