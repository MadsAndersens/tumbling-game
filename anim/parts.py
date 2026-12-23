#!/usr/bin/env python3
"""Reusable parts cut out of the published skill clips.

    python3 parts.py [--out DIR]         write DIR/parts.json and DIR/twist_poses.json (default: the clips folder)
    python3 parts.py --check             print the checks only, write nothing
    python3 parts.py --sheet poses.jpg   the held poses and touchdown poses on the game figure, to look at

Nothing in the two files is drawn by hand: every part is a cut from a clip in the clips folder, so one run brings
the parts up to date after a clip has been rebuilt. A part is one of

  takeoff    the floor contact of a skill, pelvis root every frame: plays as the kinematic contact
  position   a body shape in the air as three stretches of joint angles (the way in, the hold, the way out), each
             with the time it took in the clip. A longer flight holds the hold for longer, so a double is the
             single's shape held for longer
  twist      per amount of twist: the arm wrap (in, hold, out), the twist over the flight, and the bend of hips
             and spine in the plane of the somersault (the bend stays in that plane while the body turns in it)
  landing    the way into a touchdown pose and what follows on the floor, pelvis root every frame

Angles are the clips' own: a = tumble::Pose {flex, abd, rot} in Seg order, radians. The twist value `tw` is in turns
(1.0 = one full twist), as in the clips."""
import sys, os, json, subprocess, tempfile
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import CLIPS, RENDER
from tumble_body import Body, S, SEG, SIGN, G, rot_x, rot_y, rot_z

DT = 1 / 120
TAU = 2 * np.pi
D2R = np.pi / 180
UNITS = 'm, rad, s; x travel, y left, z up; q = w,x,y,z; a = tumble::Pose {flex, abd, rot} in Seg order; tw in turns'
ARMS = [S[n] for n in ('upperarm_l', 'forearm_l', 'hand_l', 'upperarm_r', 'forearm_r', 'hand_r')]
WRAP_SEG = [S['head']] + ARMS
BEND = ['abdomen', 'thorax', 'thigh_l', 'thigh_r']

TAKEOFFS = [  # part, clip, what it is
    ('whip', 'whip', 'whip out of a whip'),
    ('whip_after_round_off', 'whip_from_round_off', 'the first whip, out of the round-off'),
    ('handspring', 'back_handspring', 'back handspring out of a whip'),
    ('handspring_after_round_off', 'back_handspring_from_round_off', 'back handspring out of the round-off'),
    ('salto_straight', 'back_layout', 'block into a straight single, arms up (the twisting singles: see twists)'),
    ('salto_tuck', 'back_tuck', 'block into a tucked single: the straight block finished early and held'),
    ('salto_pike', 'back_pike', 'block into a piked single: the straight block finished early and held'),
    ('salto_double_tuck', 'double_back_tuck', 'block into a double back tuck'),
    ('salto_double_straight', 'double_layout', 'block into a double straight'),
    ('salto_triple_tuck', 'triple_back_tuck', 'block into a triple back tuck')]
POSITIONS = [  # part, clip, where the hold is: the clip's shapeIn..shapeOut, or the instant the arms are lowest
    ('straight', 'back_layout', 'arms'),
    ('tuck', 'back_tuck', 'shape'),
    ('pike', 'back_pike', 'shape'),
    ('tuck_double', 'double_back_tuck', 'shape'),
    ('straight_double', 'double_layout', 'shape'),
    ('tuck_triple', 'triple_back_tuck', 'shape')]
TWISTS = [('half', 'half_twist'), ('full', 'full_twist'), ('one_half', 'one_half_twist'), ('double', 'double_full')]
LANDINGS = [  # part, clip, seconds of flight before the touchdown, what it is
    ('stand', 'back_layout', 0.20, 'last skill, facing backward: touchdown, absorb, stand'),
    ('stand_forward', 'half_twist', 0.20, 'last skill after 1/2 or 1 1/2 twist, facing forward'),
    ('stand_double', 'double_back_tuck', 0.24, 'last skill, the double back on the mat as filmed'),
    ('to_whip', 'back_layout_to_whip', 0.36, 'going on: ends in the first frame of whip'),
    ('to_salto', 'back_layout_to_link', 0.36, 'going on: ends in the block, the first frame of double_back_tuck'),
    ('double_to_whip', 'double_back_tuck_to_whip', 0.24, 'a double going on: ends in the first frame of whip_after_double_layout'),
    ('double_short', 'double_back_tuck_short', 0.24, 'a double landed short: ends in the first frame of whip_after_short'),
    ('double_over', 'double_back_tuck_over', 0.24, 'a double landed over: ends in the first frame of handspring_after_over')]


# ------------------------------------------------------------------------------------------------- helpers
def load(name):
    path = CLIPS + name + '.json'
    if not os.path.exists(path):
        return None
    c = json.load(open(path))
    assert abs(c['dt'] - DT) < 1e-9, name
    return c


def at(c, ev):
    return int(round(c['events'][ev] / DT))


def angles(c, i0, i1):
    return np.array([f['a'] for f in c['frames'][i0:i1 + 1]], float)


def frames(c, i0, i1, t0=None):
    """Frames i0..i1 of a clip with the root, times counted from frame t0 (default i0)."""
    t0 = i0 if t0 is None else t0
    return [dict(t=(i - t0) * DT, p=f['p'], q=f['q'], a=f['a'], floor=f.get('floor', 0.0), tw=f.get('tw', 0.0))
            for i, f in enumerate(c['frames'][i0:i1 + 1], i0)]


def rounded(x, nd=5):
    if isinstance(x, dict):
        return {k: rounded(v, nd) for k, v in x.items()}
    if isinstance(x, (list, tuple)):
        return [rounded(v, nd) for v in x]
    if isinstance(x, np.ndarray):
        return rounded(x.tolist(), nd)
    if isinstance(x, (float, np.floating)):
        return round(float(x), nd)
    if isinstance(x, np.integer):
        return int(x)
    return x


def com_of(body, f):
    R, o = body.fk(f['p'], f['q'], np.array(f['a']))
    return body.com(R, o)


def pitch_of(q):
    w, x, y, z = q
    zx, zz = 2 * (x * z + w * y), 1 - 2 * (x * x + y * y)          # the pelvis long axis in the world
    return float(np.arctan2(-zx, zz))


def inertia(body, a):
    """Inertia of the pose `a` about its centre of mass (kg m2): about the left-right axis of the pelvis (the
    somersault) and about the body's long axis (the twist: the smallest principal one)."""
    R, o = body.fk(np.zeros(3), [1, 0, 0, 0], np.asarray(a, float))
    c = body.seg_com(R, o)
    d = c - (body.m[:, None] * c).sum(0) / body.mass
    I = np.zeros((3, 3))
    for i in range(16):
        I += body.m[i] * (d[i] @ d[i] * np.eye(3) - np.outer(d[i], d[i])) + R[i] @ np.diag(body.I[i]) @ R[i].T
    return float(I[1, 1]), float(np.linalg.eigvalsh(I)[0])


def leaves(body, c):
    """How the clip leaves the floor: velocity of the centre of mass, pelvis pitch, angular momentum about the
    left-right axis, and the centre of mass over the feet."""
    k = at(c, 'takeoff'); F = c['frames']
    c0, c2 = com_of(body, F[k]), com_of(body, F[k + 2])
    v = (c2 - c0) / (2 * DT); v[2] += G * DT                          # free fall over the two frames after takeoff
    fr = [body.fk(F[i]['p'], F[i]['q'], np.array(F[i]['a'])) for i in (k + 1, k + 2)]
    L = body.ang_momentum(fr[0], fr[1], DT)
    return dict(v=v, pitch_deg=pitch_of(F[k]['q']) / D2R, angular_momentum=float(L[1]), com_height=float(c0[2]))


def unbend(i, a, psi):
    """The inverse of the twisting clips' rule: joint i (a spine joint or a hip) with engine angles a in a body
    turned psi about its long axis -> (bend in the plane of the somersault, bend across it, what is left as a
    turn of the joint about its own long axis)."""
    s = SIGN[i]
    R = rot_y(s[0] * a[0]) @ rot_x(s[1] * a[1]) @ rot_z(s[2] * a[2])
    M = rot_z(psi) @ R @ rot_z(-psi)
    th_p, th_o = np.arctan2(M[0, 2], M[2, 2]), np.arcsin(np.clip(M[1, 2], -1, 1))
    if SEG[i].startswith('thigh'):
        th_p, th_o = -th_p, -th_o
    back = bend(i, th_p, th_o, psi)
    return float(th_p), float(th_o), float(np.abs(back - np.asarray(a)).max())


def bend(i, th_p, th_o, psi):
    """Engine angles of joint i for a bend th_p in the plane of the somersault and th_o across it, in a body
    turned psi about its long axis (salto.py conj)."""
    s = SIGN[i]
    M = rot_y(-th_p) @ rot_x(th_o) if SEG[i].startswith('thigh') else rot_y(th_p) @ rot_x(-th_o)
    R = rot_z(-psi) @ M @ rot_z(psi)
    al, be, ga = np.arctan2(R[0, 2], R[2, 2]), -np.arcsin(np.clip(R[1, 2], -1, 1)), np.arctan2(R[1, 0], R[1, 1])
    return np.array([al / s[0], be / s[1] if s[1] else 0.0, ga / s[2] if s[2] else 0.0])


def stretch(a, n):
    """A stretch of joint angles resampled to n frames (linear in its own normalised time)."""
    a = np.asarray(a, float)
    if len(a) == 1 or n == 1:
        return np.repeat(a[:1], n, axis=0) if n > 1 or len(a) == 1 else a[:1]
    u = np.linspace(0, len(a) - 1, n)
    i = np.minimum(u.astype(int), len(a) - 2)
    w = (u - i)[:, None, None]
    return a[i] * (1 - w) + a[i + 1] * w


def assemble(pos, T):
    """Joint angles at 120 Hz for a flight of T seconds from a position part: the way in and the way out at
    the times they took in the clip, the hold stretched to fill the rest (both squeezed if T is too short)."""
    n = int(round(T / DT)) + 1
    a_in, a_hold, a_out = (np.array(pos[k]['a'], float) for k in ('in', 'hold', 'out'))
    n_in, n_out = len(a_in), len(a_out)
    if n_in + n_out - 1 > n:
        n_in = max(2, int(round(n * n_in / (n_in + n_out)))); n_out = n - n_in + 1
    n_hold = n - (n_in - 1) - (n_out - 1)
    return np.concatenate([stretch(a_in, n_in)[:-1], stretch(a_hold, n_hold), stretch(a_out, n_out)[1:]])


# --------------------------------------------------------------------------------------------------- parts
def takeoff_part(body, clip, what):
    c = load(clip)
    if c is None:
        return None
    k = at(c, 'takeoff')
    return dict(clip=clip, what=what, source=c.get('meta', {}).get('source', ''), time=k * DT, leaves=leaves(body, c),
                frames=frames(c, 0, k))


def position_part(body, clip, where):
    c = load(clip)
    if c is None:
        return None
    k0, k1 = at(c, 'takeoff'), at(c, 'land')
    A = angles(c, 0, k1)
    if where == 'arms':          # no held shape: the arms come down to their lowest point and go up again
        sho = 0.5 * (A[k0:k1 + 1, S['upperarm_l'], 0] + A[k0:k1 + 1, S['upperarm_r'], 0])
        i0 = i1 = k0 + int(np.argmin(sho))
    else:
        i0, i1 = at(c, 'shapeIn'), at(c, 'shapeOut')
    mid = (i0 + i1) // 2
    Iy0, Iz0 = inertia(body, A[k0]); Iy, Iz = inertia(body, A[mid])
    part = dict(clip=clip, source=c.get('meta', {}).get('source', ''), flight=(k1 - k0) * DT, pose=A[mid],
                inertia=dict(somersault=Iy, at_takeoff=Iy0, ratio=Iy0 / Iy))
    part['in'] = dict(time=(i0 - k0) * DT, a=A[k0:i0 + 1])
    part['hold'] = dict(time=(i1 - i0) * DT, a=A[i0:i1 + 1])
    part['out'] = dict(time=(k1 - i1) * DT, a=A[i1:k1 + 1])
    return part


def twist_part(body, clip):
    c = load(clip)
    k0, k1 = at(c, 'takeoff'), at(c, 'land')
    i0, i1, i2 = at(c, 'twistStart'), at(c, 'wrapDone'), at(c, 'unwrapStart')
    F = c['frames']; A = angles(c, 0, k1)
    tw = np.array([f.get('tw', 0.0) for f in F[:k1 + 1]])
    mid = (i1 + i2) // 2
    rate = np.gradient(tw, DT) * 360
    half = [float(np.interp(h, tw[k0:], np.arange(k1 - k0 + 1) * DT)) for h in np.arange(0.5, tw[k1] + 0.01, 0.5)]
    Iy0, Iz0 = inertia(body, A[k0]); Iy, Iz = inertia(body, A[mid])
    bends, err = {}, 0.0
    for n in BEND:
        rows = [unbend(S[n], A[j, S[n]], tw[j] * TAU) for j in range(k0, k1 + 1)]
        bends[n] = dict(in_plane=[r[0] for r in rows], across=[r[1] for r in rows]); err = max(err, max(r[2] for r in rows))
    part = dict(clip=clip, source=c.get('meta', {}).get('source', ''), turns=float(round(tw[k1], 3)), flight=(k1 - k0) * DT,
                takeoff=dict(time=k0 * DT, leaves=leaves(body, c), twist_turns=float(tw[k0]), frames=frames(c, 0, k0)),
                arms=dict(first_arm_leaves=(i0 - k0) * DT, wrapped=(i1 - k0) * DT, opens=(i2 - k0) * DT,
                          turns_when_wrapped=float(tw[i1]), turns_when_opening=float(tw[i2])),
                wrap_pose=A[mid], inertia=dict(twist=Iz, at_takeoff=Iz0, ratio=Iz0 / Iz, somersault=Iy),
                peak_rate_deg_s=float(rate.max()), half_turns_at=half,
                flight_frames=dict(tw=tw[k0:k1 + 1], a=A[k0:k1 + 1]),
                bend=dict(note='hips and spine per flight frame: bend in the plane of the somersault (- arch, + pike towards the '
                               'side the chest faced at takeoff) and across it; turn it into joint angles with the twist of '
                               'each frame (parts.py bend)', **bends))
    part['_bend_error'] = err
    return part


def landing_part(body, clip, before, what):
    c = load(clip)
    if c is None:
        return None
    k1 = at(c, 'land'); i0 = k1 - int(round(before / DT)); i1 = at(c, 'end') if 'end' in c['events'] else k1
    f = c['frames'][k1]
    R, o = body.fk(f['p'], f['q'], np.array(f['a']))
    cm = body.com(R, o); ball = 0.5 * (body.contact(R, o, 'ball_l') + body.contact(R, o, 'ball_r'))
    sh = 0.5 * (o[S['upperarm_l']] + o[S['upperarm_r']]); hip = 0.5 * (o[S['thigh_l']] + o[S['thigh_r']])
    return dict(clip=clip, what=what, source=c.get('meta', {}).get('source', ''), touchdown=k1 - i0, before=(k1 - i0) * DT,
                after=(i1 - k1) * DT, pose=f['a'], pelvis_pitch_deg=pitch_of(f['q']) / D2R,
                trunk_lean_deg=float(np.arctan2(-(sh - hip)[0], (sh - hip)[2]) / D2R), feet_ahead=float(ball[0] - cm[0]),
                frames=frames(c, i0, i1, k1))


def arm_numbers(a):
    """A pose's arms and head as the numbers the engine's motor takes (rad)."""
    a = np.asarray(a, float)
    side = lambda s: dict(shoulder=a[S['upperarm_' + s]], elbow=float(a[S['forearm_' + s], 0]), forearm_turn=float(a[S['forearm_' + s], 2]))
    return dict(left=side('l'), right=side('r'), head=a[S['head']])


def build():
    body = Body()
    P = dict(format='tumble-skill-parts/1', made_by='anim/parts.py', units=UNITS, dt=DT, seg=SEG,
             use='takeoffs and landings: play the frames (pelvis root every frame). positions: in, hold and out are joint '
                 'angles at 120 Hz; play in and out over their own `time` and stretch hold over what is left of the flight. '
                 'twists: flight_frames is the clip as filmed; for another amount take the arms from wrap_pose and the '
                 'bend from `bend` with your own twist per frame.')
    P['takeoffs'] = {n: p for n, p in ((n, takeoff_part(body, c, w)) for n, c, w in TAKEOFFS) if p}
    P['positions'] = {n: p for n, p in ((n, position_part(body, c, w)) for n, c, w in POSITIONS) if p}
    P['twists'] = {n: twist_part(body, c) for n, c in TWISTS}
    P['landings'] = {n: p for n, p in ((n, landing_part(body, c, b, w)) for n, c, b, w in LANDINGS) if p}
    # the short file for hold-to-twist
    T = dict(format='tumble-twist-poses/1', made_by='anim/parts.py', units=UNITS, seg=SEG, wrap_seg=[SEG[i] for i in WRAP_SEG],
             direction="all four twist to the athlete's left; the left arm leaves overhead first",
             note='measured in the layouts with 1/2, 1/1, 1 1/2 and 2/1 twist. The wrap gets tighter with the amount: arms '
                  'down along the body for a half, elbows bent on the chest for 1 1/2 and 2/1. Times are seconds after '
                  'takeoff in a flight of `flight` seconds. arms_in and arms_out are the head and arms (wrap_seg order) at '
                  '120 Hz from the first arm leaving overhead to the wrap, and from the opening to the touchdown.')
    T['wrap'] = {}
    for n, tp in P['twists'].items():
        A = np.asarray(tp['flight_frames']['a']); n0, n1, n2 = (int(round(tp['arms'][k] / DT)) for k in ('first_arm_leaves', 'wrapped', 'opens'))
        T['wrap'][n] = dict(turns=tp['turns'], flight=tp['flight'], **tp['arms'], peak_rate_deg_s=tp['peak_rate_deg_s'],
                            half_turns_at=tp['half_turns_at'], inertia=tp['inertia'], a=tp['wrap_pose'], **arm_numbers(tp['wrap_pose']),
                            arms_in=dict(time=(n1 - n0) * DT, a=A[n0:n1 + 1][:, WRAP_SEG]), arms_out=dict(time=(len(A) - 1 - n2) * DT, a=A[n2:][:, WRAP_SEG]))
    lay = load('back_layout')
    T['arms_up'] = dict(what='arms at takeoff of the straight salto', a=lay['frames'][at(lay, 'takeoff')]['a'],
                        **arm_numbers(lay['frames'][at(lay, 'takeoff')]['a']))
    T['open'] = {}
    for n, clip, what in (('backward', 'full_twist', 'arms as he comes down facing backward (1/1, 2/1), 0.15 s before the touchdown'),
                          ('forward', 'half_twist', 'arms as he comes down facing forward (1/2, 1 1/2), 0.15 s before the touchdown')):
        c = load(clip); f = c['frames'][at(c, 'shapeOut')]
        T['open'][n] = dict(what=what, clip=clip, a=f['a'], **arm_numbers(f['a']))
    return P, T


# -------------------------------------------------------------------------------------------------- checks
def check(P, T):
    body = Body()
    deg = lambda x: np.round(np.asarray(x, float) / D2R, 0).astype(int)
    print('TAKEOFFS             time    vx    vz  pitch     L   COM z')
    for n, p in P['takeoffs'].items():
        l = p['leaves']
        print('  %-26s %.3f %5.2f %5.2f %6.1f %5.1f  %5.2f   %s' % (n, p['time'], l['v'][0], l['v'][2], l['pitch_deg'], l['angular_momentum'], l['com_height'], p['clip']))
        c = load(p['clip'])
        assert all(np.allclose(f['a'], g['a']) and np.allclose(f['p'], g['p']) for f, g in zip(p['frames'], c['frames']))
    print('POSITIONS            in    hold   out  flight |  hip knee lumbar  shoulder L/R  elbow L/R | inertia: held, takeoff, ratio')
    for n, p in P['positions'].items():
        a = np.asarray(p['pose'])
        print('  %-16s %.3f %.3f %.3f  %.3f | %4d %4d %4d    %4d %4d    %4d %4d   | %.2f %.2f %.2f   %s' % (
            n, p['in']['time'], p['hold']['time'], p['out']['time'], p['flight'], *deg([a[S['thigh_l'], 0], a[S['shank_l'], 0], a[S['abdomen'], 0],
            a[S['upperarm_l'], 0], a[S['upperarm_r'], 0], a[S['forearm_l'], 0], a[S['forearm_r'], 0]]),
            p['inertia']['somersault'], p['inertia']['at_takeoff'], p['inertia']['ratio'], p['clip']))
        c = load(p['clip']); k0, k1 = at(c, 'takeoff'), at(c, 'land')
        again = assemble(p, p['flight'])
        assert np.abs(again - angles(c, k0, k1)).max() < 1e-9, n               # the parts give the clip back exactly
    print('ONE SHAPE HELD FOR LONGER: a position part against another clip (deg)')
    names = (('hip', 'thigh_l'), ('knee', 'shank_l'), ('lumbar', 'abdomen'), ('shoulder', 'upperarm_l'), ('elbow', 'forearm_l'))
    for part, clip in (('tuck', 'double_back_tuck'), ('tuck_double', 'triple_back_tuck'), ('straight', 'double_layout')):
        c = load(clip)
        if c is None or part not in P['positions']:
            continue
        k0, k1 = at(c, 'takeoff'), at(c, 'land'); B = angles(c, k0, k1)
        A = assemble(P['positions'][part], (k1 - k0) * DT)
        mid = (at(c, 'shapeIn') + at(c, 'shapeOut')) // 2 - k0
        held = np.abs(np.asarray(P['positions'][part]['pose']) - B[mid]) / D2R
        d = np.abs(A - B) / D2R
        print('  %-12s vs %-18s held pose differs by: %s | stretched to its flight, mean difference: %s' % (
            part, clip, ' '.join('%s %2.0f' % (nm, held[S[sg], 0]) for nm, sg in names), ' '.join('%s %2.0f' % (nm, d[:, S[sg], 0].mean()) for nm, sg in names)))
    print('TWISTS    turns flight | first arm, wrapped, opens (s) | turns then | peak deg/s | twist inertia wrap/takeoff | half turns at (s)')
    for n, p in P['twists'].items():
        a = p['arms']
        print('  %-9s %.2f  %.3f |   %.3f   %.3f   %.3f      | %.2f %.2f  |   %4.0f     | %.2f / %.2f = x%.2f       | %s   (bend round trip %.1e rad)' % (
            n, p['turns'], p['flight'], a['first_arm_leaves'], a['wrapped'], a['opens'], a['turns_when_wrapped'], a['turns_when_opening'], p['peak_rate_deg_s'],
            p['inertia']['twist'], p['inertia']['at_takeoff'], p['inertia']['ratio'], np.round(p['half_turns_at'], 2), p['_bend_error']))
        assert p['_bend_error'] < 0.02, n                   # (the legs are a little apart: not part of the bend)
    print('WRAP POSES (deg)   shoulder L flex abd rot | elbow L | shoulder R flex abd rot | elbow R | head')
    for n, w in list(T['wrap'].items()) + [('arms_up', T['arms_up'])] + [('open ' + k, v) for k, v in T['open'].items()]:
        print('  %-14s        %4d %4d %4d      |  %4d   |      %4d %4d %4d      |  %4d   | %s' % (
            n, *deg(w['left']['shoulder']), deg(w['left']['elbow']), *deg(w['right']['shoulder']), deg(w['right']['elbow']), deg(w['head'])))
    print('LANDINGS            before after | pelvis pitch, trunk lean (deg), feet ahead of the centre of mass (m)')
    for n, p in P['landings'].items():
        print('  %-16s %.3f %.3f |  %6.1f %6.1f %6.3f   %s' % (n, p['before'], p['after'], p['pelvis_pitch_deg'], p['trunk_lean_deg'], p['feet_ahead'], p['clip']))


def clean(P):
    for p in P['twists'].values():
        p.pop('_bend_error', None)
    return P


# --------------------------------------------------------------------------------------------------- sheet
def sheet(P, T, out, size=300):
    """The held poses upright from the side and from the front, and the touchdown poses as they land."""
    from PIL import Image, ImageDraw, ImageFont
    up = [0.0, 0.0, 0.0, 1.0]                                              # pelvis upright, facing -x
    items = [(n, p['pose'], up, None) for n, p in P['positions'].items()]
    items += [('wrap ' + n, w['a'], up, None) for n, w in T['wrap'].items()]
    items += [('arms up', T['arms_up']['a'], up, None)] + [('open ' + n, w['a'], up, None) for n, w in T['open'].items()]
    lands = [('land ' + n, p['frames'][p['touchdown']]) for n, p in P['landings'].items()]
    tmp = tempfile.mkdtemp(prefix='parts_')
    fr = [dict(t=k * DT, p=[0.0, 0.0, 1.2], q=q, a=np.asarray(a).tolist(), floor=0.0) for k, (n, a, q, _) in enumerate(items)]
    fr += [dict(t=(len(items) + k) * DT, p=[0.0, 0.0, f['p'][2]], q=f['q'], a=f['a'], floor=f.get('floor', 0.0)) for k, (n, f) in enumerate(lands)]
    clip = dict(name='parts', format='tumble-skill-clip/1', dt=DT, events=dict(feetDown=0.0), frames=fr)
    json.dump(clip, open(tmp + '/poses.json', 'w'))
    names = [i[0] for i in items] + [l[0] for l in lands]
    times = ','.join('%.5f' % (k * DT) for k in range(len(fr)))
    views = (('side', 195), ('front', 285))
    for v, yaw in views:
        subprocess.run(['node', RENDER, '--clip', tmp + '/poses.json', '--out', '%s/%s' % (tmp, v), '--times', times, '--size', '%dx%d' % (size, int(size * 1.25)),
                        '--pxm', '125', '--yaw', str(yaw), '--pitch', '6', '--cx', '0', '--cz', '1.1'], check=True, stdout=subprocess.DEVNULL)
    cols = 8; rows = (len(fr) + cols - 1) // cols; h = int(size * 1.25)
    img = Image.new('RGB', (cols * size, rows * 2 * h), 'white'); d = ImageDraw.Draw(img)
    font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 16)
    for k, n in enumerate(names):
        for j, (v, _) in enumerate(views):
            x, y = (k % cols) * size, (2 * (k // cols) + j) * h
            img.paste(Image.open('%s/%s/f_%04d.jpg' % (tmp, v, k)), (x, y))
            d.text((x + 6, y + 4), '%s, %s' % (n, v), fill=(0, 0, 0), font=font)
    img.save(out, quality=88); print(out, img.size)


if __name__ == '__main__':
    opt = lambda k, d=None: sys.argv[sys.argv.index(k) + 1] if k in sys.argv else d
    P, T = build()
    check(P, T)
    if '--sheet' in sys.argv:
        sheet(P, T, opt('--sheet'))
    if '--check' not in sys.argv and '--sheet' not in sys.argv:
        out = opt('--out', CLIPS)
        for name, d in (('parts.json', clean(P)), ('twist_poses.json', T)):
            d = rounded(d)
            if 'dt' in d:
                d['dt'] = DT
            json.dump(d, open(os.path.join(out, name), 'w'), separators=(',', ':'))
            print(os.path.join(out, name), '%d kB' % (os.path.getsize(os.path.join(out, name)) // 1000))
