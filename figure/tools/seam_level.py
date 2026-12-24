"""Level colour steps across UV seams of a photo-textured mesh.

The Rocketbox body photo does not match across some of its UV seams (worst in the armpit: pale torso
side against the darker arm, only seen with the arms raised). Each seam vertex has two or more texture
copies; the colours sampled at the copies are pulled to their mean, and that per-copy offset fades into
its own UV island over the mesh (FADE passes of neighbour averaging, decay per pass), then is baked into
the texture as an additive offset."""
import numpy as np
from scipy import ndimage as ndi
from scipy import sparse

FADE, DECAY = 160, 0.985


def level(col, vid, Fs, UV, bk, mask=None):
    """col (H,W,3) uint8 atlas; vid split->welded; Fs faces of the split mesh; UV split uvs (v down).
    Returns the levelled atlas and the per-split-vertex offsets."""
    H, W = col.shape[:2]
    blur = ndi.gaussian_filter(col.astype(float), (3, 3, 0))
    x = np.clip((UV[:, 0] % 1) * W, 0, W - 1).astype(int); y = np.clip((UV[:, 1] % 1) * H, 0, H - 1).astype(int)
    c = blur[y, x]
    n = len(vid)
    counts = np.bincount(vid)
    seam = counts[vid] > 1
    mean = np.zeros((counts.size, 3))
    for k in range(3):
        mean[:, k] = np.bincount(vid, c[:, k], counts.size) / np.maximum(counts, 1)
    d = np.where(seam[:, None], mean[vid] - c, 0.0)
    if mask is not None:
        d *= mask[:, None]
    fixed = seam.copy()
    E = np.vstack([Fs[:, [0, 1]], Fs[:, [1, 2]], Fs[:, [2, 0]]])
    A = sparse.coo_matrix((np.ones(2 * len(E)), (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), shape=(n, n)).tocsr()
    A.data[:] = 1
    P = sparse.diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A
    d0 = d.copy(); X = d.copy()
    for _ in range(FADE):
        X = DECAY * (P @ X)
        X[fixed] = d0[fixed]
    off = bk.image(bk.interp(X))                     # square bake
    from PIL import Image
    big = np.dstack([np.asarray(Image.fromarray(np.clip(off[..., k] + 128, 0, 255).astype(np.uint8)).resize((W, H), Image.BILINEAR)).astype(float) - 128
                     for k in range(3)])
    out = np.clip(col.astype(float) + big, 0, 255).astype(np.uint8)
    return out, X
