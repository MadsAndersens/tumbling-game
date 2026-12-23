"""Twist and somersault angles per frame of the four twisting layouts (video f3951872, 'twm' cut) and the plain
layout (video f29b0cd5, 'laym' cut), from SAM 3D Body skeletons and the RTMPose track.
Angles: som = pitch of the hip->shoulder axis in the image (unwrapped, deg, falls in a backward somersault);
tw_h / tw_s = angle of the hip / shoulder left-right axis around the long axis, against the camera's depth axis
(undirected, unwrapped, deg); w2 = shoulder width seen across the trunk axis in the image / torso length (2D check).
"""
import json, sys
import numpy as np
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from sag import J, K, H26
from paths import DATA as W
PASSES = dict(half=('twm', 'sf_p1.json', 'twm_p1.json'), full=('twm', 'sf_p2.json', 'twm_p2.json'), one_half=('twm', 'sf_p3.json', 'twm_p3.json'),
              double=('twm', 'sf_p4.json', 'twm_p4.json'), layout=('laym', 'sf_m_A.json', 'laym.json'))


def unwrap_mod(a, period):
    a = np.asarray(a, float); out = a.copy()
    for i in range(1, len(a)):
        d = (a[i] - out[i - 1] + period / 2) % period - period / 2
        out[i] = out[i - 1] + d
    return out


def series(name):
    clip, sf, tr = PASSES[name]
    Sm = json.load(open(W + sf)); T = json.load(open(W + tr))
    ns = sorted(int(k.split(':')[1]) for k in Sm if Sm[k])
    rows = []
    for n in ns:
        e = Sm['%s:%d' % (clip, n)]
        sk = np.array(e['sk'])
        hipl, hipr, shl, shr = sk[J['hip_l']], sk[J['hip_r']], sk[J['sho_l']], sk[J['sho_r']]
        mh, ms = (hipl + hipr) / 2, (shl + shr) / 2
        u = ms - mh; L = np.linalg.norm(u); u = u / L
        z = np.array([0, 0, 1.0]); ed = z - (z @ u) * u; ed /= np.linalg.norm(ed); ep = np.cross(u, ed)
        ang = lambda l: np.degrees(np.arctan2(l @ ep, l @ ed))
        r = dict(n=n, t=n / 25.0, som=np.degrees(np.arctan2(u[0], -u[1])),          # mirrored x (travel right to left), y down
                 tw_h=ang(hipl - hipr), tw_s=ang(shl - shr), uz=u[2])
        # arms: elevation of each upper arm from the long axis (0 = overhead, 180 = down along the trunk), elbow bend
        for s in 'lr':
            ua = sk[J['elb_' + s]] - sk[J['sho_' + s]]; fa = sk[J['wri_' + s]] - sk[J['elb_' + s]]
            r['arm_' + s] = np.degrees(np.arccos(np.clip(ua @ u / np.linalg.norm(ua), -1, 1)))
            r['elb_' + s] = np.degrees(np.arccos(np.clip(ua @ fa / np.linalg.norm(ua) / np.linalg.norm(fa), -1, 1)))
            # wrist distance from the long axis through the chest (m): small = wrapped in
            w = sk[J['wri_' + s]] - ms; r['wr_' + s] = float(np.linalg.norm(w - (w @ u) * u)); r['wu_' + s] = float(w @ u)
        # legs: hip angle (thigh against the long axis), knee
        th = (sk[J['knee_l']] + sk[J['knee_r']]) / 2 - mh; shk = (sk[J['ank_l']] + sk[J['ank_r']]) / 2 - (sk[J['knee_l']] + sk[J['knee_r']]) / 2
        r['hip'] = np.degrees(np.arccos(np.clip(-(th @ u) / np.linalg.norm(th), -1, 1)))
        r['knee'] = np.degrees(np.arccos(np.clip(th @ shk / np.linalg.norm(th) / np.linalg.norm(shk), -1, 1)))
        if str(n) in T:
            xy = np.array(T[str(n)]['xy']); sc = np.array(T[str(n)]['score'])
            h2 = (xy[H26['hip_l']] + xy[H26['hip_r']]) / 2; s2 = (xy[H26['sho_l']] + xy[H26['sho_r']]) / 2
            ax = s2 - h2; tl = np.linalg.norm(ax); ax = ax / tl
            sv = xy[H26['sho_l']] - xy[H26['sho_r']]; hv = xy[H26['hip_l']] - xy[H26['hip_r']]
            r['w2'] = float(ax[0] * sv[1] - ax[1] * sv[0]) / tl; r['w2h'] = float(ax[0] * hv[1] - ax[1] * hv[0]) / tl
            r['som2'] = np.degrees(np.arctan2(-ax[0], -ax[1])); r['torso_px'] = tl
            r['hipy'] = h2[1]; r['hipx'] = h2[0]
            r['footy'] = float(max(xy[[H26['btoe_l'], H26['btoe_r'], H26['heel_l'], H26['heel_r']], 1])); r['anky'] = float(xy[[15, 16], 1].mean())
            r['ankx'] = float(xy[[15, 16], 0].mean())
        rows.append(r)
    for k in ('som', 'som2'):
        v = np.array([r.get(k, np.nan) for r in rows]); m = ~np.isnan(v)
        v[m] = np.degrees(np.unwrap(np.radians(v[m])))
        for r, x in zip(rows, v): r[k] = x
    for k in ('tw_h', 'tw_s'):
        v = unwrap_mod([r[k] for r in rows], 180.0)
        for r, x in zip(rows, v): r[k] = x
    return rows


if __name__ == '__main__':
    for name in sys.argv[1:] or PASSES:
        rows = series(name)
        print('---', name)
        print('   n     t |    som  som2 | tw_hip tw_sho | w2sho w2hip | armL armR elbL elbR | wrL  wrR (m from axis) | hip knee | torso px, hip y, foot y')
        for r in rows:
            print('%4d %5.2f | %6.0f %5.0f | %6.0f %6.0f | %5.2f %5.2f | %4.0f %4.0f %4.0f %4.0f | %4.2f %4.2f | %3.0f %3.0f | %4.0f %4.0f %4.0f' % (
                r['n'], r['t'], r['som'], r.get('som2', np.nan), r['tw_h'], r['tw_s'], r.get('w2', np.nan), r.get('w2h', np.nan), r['arm_l'], r['arm_r'], r['elb_l'], r['elb_r'],
                r['wr_l'], r['wr_r'], r['hip'], r['knee'], r.get('torso_px', np.nan), r.get('hipy', np.nan), r.get('footy', np.nan)))
