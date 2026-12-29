"""RTMPose-x (halpe26) tracker for one athlete, crops tried at several rotations.

usage: track2.py dir first last cx cy H threads [out.json]
  dir: frames f_%03d.png (file index = n + 1), first/last: frame numbers n, cx cy: athlete centre in frame `first`,
  H: crop height in source px (about 1.25 x standing height). Writes {n: {xy[26][2], score[26], c}}.
  TUMBLE_MODELS: the folder with the downloaded models (here rtm/m.onnx); they are not in the repository.
"""
import cv2, json, sys, numpy as np, onnxruntime as ort, os
d, first, last, cx, cy, H, thr = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), float(sys.argv[4]), float(sys.argv[5]), float(sys.argv[6]), int(sys.argv[7])
outp = sys.argv[8] if len(sys.argv) > 8 else d + '.json'
o = ort.SessionOptions(); o.intra_op_num_threads = thr
S = ort.InferenceSession(os.environ['TUMBLE_MODELS'] + '/rtm/m.onnx', o, providers=['CPUExecutionProvider']); inn = S.get_inputs()[0].name
M = np.array([123.675, 116.28, 103.53]); D = np.array([58.395, 57.12, 57.375])
k = H / 185.


def run(im, cx, cy, a):
    s = 384 / H; A = cv2.getRotationMatrix2D((cx, cy), a, s); A[0, 2] += 144 - cx; A[1, 2] += 192 - cy
    c = cv2.warpAffine(im, A, (288, 384), flags=cv2.INTER_AREA if s < 1 else cv2.INTER_CUBIC, borderMode=cv2.BORDER_REPLICATE)
    a_, b = S.run(None, {inn: ((c[:, :, ::-1] - M) / D).transpose(2, 0, 1)[None].astype(np.float32)})
    p = np.stack([a_[0].argmax(1) / 2, b[0].argmax(1) / 2], 1); sc = np.minimum(a_[0].max(1), b[0].max(1))
    return cv2.transform(p[None].astype(float), cv2.invertAffineTransform(A))[0], sc, a


q = lambda r: r[1][5:17].mean()
out = {}; lasta = 0; v = np.zeros(2); c = np.array([cx, cy])
for n in range(first, last + 1):
    im = cv2.imread('%s/f_%03d.png' % (d, n + 1)); g = c + v * .7; f0 = n == first
    R = [run(im, *g, lasta + a) for a in (range(0, 360, 30) if f0 else (-60, -30, 0, 30, 60))]; b = max(R, key=q)
    if q(b) < .6 and not f0: b = max(R + [run(im, *g, lasta + a) for a in (90, 120, 150, 180, 210, 240, 270)], key=q)
    p = b[0][5:17]; m = (p.max(0) + p.min(0)) / 2
    if q(b) > .35:
        b2 = run(im, *m, b[2]); b = max((b, b2), key=q); p = b[0][5:17]; m = (p.max(0) + p.min(0)) / 2
        v = np.clip(m - c, -25 * k, 25 * k) if not f0 else v; c = m; lasta = b[2]
    out[n] = dict(xy=b[0].tolist(), score=b[1].tolist(), c=c.tolist())
    json.dump(out, open(outp, 'w'))
print(d, 'frames', len(out), 'median score %.2f' % np.median([np.mean(o['score'][5:17]) for o in out.values()]),
      'low', [n for n in out if np.mean(out[n]['score'][5:17]) < .5])
