"""The body skin with the cut kit tied to it, so the kit follows whatever the skin does."""
import os

import numpy as np
import trimesh

from game_skin import BIND_O, S, dense, keep_chain, load_part, top4


def vertex_normals(V, F):
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    N = np.zeros_like(V)
    for k in range(3):
        for c in range(3):
            N[:, c] += np.bincount(F[:, k], n[:, c], len(V))
    return N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)


class Garment:
    """Each vertex sits on a point of a skin triangle, `off` metres out along the skin normal."""

    def __init__(self, npz, V, F, N, D):
        self.data = dict(np.load(npz))
        self.F = self.data['F']
        mesh = trimesh.Trimesh(V, F, process=False)
        at, _, t = trimesh.proximity.closest_point(mesh, self.data['V'])
        self.tri, self.bc = F[t], trimesh.triangles.points_to_barycentric(mesh.triangles[t], at)
        self.off = np.maximum(((self.data['V'] - at) * self._normal(N)).sum(1), .0025)
        self.V = self.on(V, N)
        self.J, self.W = top4(keep_chain(self._mix(D)), .01)

    def _mix(self, X):
        return np.einsum('ni,nij->nj', self.bc, X[self.tri])

    def _normal(self, N):
        n = self._mix(N)
        return n / np.linalg.norm(n, axis=1, keepdims=True)

    def on(self, V, N):
        """Garment vertices for a posed skin."""
        return self._mix(V) + self._normal(N) * self.off[:, None]


class Dressed:
    def __init__(self, glb, work):
        b = load_part(glb, 'body')
        self.V, self.F, self.J, self.W, self.inv = b['V'], b['F'], b['J'], b['W'], b['inv']
        self.N = vertex_normals(self.V, self.F)
        D = dense(self.J, self.W)
        self.kit = {n: Garment(os.path.join(work, f'kit_{n}.npz'), self.V, self.F, self.N, D) for n in ('singlet', 'shorts')}
        # the correction works in a ball round each shoulder: full to RELAX_BALL[0], gone at RELAX_BALL[1]
        # (default 17 / 26 cm; 13 / 21 left a fold at the front armpit with the arms up), never on the head
        full, gone = (float(x) for x in os.environ.get('RELAX_BALL', '.17,.26').split(','))
        d = np.min([np.linalg.norm(self.V - (BIND_O[S['upperarm_' + s]] + [0, y, -.06]), axis=1)
                    for s, y in (('l', -.02), ('r', .02))], axis=0)
        self.mask = np.clip((gone - d) / (gone - full), 0, 1) * (self.J[:, 0] != S['head'])
        self.sel = np.nonzero(self.mask > 0)[0]
        self.singlet_sel = np.nonzero(np.isin(self.kit['singlet'].tri, self.sel).any(1))[0]
