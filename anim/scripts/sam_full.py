#!/usr/bin/env python3
"""Run SAM 3D Body (AmmarkoV/SAM3DBody-cpp, CPU) on tracked frames and keep the full result.

usage: sam_full.py out.json clipdir:n,clipdir:n,... [crop_size]

For every frame the crop is turned so the torso (from the RTMPose track <clipdir>.json) is upright,
because the model is weak on upside-down bodies. 3D points are turned back afterwards, so they are in
the camera axes of the original frame: x right, y down, z away from the camera.

Saved per frame: k2 (70x2 image px), k3 (70x3 m), sk (127x3 m, MHR skeleton joint centres),
cam_t, focal, global_rot, body_pose (as returned, i.e. in the turned crop), ang (crop rotation, deg),
err (median gap to RTMPose / torso length), swap (left/right closer to RTMPose when swapped).

TUMBLE_MODELS: the folder with the downloaded models (here SAM3DBody-cpp, built); they are not in the repository.
"""
import sys, json, ctypes as C, numpy as np, cv2, time, os
R = os.environ['TUMBLE_MODELS'] + '/SAM3DBody-cpp'
sys.path.insert(0, R + '/python')
import fsb_capi as F

out = sys.argv[1]
jobs = [(j.split(':')[0], int(j.split(':')[1])) for j in sys.argv[2].split(',')]
S = int(sys.argv[3]) if len(sys.argv) > 3 else 400
L = F.load_library(R + '/build')
h = C.c_void_p(L.fsb_create())
b = lambda s: (R + '/onnx/' + s).encode()
cfg = F.FsbConfig(onnx_dir=(R + '/onnx').encode(), gguf_path=b('pipeline.gguf'), yolo_path=b('yolo.onnx'), cuda_device=-1,
                  person_thresh=.5, person_nms_iou=.45, max_persons=1, focal_x=2000., focal_y=2000., zero_face_params=1)
assert L.fsb_load(h, C.byref(cfg))
L.fsb_process_bgr_boxes.argtypes = [C.c_void_p, C.c_void_p, C.c_int, C.c_int, C.c_void_p, C.c_int, C.c_float, C.c_void_p, C.c_int]
M = [5, 6, 7, 8, 62, 41, 9, 10, 11, 12, 13, 14]
hp = [5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16]
sw = [6, 5, 8, 7, 10, 9, 12, 11, 14, 13, 16, 15]


def one(im, p, t, a):
    ctr = (p.max(0) + p.min(0)) / 2
    A = cv2.getRotationMatrix2D((float(ctr[0]), float(ctr[1])), a, 1.)
    A[0, 2] += S / 2 - ctr[0]
    A[1, 2] += S / 2 - ctr[1]
    q = cv2.transform(p[None], A)[0]
    crop = np.ascontiguousarray(cv2.warpAffine(im, A, (S, S), flags=cv2.INTER_CUBIC, borderMode=cv2.BORDER_REPLICATE))
    lo, hi = q.min(0), q.max(0)
    m = .12 * (hi - lo).max()
    bx = (C.c_float * 4)(lo[0] - m, lo[1] - m, hi[0] + m, hi[1] + m)
    r = (F.FsbResult * 1)()
    if L.fsb_process_bgr_boxes(h, crop.ctypes.data, S, S, bx, 1, -1., r, 1) < 1:
        return None
    d = F.result_to_dict(r[0])
    k2 = cv2.transform(d['kps_2d'].reshape(1, 70, 2).astype(float), cv2.invertAffineTransform(A))[0]
    c0, s0 = np.cos(np.radians(a)), np.sin(np.radians(a))
    Rz = np.array([[c0, -s0, 0], [s0, c0, 0], [0, 0, 1]])
    k3 = d['kps_3d'].astype(float) @ Rz.T
    sk = d['skel_3d'].astype(float) @ Rz.T
    s = np.linalg.norm(t)
    e = np.median(np.linalg.norm(k2[M] - p[hp], axis=1)) / s
    f = np.median(np.linalg.norm(k2[M] - p[sw], axis=1)) / s
    return dict(k2=np.round(k2, 2).tolist(), k3=np.round(k3, 4).tolist(), sk=np.round(sk, 4).tolist(),
                cam_t=d['pred_cam_t'].tolist(), focal=float(d['focal_length']), global_rot=d['global_rot'].tolist(),
                body_pose=np.round(d['body_pose'], 4).tolist(), ang=float(a), has_skel=int(d['has_skel']),
                err=float(min(e, f)), swap=bool(f < e))


T = {d: json.load(open(d + '.json')) for d in {j[0] for j in jobs}}
res = {}
for d, n in jobs:
    t0 = time.time()
    p = np.array(T[d][str(n)]['xy'])
    im = cv2.imread(f'{d}/f_{n + 1:03d}.png')
    t = p[[5, 6]].mean(0) - p[[11, 12]].mean(0)
    up = np.degrees(np.arctan2(t[0], -t[1]))
    r = one(im, p, t, up)
    if r is None or r['err'] > .3:
        r2 = one(im, p, t, 0.)
        r = min([x for x in (r, r2) if x], key=lambda x: x['err'], default=None)
    res[f'{d}:{n}'] = r
    print('RES', d, n, r and round(r['err'], 2), r and r['swap'], '%.1fs' % (time.time() - t0), flush=True)
    json.dump(res, open(out, 'w'))
