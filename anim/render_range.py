"""Prepare a frame range of a tracked video for render/compare.py and run it.
usage: render_range.py framesdir track.json pan.json|none first last ref_frame:clip_time clip.json out_prefix pxm [yaw] [win] [up] [cols]
pan.json: {frame n: {A: 2x3 similarity frame n-1 -> n}} from twist/pan_range.py; pxm is then pixels per metre in the
pan-compensated coordinates of that file's first frame. With `none` the crop just follows the trunk and pxm is the
athlete's size in the frame itself (use this when the background's scale change is not the athlete's, as in a pan
across a hall). The frames are linked into a scratch folder and renumbered from 0, because compare.py wants a track
that starts at frame 0."""
import sys, os, json, subprocess, tempfile
import numpy as np
d, tr, pan, a, b, ref, clip, out, wpxm = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), int(sys.argv[5]), sys.argv[6], sys.argv[7], sys.argv[8], float(sys.argv[9])
yaw = sys.argv[10] if len(sys.argv) > 10 else '195'
win = sys.argv[11] if len(sys.argv) > 11 else '520x520'
up = sys.argv[12] if len(sys.argv) > 12 else '1.25'
cols = sys.argv[13] if len(sys.argv) > 13 else '8'
T = json.load(open(tr)); Pn = json.load(open(pan)) if pan != 'none' else None
tmp = tempfile.mkdtemp(prefix='rng_')
os.makedirs(tmp + '/fr')
tt, pp = {}, []
S = np.eye(3); scale = {}
if Pn:
    p0 = min(int(k) for k in Pn) - 1                          # first frame of the pan file = world frame
    for n in range(p0, b + 1):
        if n > p0:
            A = np.vstack([Pn[str(n)]['A'], [0, 0, 1]]); S = S @ np.linalg.inv(A)
        scale[n] = float(np.hypot(S[0, 0], S[1, 0]))
for i, n in enumerate(range(a, b + 1)):
    os.symlink(os.path.abspath('%s/f_%03d.png' % (d, n + 1)), '%s/fr/f_%03d.png' % (tmp, i + 1))
    tt[str(i)] = T[str(n)]
    if i and Pn:
        A = Pn[str(n)]['A']; pp.append([A[0][2], A[1][2], Pn[str(n)]['inl'], A])
json.dump(tt, open(tmp + '/track.json', 'w'))
if Pn: json.dump(pp, open(tmp + '/pan.json', 'w'))
rn, rt = ref.split(':')
# compare.py's world is its own first frame (a): px per metre at the reference frame
pxm = wpxm / scale[int(rn)] if Pn else wpxm
cmd = ['python3', os.path.dirname(os.path.abspath(__file__)) + '/render/compare.py', '--frames', tmp + '/fr', '--track', tmp + '/track.json'] + (['--pan', tmp + '/pan.json'] if Pn else []) + ['--times', 'even',
       '--first', '0', '--last', str(b - a), '--clip', clip, '--ref', '%d:%s' % (int(rn) - a, rt), '--pxm', '%.1f' % pxm, '--yaw', yaw, '--win', win, '--up', up, '--cols', cols,
       '--vfollow', '--out', out]
print(' '.join(cmd)); print('px per metre at the reference frame: %.1f' % pxm)
subprocess.run(cmd, check=True)
