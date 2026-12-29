"""Camera motion between consecutive frames (similarity from background SIFT matches, athlete masked).
usage: pan_range.py clipdir track.json first last out.json"""
import cv2, numpy as np, sys, json
d, tr, a, b, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
T = json.load(open(tr)); sift = cv2.SIFT_create(2500); pk = None; res = {}
for n in range(a, b + 1):
    g = cv2.imread('%s/f_%03d.png' % (d, n + 1), 0)
    m = np.full(g.shape, 255, np.uint8)
    if str(n) in T:
        p = np.array(T[str(n)]['xy']); lo = p.min(0) - 40; hi = p.max(0) + 40
        m[max(0, int(lo[1])):int(hi[1]), max(0, int(lo[0])):int(hi[0])] = 0
    k = sift.detectAndCompute(g, m)
    if pk is not None:
        mt = [x for x, y in cv2.BFMatcher().knnMatch(pk[1], k[1], k=2) if x.distance < .7 * y.distance]
        A, inl = cv2.estimateAffinePartial2D(np.float32([pk[0][x.queryIdx].pt for x in mt]), np.float32([k[0][x.trainIdx].pt for x in mt]), ransacReprojThreshold=1.5)
        res[n] = dict(A=A.tolist(), inl=int(inl.sum()), n=len(mt))
    pk = k
json.dump(res, open(out, 'w'))
print(out, 'inliers min %d median %d' % (min(r['inl'] for r in res.values()), int(np.median([r['inl'] for r in res.values()]))))
