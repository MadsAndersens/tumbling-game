#!/usr/bin/env python3
"""The triple back tuck with the knees apart, as the replay filmed from the end of the track shows it.

The triple was traced from a film taken from the side, which cannot show how far apart the knees are: the clip has
them 28 cm apart, like the double. The slow-motion replay of the same triple filmed from the end of the track (2026
Worlds men's final, 15.3 to 18.5 s of the video; data/endon/segments.json, track replay_a_end) shows a wide tuck:
where he is seen from behind, after one and after two somersaults, the middles of his knees are 1.5 to 1.7 times
as far apart as his shorts are wide (five pictures), and the shorts are 0.217 of his standing height (read at the
takeoff). On the game's figure (1.68 m) that is 0.55 to 0.60 m between the knees. His ankles are 0.5 to 0.6 of the
shorts' width apart in the first somersault and about as far as the shorts are wide in the second: 0.2 to 0.35 m.
The hands hold the shins just under the knees, so the elbows are wide as well.

    python3 cowboy.py [--knees 0.56] [--feet 0.28] [--in ../clips/reference/triple_back_tuck_as_traced.json] [--out out/triple_back_tuck.json] [--table]

Since 2026-12-24 the published triple_back_tuck is this tool's output (the engine holds the knees apart in free
play by a rule of its own from d04e6a1 on, with the same numbers). The clip as it was traced from the side is kept
as clips/reference/triple_back_tuck_as_traced.json, and that is what the tool reads. The triple's other clips of
the big-skill work (_over, _short, _to_link, _to_whip) hold the same tuck and take the same treatment with --in.

What changes, only between the takeoff and the landing. The legs change as far as the clip's own tuck is closed
(the clip opens its knees a little with the tuck: that opening, from none to all, is the measure):

  hips    out to the side until the knees are --knees apart: 29 degrees for 0.56 m
  hips    turned about the thigh until the ankles are --feet apart: with the knee folded the shin comes back in
          under him by itself, so that takes 10 degrees in the closed tuck and up to 25 on the way in and out
  hips    a little less bent, by as much as keeps the moment of inertia about the somersault's axis what it was
          in every frame: the clip turns over exactly as before, in the engine too (--keep-fold leaves the bend
          as it is: tighter, and 6 to 8 % less to turn)
  arms    solved anew so that each palm lies on the same spot of its shin, facing the same way, with the arm
          shaped as it was traced and moved out with the knee (the elbows end 0.60 m apart, 0.54 as traced)
  pelvis  moved so that the centre of mass stays on its path

The hands reach for the knees where they now are: the new arm comes in smoothly over the 0.15 s (REACH) before the
traced hand lies on its shin and goes out over the 0.15 s after it has left, and on the way the hand is moved by as
much as the spot it is going to hold. Until 2026-12-24 10:30 the new arm came in over the last 10 cm of the hand's
way, which is 0.03 s: wrist and shoulder turned at 650 to 700 degrees a second there, twice that in the engine's
table, which plays the way into the tuck faster. Now the arms are at their fastest at the kick-out, as in the clip
as traced: shoulder and elbow 580 degrees a second (520 and 560 as traced), wrist 320. While the knees are still on
their way up they are out of the arms' reach for 0.06 s: there the palm stays up to 22 mm short of its spot and the
elbow keeps a little bend (STRAIGHT) instead of locking and snapping out of the lock.

--table prints what it did every 0.05 s.
"""
import os, sys, json, argparse
import numpy as np
from scipy.optimize import brentq

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from tumble_body import Body, S
from shapes import arm_ik
from paths import CLIPS, OUT

D2R = np.pi / 180
ARM = ('upperarm_', 'forearm_', 'hand_')
NEAR = 0.10          # m from the shin's axis: nearer than this the palm lies on the shin
REACH = 0.15         # s over which the hand reaches for the knee where it now is, and lets go of it again  [GUESS]
ELBOW = 0.5          # the elbow goes this much of the way the hand's spot on the shin has moved  [GUESS]
STRAIGHT = (6.0, 0.02)   # the elbow keeps about this much bend (deg) while the knee is out of reach (shapes.arm_ik)  [GUESS]


def smooth(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def spread_for(body, knees):
    """Hip abduction (rad) that puts the knees `knees` m apart."""
    hip, thigh = abs(body.joint[S['thigh_l']][1]), abs(body.joint[S['shank_l']][2])
    return float(np.arcsin(np.clip((knees / 2 - hip) / thigh, -1, 1)))


def pose_frames(body, a):
    return body.fk(np.zeros(3), [1, 0, 0, 0], a)


def hold(body, a, side):
    """Where the palm lies on its shin: the palm's point and the hand's facing in the shin's own frame, and how far
    the palm is from the shin's axis between knee and ankle (m)."""
    R, o = pose_frames(body, a)
    k, h = S['shank_' + side], S['hand_' + side]
    palm = body.contact(R, o, 'palm_' + side)
    local = R[k].T @ (palm - o[k])
    past = local[2] - np.clip(local[2], body.joint[S['foot_' + side]][2], 0.0)       # beyond the knee or the ankle
    return local, R[k].T @ R[h][:, 0], float(np.sqrt(local[0] ** 2 + local[1] ** 2 + past ** 2))


def ankles_apart(body, a):
    R, o = pose_frames(body, a)
    return float((o[S['foot_l']] - o[S['foot_r']]) @ R[0][:, 1])


def reach(body, frames, side, near=NEAR, lead=REACH):
    """How much of the new arm each frame takes (0 to 1): all of it while the traced palm lies on its shin (within
    `near` m), and smoothly more of it over the `lead` s before the hand gets there and less over the `lead` s after
    it has left, so that the hand reaches for the knee where it now is instead of jumping there."""
    t = np.array([f['t'] for f in frames], float)
    held = t[[hold(body, f['a'], side)[2] < near for f in frames]]
    if not len(held):
        return np.zeros(len(t))
    on = np.array([smooth(1 - np.abs(held - x).min() / lead) for x in t])
    if on[0] > 0 or on[-1] > 0:
        sys.exit('the hands are on the shins within %.2f s of the takeoff or the landing: no time to reach' % lead)
    return on


def wide(body, a, w, target, top, feet, on, keep_fold=False, start=None):
    """One pose with the knees apart. w: how far the clip's own tuck is closed (0 to 1). on: how much of the new
    arm each side takes ({'l': .., 'r': ..}, see reach()). Returns the new angles, the change of the hips' bend
    (rad), how far the palms miss their spot (m), and the arms' angles to start the next pose from."""
    a = np.array(a, float)
    b = a.copy()
    R0, o0 = pose_frames(body, a)
    inertia = body.inertia_y(R0, o0)
    legs = w > 1e-6
    if legs:
        for s in 'lr':
            b[S['thigh_' + s], 1] = a[S['thigh_' + s], 1] + w * (target - top)
        want = (1 - w) * ankles_apart(body, a) + w * feet

        def turned(r):
            c = b.copy()
            for s in 'lr':
                c[S['thigh_' + s], 2] = a[S['thigh_' + s], 2] + r
            return c

        grid = np.linspace(-0.9, 0.9, 37)                              # (the nearest turn when the feet can't get there)
        err = [ankles_apart(body, turned(r)) - want for r in grid]
        cross = [i for i in range(len(grid) - 1) if err[i] * err[i + 1] <= 0]
        if cross:
            i = min(cross, key=lambda i: abs(grid[i]))
            b = turned(brentq(lambda r: ankles_apart(body, turned(r)) - want, grid[i], grid[i + 1], xtol=1e-6))
        else:
            b = turned(grid[int(np.argmin(np.abs(err)))])
    grips = {s: hold(body, a, s) for s in 'lr'}
    miss, opened, start = 0.0, 0.0, dict(start or {})

    def bent(d):
        c = b.copy()
        for s in 'lr':
            c[S['thigh_' + s], 0] = b[S['thigh_' + s], 0] + d
        return c

    def off(d):
        return body.inertia_y(*pose_frames(body, bent(d))) - inertia

    for _ in range(1 if keep_fold or not legs else 2):                 # the arms weigh a little too: twice round
        if legs and not keep_fold:
            d = brentq(off, -1.0, 0.5, xtol=1e-6) if off(-1.0) * off(0.5) < 0 else 0.0
            b, opened = bent(d), opened + d
        for s in 'lr':
            if on[s] <= 0:
                continue
            local, facing, dist = grips[s]
            k = S['shank_' + s]
            # the palm's spot on the shin moves with the shin. A hand still on its way there (or leaving) is moved
            # by as much as the nearest spot it could hold: it flies the path it was traced on, towards the new knee
            axis = np.array([0.0, 0.0, np.clip(local[2], body.joint[S['foot_' + s]][2], 0.0)])
            near = min(1.0, NEAR / max(dist, 1e-9))
            spot = axis + (local - axis) * near
            rest, face0 = R0[k] @ (local - spot), R0[k] @ facing
            was, elbow0 = o0[k] + R0[k] @ spot, o0[S['forearm_' + s]]
            x0 = start.get(s, np.concatenate([a[S['upperarm_' + s]], [a[S['forearm_' + s], 0], a[S['forearm_' + s], 2], a[S['hand_' + s], 0]]]) / D2R)
            c, m = arm_ik(body, b, s, lambda R, o: o[k] + R[k] @ spot + rest, x0, normal=lambda R, o: -(near * (R[k] @ facing) + (1 - near) * face0),
                          elbow=lambda R, o: elbow0 + ELBOW * (o[k] + R[k] @ spot - was), w_elbow=0.1,     # the arm as traced, moved out with the knee
                          w_face=0.1, w_reg=0.004, straight=STRAIGHT)
            start[s] = np.concatenate([c[S['upperarm_' + s]], [c[S['forearm_' + s], 0], c[S['forearm_' + s], 2], c[S['hand_' + s], 0]]]) / D2R
            for part in ARM:
                b[S[part + s]] = a[S[part + s]] + on[s] * (c[S[part + s]] - a[S[part + s]])
            miss = max(miss, m * on[s])
    return b, opened, miss, start


def widen(clip, body, knees=0.56, feet=0.28, keep_fold=False):
    """The clip with the knees apart between its takeoff and its landing. Returns the clip and one row per changed
    frame for the table."""
    ev, fr = clip['events'], clip['frames']
    i0, i1 = int(round(ev['takeoff'] / clip['dt'])), int(round(ev['land'] / clip['dt']))
    hip = S['thigh_l']
    own = np.array([f['a'][hip][1] for f in fr[i0:i1 + 1]])
    low, top = float(own.min()), float(own.max())
    if top - low < 1e-4:
        sys.exit('this clip does not open its knees with the tuck: nothing to measure the tuck by')
    target, rows, start = spread_for(body, knees), [], None
    arms = {s: reach(body, fr[i0:i1 + 1], s) for s in 'lr'}
    for i in range(i0, i1 + 1):
        f = fr[i]
        w = float(np.clip((f['a'][hip][1] - low) / (top - low), 0, 1))
        on = {s: float(arms[s][i - i0]) for s in 'lr'}
        if w < 1e-6 and max(on.values()) <= 0:
            start = None
            continue
        a = np.array(f['a'], float)
        b, opened, miss, start = wide(body, a, w, target, top, feet, on, keep_fold, start)
        R0, o0 = body.fk(f['p'], f['q'], a)
        R1, o1 = body.fk(f['p'], f['q'], b)
        p = np.array(f['p'], float) + body.com(R0, o0) - body.com(R1, o1)
        R1, o1 = body.fk(p, f['q'], b)
        y = R1[0][:, 1]
        rows.append(dict(t=f['t'], w=w, abd=b[hip][1] / D2R, rot=b[hip][2] / D2R, opened=opened / D2R, inertia0=body.inertia_y(R0, o0), inertia=body.inertia_y(R1, o1),
                         knees=float((o1[S['shank_l']] - o1[S['shank_r']]) @ y), ankles=float((o1[S['foot_l']] - o1[S['foot_r']]) @ y),
                         elbows=float((o1[S['forearm_l']] - o1[S['forearm_r']]) @ y), miss=miss))
        f['a'] = [[round(float(v), 6) for v in j] for j in b]
        f['p'] = [round(float(v), 6) for v in p]
    clip.setdefault('meta', {})['knees_apart'] = ('cowboy.py: knees %.2f m and ankles %.2f m apart in the tuck (hips %.1f deg out), as filmed from the end '
                                                  'of the track (2026 Worlds men final, replay at 15.3-18.5 s); %s' % (
                                                      knees, feet, target / D2R, 'the bend of the hips as traced' if keep_fold else
                                                      'the hips less bent by as much as keeps the somersault inertia of every frame'))
    return clip, rows


def table(rows, every=0.05):
    out = ['    t   tuck closed  hips out  thighs turned  hips less bent   inertia before / after   knees   ankles  elbows apart  palm off its spot',
           '    s                deg       deg            deg              kg m2                    m       m       m             mm']
    last = -1.0
    for r in rows:
        if r['t'] - last < every - 1e-6:
            continue
        last = r['t']
        out.append('  %.2f     %4.2f      %5.1f     %5.1f          %5.1f            %5.2f / %5.2f            %.3f   %.3f   %.3f         %4.1f' % (
            r['t'], r['w'], r['abd'], r['rot'], -r['opened'], r['inertia0'], r['inertia'], r['knees'], r['ankles'], r['elbows'], 1000 * r['miss']))
    return '\n'.join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--knees', type=float, default=0.56)
    ap.add_argument('--feet', type=float, default=0.28)
    ap.add_argument('--in', dest='src', default=os.path.join(CLIPS, 'reference', 'triple_back_tuck_as_traced.json'))
    ap.add_argument('--out', default=os.path.join(OUT, 'triple_back_tuck.json'))
    ap.add_argument('--keep-fold', action='store_true')
    ap.add_argument('--table', action='store_true')
    a = ap.parse_args()
    clip = json.load(open(a.src))
    if 'knees_apart' in clip.get('meta', {}):
        sys.exit('%s has its knees apart already (meta.knees_apart)' % a.src)
    clip, rows = widen(clip, Body(), a.knees, a.feet, a.keep_fold)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    json.dump(clip, open(a.out, 'w'), separators=(',', ':'))
    print('%s: %d frames changed, knees %.3f m apart at the widest, palms at most %.1f mm off their spot' % (
        a.out, len(rows), max(r['knees'] for r in rows), 1000 * max(r['miss'] for r in rows)))
    if a.table:
        print(table(rows))


if __name__ == '__main__':
    main()
