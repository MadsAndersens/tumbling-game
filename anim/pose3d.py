"""Body-frame quantities from the 3D skeleton of the video-to-3D model (SAM 3D Body), for skills that are not
left/right symmetric (twists): arm and leg directions relative to the trunk, spine bend, engine arm angles.

Trunk frame: z = hip midpoint -> shoulder midpoint (the chord), y = to the athlete's left (hips and shoulders
together, made perpendicular to z), x = y cross z = forward (chest side). Camera coordinates of the model: x right,
y down, z away (right-handed). Directions are unit vectors in that frame; for the arms the frame's y comes from the
shoulder line alone, for the legs from the hip line alone. All of it is independent of where the camera stands."""
import numpy as np
from sag import J
from fit import NEUTRAL
from tumble_body import rot_x, rot_y

D2R = np.pi / 180


def unit(v):
    return v / max(1e-12, np.linalg.norm(v))


def frame_from(z, lat):
    z = unit(z)
    y = unit(lat - (lat @ z) * z)
    return np.stack([np.cross(y, z), y, z], 1)          # columns x, y, z


def body3d(e):
    sk = np.array(e['sk'])
    g = lambda n: sk[J[n]]
    mh, ms = (g('hip_l') + g('hip_r')) / 2, (g('sho_l') + g('sho_r')) / 2
    z = ms - mh
    Rt = frame_from(z, (g('hip_l') - g('hip_r')) + (g('sho_l') - g('sho_r')))      # trunk frame
    Rs = frame_from(z, g('sho_l') - g('sho_r'))                                  # shoulder-line frame
    Rh = frame_from(z, g('hip_l') - g('hip_r'))                                  # hip-line frame
    out = dict(Rt=Rt, Rs=Rs, Rh=Rh, torso=float(np.linalg.norm(z)))
    for s in 'lr':
        ua = unit(g('elb_' + s) - g('sho_' + s)); fa = unit(g('wri_' + s) - g('elb_' + s))
        out['ua_' + s] = Rs.T @ ua; out['fa_' + s] = Rs.T @ fa
        out['elb_' + s] = float(np.arccos(np.clip(ua @ fa, -1, 1)))
        th = unit(g('knee_' + s) - g('hip_' + s)); sh = unit(g('ank_' + s) - g('knee_' + s))
        out['th_' + s] = Rh.T @ th; out['sh_' + s] = Rh.T @ sh
        out['knee_' + s] = float(np.arccos(np.clip(th @ sh, -1, 1)))
        out['hip_' + s] = float(np.arctan2(out['th_' + s][0], -out['th_' + s][2]))     # thigh flexion against the chord
        out['wr_' + s] = Rs.T @ (g('wri_' + s) - ms) / out['torso']               # wrist from the shoulder midpoint, in torso lengths
    # shoulders against hips about the long axis (rad, + = shoulders turned to the left of the hips)
    a = Rh.T @ Rs[:, 1]
    out['sho_twist'] = float(np.arctan2(-a[0], a[1]))
    # spine and head pitch against the chord in the body's own sagittal plane (+ = leaning to the chest side),
    # minus the model's neutral-stance offsets (as fit.features does for the side view)
    spT = sk[J['sp2']] + 0.58 * (sk[J['sp3']] - sk[J['sp2']])
    for name, a_, b_, neu in (('pelT', mh, sk[J['sp1']], NEUTRAL['pelvis']), ('abdT', sk[J['sp1']], spT, NEUTRAL['abdomen']),
                              ('thxT', spT, sk[J['neck']], NEUTRAL['thorax']), ('headT', sk[J['neck']], sk[J['head_top']], NEUTRAL['head_sam'])):
        d = Rt.T @ unit(b_ - a_)
        out[name] = float(np.arctan2(d[0], d[2]) - neu)
        out[name + '_side'] = float(np.arcsin(np.clip(d[1], -1, 1)))
    # head turn: the ear line against the shoulder line about the long axis (+ = head turned to the left)
    return out


def shoulder_angles(d, side):
    """Engine shoulder flexion and abduction (rad) for an upper-arm direction d (shoulder frame, unit). The arm hangs
    along -z at (0, 0); flexion lifts it forward, abduction outward: d = (sin f cos A, +-sin A, -cos f cos A).
    Straight out to the side the flexion is not defined, and behind that it would jump. So an arm that is near the
    horizontal is kept a little in front of the body's plane and at most 75 deg out: a raise through the side then
    runs through flexion 0 -> 90 -> 180 without a jump (and looks like a raise in the shoulder blade's own plane).
    The hold is whole at the horizontal and fades out toward 37 deg from the vertical (|z| = 0.8), where an arm
    behind the body's plane has an ordinary flexion again. It has to fade: switched off at once, an arm that comes
    down through the side behind the plane jumps by its whole distance from the plane in one frame (the full twist's
    right arm did, 16 deg, until 2026-12-23)."""
    d = unit(np.array(d, float))
    x = d[0]
    u = 1 - abs(d[2]) / 0.8
    if u > 0:
        lim = 0.26 * u ** 0.5
        held = 0.5 * (d[0] + lim + np.sqrt((d[0] - lim) ** 2 + 0.05 ** 2))      # soft maximum of d[0] and lim
        x = d[0] + u * u * (3 - 2 * u) * (held - d[0])
    out = d[1] if side == 'l' else -d[1]
    A = np.arcsin(np.clip(out, -1, 1))
    A = min(A, 75 * D2R)
    f = np.arctan2(x, -d[2])
    if f < -np.pi / 2:          # arm up and slightly behind: keep it on the 180 deg branch
        f += 2 * np.pi
    return f, A


def arm_dir(f, A, side):
    s = 1.0 if side == 'l' else -1.0
    return np.array([np.sin(f) * np.cos(A), s * np.sin(A), -np.cos(f) * np.cos(A)])


def upper_frame(f, A, side):
    """Rotation of the upper arm against the shoulder frame for flexion f and abduction A (no axial rotation)."""
    return rot_y(-f) @ rot_x((1.0 if side == 'l' else -1.0) * A)


def elbow_plane(f, A, fa, side):
    """Axial rotation of the upper arm (engine `rot`) that puts the forearm direction fa (shoulder frame) in the
    elbow's bending plane, and the elbow flexion."""
    v = upper_frame(f, A, side).T @ unit(np.asarray(fa, float))
    e = np.arccos(np.clip(-v[2], -1, 1))
    rho = np.arctan2(v[1], v[0]) * (1.0 if side == 'l' else -1.0)
    return rho, e


def natural_bend(d):
    """Direction in which the elbow of a straight arm would bend (unit, across the arm), by a smooth rule that agrees
    with the engine's flexion-only convention: forward for a hanging arm, up for an arm held forward, back for an
    arm overhead; forward and up for an arm held out to the side."""
    d = unit(np.asarray(d, float))
    g = np.array([-d[2] + 0.7 * abs(d[1]), 0.0, d[0] + 0.7 * abs(d[1])])
    g = g - (g @ d) * d
    n = np.linalg.norm(g)
    return g / n if n > 1e-6 else np.array([1.0, 0, 0])


def arm_solve(ua, fa, elbow, side):
    """Engine angles (shoulder flex, abd, rot) for an upper-arm direction ua and forearm direction fa (shoulder
    frame) and the elbow flexion to use (rad). The axial rotation follows the forearm when the elbow is bent and the
    natural rule when the arm is straight."""
    f, A = shoulder_angles(ua, side)
    d = arm_dir(f, A, side)
    b = natural_bend(d)
    rho_n, _ = elbow_plane(f, A, np.cos(0.3) * d + np.sin(0.3) * b, side)
    rho_b, e_dir = elbow_plane(f, A, fa, side)
    w = np.clip((np.sin(min(e_dir, np.pi / 2)) - 0.2) / 0.35, 0, 1) * np.clip(np.sin(min(elbow, np.pi / 2)) / 0.4, 0, 1)
    dr = (rho_b - rho_n + np.pi) % (2 * np.pi) - np.pi
    return f, A, rho_n + w * dr
