#!/usr/bin/env python3
"""How fast the joints turn in a clip or in a frame dump of the engine (tools/twist_hold_test.cpp):

    snapcheck.py file.json [more.json ...] [--event e3] [--before 0.15] [--after 0.15]
                 [--limit hip=1300,knee=1500] [--total] [--csv] [--steps]

Per joint group: the largest angular speed in deg/s and the time it happens, both sides taken together. The
speed is that of the segment's long axis as seen from its parent (how fast the limb swings); --total takes the
whole turn of the joint between two frames, which adds the turn about the limb's own axis (a forearm turning
palm up, an upper arm rolling), hardly visible on a straight limb. --event looks only at the window around that
event (a frame dump has one event e<i> per touchdown). Speeds past a limit are marked with '!' and make the
exit code 1.

--steps lists one-frame jumps instead: a joint that turns, from one frame to the next, more than 3 deg further
than in the frame before and in the frame after, and more than twice as far. A smooth motion has none however
fast it is, because its neighbouring steps are as large; the start of a landing's knee bend is not one either,
because the bend goes on. A jump means a builder switched something on or off at once (the full twist's right
arm had one of 16 deg until 2026-12-23). rebuild.py runs this over every clip it builds.

What to expect: in the published clips the hips never swing faster than 960 deg/s (a whip's snap-down: 700 to
770), the knees 1500 (pulling into the tuck), the shoulders 1500 (reaching for the shins). The default limits sit about 15 % above the
fastest swing of each joint in those clips, so a mark means the body was moved faster than the athletes in the
videos move, e.g. when the engine has to reach the next skill's first pose in the last hundredths of a flight.
The engine shortens a flight when there is less height than in the video, which raises the speeds in the air by
up to a quarter: compare with the same pass picked early (tools/snapsweep.py does)."""
import sys, json, os
import numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from tumble_body import SIGN, Body, S

GROUPS = [('lumbar', [1]), ('chest', [2]), ('neck', [3]), ('shoulder', [4, 7]), ('elbow', [5, 8]),
          ('wrist', [6, 9]), ('hip', [10, 13]), ('knee', [11, 14]), ('ankle', [12, 15])]
# about 15 % above the fastest swing of that joint anywhere in the published clips (2026-12-23)
LIMIT = dict(lumbar=500, chest=550, neck=900, shoulder=1700, elbow=1400, wrist=1200, hip=1100, knee=1700,
             ankle=1700)


def joint_mats(a):
    """a: (N, 16, 3) joint angles -> (N, 16, 3, 3), R = rotY(s0 flex) rotX(s1 abd) rotZ(s2 rot)."""
    f, b, r = (a * SIGN[None]).transpose(2, 0, 1)
    cf, sf, cb, sb, cr, sr = np.cos(f), np.sin(f), np.cos(b), np.sin(b), np.cos(r), np.sin(r)
    z, o = np.zeros_like(f), np.ones_like(f)
    Ry = np.array([[cf, z, sf], [z, o, z], [-sf, z, cf]]).transpose(2, 3, 0, 1)
    Rx = np.array([[o, z, z], [z, cb, -sb], [z, sb, cb]]).transpose(2, 3, 0, 1)
    Rz = np.array([[cr, -sr, z], [sr, cr, z], [z, z, o]]).transpose(2, 3, 0, 1)
    return Ry @ Rx @ Rz


_AXIS = None


def axes():
    """Long axis of each segment in its own frame: from its joint towards its centre of mass."""
    global _AXIS
    if _AXIS is None:
        c = Body().comL
        _AXIS = c / np.maximum(np.linalg.norm(c, axis=1), 1e-9)[:, None]
    return _AXIS


def speeds(c, total=False):
    """(times of the steps, (steps, 16) joint speeds in deg/s) of a clip or frame dump."""
    F = c['frames']
    t = np.array([fr['t'] for fr in F], float)
    R = joint_mats(np.array([fr['a'] for fr in F], float))
    if total:
        cs = (np.einsum('njab,njab->nj', R[:-1], R[1:]) - 1) / 2
    else:
        u = np.einsum('njab,jb->nja', R, axes())
        cs = np.einsum('nja,nja->nj', u[:-1], u[1:])
    ang = np.degrees(np.arccos(np.clip(cs, -1, 1)))
    dt = np.maximum(np.diff(t), 1e-9)
    return (t[:-1] + t[1:]) / 2, ang / dt[:, None]


def steps(c, over=3.0, ratio=2.0):
    """One-frame jumps of a clip or frame dump: [(segment, time, step in deg, the larger neighbouring step)] for
    every frame-to-frame turn of a joint that is more than `over` deg and more than `ratio` times larger than
    both the step before it and the step after it."""
    F = c['frames']
    t = np.array([fr['t'] for fr in F], float)
    R = joint_mats(np.array([fr['a'] for fr in F], float))
    ang = np.degrees(np.arccos(np.clip((np.einsum('njab,njab->nj', R[:-1], R[1:]) - 1) / 2, -1, 1)))
    name = {i: n for n, i in S.items()}
    out = []
    for k in range(1, len(ang) - 1):
        nb = np.maximum(ang[k - 1], ang[k + 1])
        for j in np.where((ang[k] - nb > over) & (ang[k] > ratio * nb))[0]:
            out.append((name[int(j)], float((t[k] + t[k + 1]) / 2), float(ang[k, j]), float(nb[j])))
    return out


def peaks(c, event=None, before=0.15, after=0.15, total=False):
    """{group: (speed, time)}; times are relative to the event when one is given."""
    t, w = speeds(c, total)
    t0 = 0.0
    if event is not None:
        t0 = c['events'][event]
        m = (t >= t0 - before) & (t <= t0 + after)
        t, w = t[m], w[m]
    out = {}
    for name, idx in GROUPS:
        if len(t) == 0:
            out[name] = (0.0, 0.0); continue
        g = w[:, idx].max(axis=1); i = int(g.argmax())
        out[name] = (float(g[i]), float(t[i] - t0))
    return out


def main():
    args = sys.argv[1:]
    opt = dict(event=None, before=0.15, after=0.15, total=False)
    lim = dict(LIMIT); csv = False; files = []; jumps = False
    i = 0
    while i < len(args):
        a = args[i]
        if a == '--event': opt['event'] = args[i + 1]; i += 2
        elif a in ('--before', '--after'): opt[a[2:]] = float(args[i + 1]); i += 2
        elif a == '--limit':
            lim.update({k: float(v) for k, v in (p.split('=') for p in args[i + 1].split(','))}); i += 2
        elif a == '--csv': csv = True; i += 1
        elif a == '--total': opt['total'] = True; i += 1
        elif a == '--steps': jumps = True; i += 1
        else: files.append(a); i += 1
    if not files:
        print(__doc__); return 2
    clips = []
    for f in files:                      # only clips and frame dumps; with --event only those that have the event
        c = json.load(open(f))
        fr = c.get('frames') if isinstance(c, dict) else None
        if not fr or not isinstance(fr[0], dict) or 'a' not in fr[0] or 't' not in fr[0]:
            print('%s: not a clip, skipped' % os.path.basename(f), file=sys.stderr); continue
        if opt['event'] is not None and opt['event'] not in c.get('events', {}):
            print('%s: has no event %s, skipped' % (os.path.basename(f), opt['event']), file=sys.stderr); continue
        clips.append((f, c))
    bad = 0
    if jumps:
        for f, c in clips:
            found = steps(c)
            bad += len(found)
            for seg, t, a, nb in found:
                print('%-34s %-11s t=%.3f s: %.1f deg in one frame, %.1f in the frames around it' % (os.path.basename(f).replace('.json', '')[:33], seg, t, a, nb))
        print('%d one-frame jumps in %d clips' % (bad, len(clips)))
        return 1 if bad else 0
    if not csv:
        print('%-34s' % 'deg/s (at s)' + ''.join('%15s' % n for n, _ in GROUPS))
    for f, c in clips:
        p = peaks(c, **opt)
        name = os.path.basename(f).replace('.json', '')
        over = [n for n, _ in GROUPS if p[n][0] > lim[n]]
        bad += len(over)
        if csv:
            print(','.join([name] + ['%.0f' % p[n][0] for n, _ in GROUPS]))
        else:
            print('%-34s' % name[:33] + ''.join(
                '%15s' % ('%5.0f%s(%+.2f)' % (p[n][0], '!' if n in over else ' ', p[n][1])) for n, _ in GROUPS))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
