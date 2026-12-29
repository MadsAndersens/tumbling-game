"""Side-view (sagittal) features from the video-to-3D model (SAM 3D Body) and the 2D tracker (RTMPose).

For skills without twist the body is left/right symmetric, so the midpoints of left/right joint pairs lie in the
sagittal plane. Their image positions are reliable in both estimators (the model's depth is not), so segment
directions are measured in the image, with the horizontal stretched by 1/cos(view yaw).

Pitch convention (engine): a segment's long axis (local +z, pointing from its lower/outer joint to its upper/inner
joint: knee->hip, ankle->knee, hip->shoulder, elbow->shoulder, wrist->elbow, neck->head) has pitch
beta = atan2(-dX, dZ), X = direction of travel, Z = up; the body faces -X, so leaning forward is positive and a
backward somersault makes the pitch fall. Foot: heel->toe direction (-cos b, -sin b).
"""
import json
import numpy as np

# SAM 3D Body: MHR-70 keypoints (k3) and MHR-127 skeleton joints (sk, true layout found empirically)
K = dict(nose=0, ear_l=3, ear_r=4, sho_l=5, sho_r=6, elb_l=7, elb_r=8, hip_l=9, hip_r=10, knee_l=11, knee_r=12,
         ank_l=13, ank_r=14, btoe_l=15, stoe_l=16, heel_l=17, btoe_r=18, stoe_r=19, heel_r=20, wri_r=41, wri_l=62, neck=69)
J = dict(root=1, hip_l=2, knee_l=3, ank_l=4, ball_l=8, hip_r=18, knee_r=19, ank_r=20, ball_r=24, sp0=34, sp1=35, sp2=36,
         sp3=37, sho_r=39, elb_r=40, wri_r=42, sho_l=75, elb_l=76, wri_l=78, neck=110, head=113, head_top=126)
# right-hand keypoints 21..40, left hand 42..61 (thumb..pinky, 4 per finger from tip); middle finger tip indices
HAND_R = list(range(21, 41))
HAND_L = list(range(42, 62))
# RTMPose halpe26
H26 = dict(nose=0, sho_l=5, sho_r=6, elb_l=7, elb_r=8, wri_l=9, wri_r=10, hip_l=11, hip_r=12, knee_l=13, knee_r=14,
           ank_l=15, ank_r=16, head=17, neck=18, hip=19, btoe_l=20, btoe_r=21, stoe_l=22, stoe_r=23, heel_l=24, heel_r=25)


def wrap(a, lo=-np.pi):
    """Wrap angle(s) into [lo, lo + 2 pi)."""
    return (np.asarray(a) - lo) % (2 * np.pi) + lo


def pitch(d):
    return np.arctan2(-d[..., 0], d[..., 1])


def foot_pitch(d):
    return np.arctan2(-d[..., 1], -d[..., 0])


def sam_points(e, mirror=False):
    """Sagittal points (X, Z) in metres from one SAM result, plus the lateral axis for the view yaw."""
    k3 = np.array(e['k3'])
    sk = np.array(e['sk'])
    sx = -1.0 if mirror else 1.0
    P = lambda v: np.array([sx * v[0], -v[1]])
    mid = lambda a, b: P((a + b) / 2)
    p = {}
    p['hip'] = mid(sk[J['hip_l']], sk[J['hip_r']])
    p['knee'] = mid(sk[J['knee_l']], sk[J['knee_r']])
    p['ank'] = mid(sk[J['ank_l']], sk[J['ank_r']])
    p['sho'] = mid(sk[J['sho_l']], sk[J['sho_r']])
    p['elb'] = mid(sk[J['elb_l']], sk[J['elb_r']])
    p['wri'] = mid(sk[J['wri_l']], sk[J['wri_r']])
    p['heel'] = mid(k3[K['heel_l']], k3[K['heel_r']])
    p['toe'] = P((k3[K['btoe_l']] + k3[K['stoe_l']] + k3[K['btoe_r']] + k3[K['stoe_r']]) / 4)
    p['ball'] = mid(sk[J['ball_l']], sk[J['ball_r']])
    p['neck'] = P(sk[J['neck']])
    p['head_top'] = P(sk[J['head_top']])
    p['sp1'] = P(sk[J['sp1']])
    p['spT'] = P(sk[J['sp2']] + 0.58 * (sk[J['sp3']] - sk[J['sp2']]))
    p['hand'] = P((k3[HAND_L].mean(0) + k3[HAND_R].mean(0)) / 2)
    for s in 'lr':
        for n in ('hip', 'knee', 'ank', 'sho', 'elb', 'wri'):
            p[n + '_' + s] = P(sk[J[n + '_' + s]])
        p['heel_' + s] = P(k3[K['heel_' + s]])
        p['toe_' + s] = P((k3[K['btoe_' + s]] + k3[K['stoe_' + s]]) / 2)
    # lateral axis (left - right) in camera x (right), z (away); mirrored views flip x
    lat = (sk[J['hip_l']] - sk[J['hip_r']]) + (sk[J['sho_l']] - sk[J['sho_r']])
    p['_lat'] = np.array([sx * lat[0], lat[2], lat[1]])
    p['_y3'] = {n: (sk[J[n + '_l']] - sk[J[n + '_r']]) for n in ('hip', 'knee', 'ank', 'sho', 'elb', 'wri')}
    return p


def rtm_points(xy, score, mirror=False, thr=0.3):
    xy = np.array(xy, float)
    sc = np.array(score, float)
    sx = -1.0 if mirror else 1.0
    P = lambda v: np.array([sx * v[0], -v[1]])
    p, w = {}, {}

    def pair(name, a, b):
        p[name] = P((xy[a] + xy[b]) / 2)
        w[name] = min(sc[a], sc[b])
        p[name + '_l'], p[name + '_r'] = P(xy[a]), P(xy[b])
        w[name + '_l'], w[name + '_r'] = sc[a], sc[b]
    for n in ('hip', 'knee', 'ank', 'sho', 'elb', 'wri', 'heel'):
        pair(n, H26[n + '_l'], H26[n + '_r'])
    toes = [H26['btoe_l'], H26['stoe_l'], H26['btoe_r'], H26['stoe_r']]
    p['toe'] = P(xy[toes].mean(0))
    w['toe'] = sc[toes].min()
    for s in 'lr':
        p['toe_' + s] = P((xy[H26['btoe_' + s]] + xy[H26['stoe_' + s]]) / 2)
        w['toe_' + s] = min(sc[H26['btoe_' + s]], sc[H26['stoe_' + s]])
    p['neck'] = P(xy[H26['neck']])
    w['neck'] = sc[H26['neck']]
    p['head_top'] = P(xy[H26['head']])
    w['head_top'] = sc[H26['head']]
    return p, w


def view_cos(lat):
    """cos of the view yaw (0 = exactly side-on) from the lateral axis in camera (x, z, y)."""
    return abs(lat[1]) / max(1e-9, np.hypot(lat[0], lat[1]))


SEGS = [('shank', 'ank', 'knee'), ('thigh', 'knee', 'hip'), ('trunk', 'hip', 'sho'), ('uparm', 'elb', 'sho'),
        ('forearm', 'wri', 'elb'), ('head', 'neck', 'head_top')]


def pitches(p, c=1.0, w=None, sides=True):
    """Absolute pitch of each segment from sagittal points p (X divided by c = cos view yaw). Returns
    ({name: angle}, {name: weight})."""
    out, ww = {}, {}

    def d(a, b):
        v = p[b] - p[a]
        return np.array([v[0] / c, v[1]])
    for name, a, b in SEGS:
        out[name] = float(pitch(d(a, b)))
        ww[name] = 1.0 if w is None else float(min(w[a], w[b]))
    out['foot'] = float(foot_pitch(d('heel', 'toe')))
    ww['foot'] = 1.0 if w is None else float(min(w['heel'], w['toe']))
    if sides:
        for s in 'lr':
            for name, a, b in SEGS[:5]:
                if name == 'trunk':
                    continue
                out[name + '_' + s] = float(pitch(d(a + '_' + s, b + '_' + s)))
                ww[name + '_' + s] = 1.0 if w is None else float(min(w[a + '_' + s], w[b + '_' + s]))
            out['foot_' + s] = float(foot_pitch(d('heel_' + s, 'toe_' + s)))
            ww['foot_' + s] = 1.0 if w is None else float(min(w['heel_' + s], w['toe_' + s]))
    if 'sp1' in p:
        out['pelvis'] = float(pitch(d('hip', 'sp1')))
        out['abdomen'] = float(pitch(d('sp1', 'spT')))
        out['thorax'] = float(pitch(d('spT', 'neck')))
        out['hand'] = float(pitch(d('hand', 'wri')))
        for n in ('pelvis', 'abdomen', 'thorax', 'hand'):
            ww[n] = 1.0
    return out, ww


def load_sam(files):
    S = {}
    for f in files:
        S.update(json.load(open(f)))
    return {k: v for k, v in S.items() if v}
