#!/usr/bin/env python3
"""Does a joint snap when the keys change in the air? The salto of the game's controls of 2026-12-23 (Space takes
off, the keys held in the air shape it, any shape at any time) flown with many plans of keys, and the fastest
each joint moves in its flight next to the fastest it ever moves in the flight of a published clip:

    flysnap.py GAME_ROOT [--plan "left:0-0.9,down:0-0.9,shift:0.25-0.45;up:0-0.4,left:0.4-0.8"] [--random 40]
               [--seed 20261223] [--whips 5] [--over 1.3] [--space -0.03] [--jobs 3] [--keep DIR]

GAME_ROOT is a built copy of the game (GAME_ROOT/build/tumbling_game, needs xvfb-run). Each run plays round-off,
whips, salto by script with the keys of its plan (as flycheck.py --plan: key:down-up in seconds after the
takeoff, runs separated by ";") and reads the figure from the game's own pose dump (TUMBLE_POSE_DUMP, 120 a
second). Without --plan the tool flies a list of its own: every change from one shape to another at three
moments of the flight, the twist key pressed and let go inside every shape, and the finger sequences of the
README (Miller, Killer, a tap of Shift in a pike). --random N adds N plans drawn with --seed: two or three
shapes one after the other with a twist somewhere, at any times. --space BEAT: Space for the salto goes down by
script BEAT seconds from the last whip's touchdown instead of by the game's test player (see flycheck.py).

Measured from the segment origins, so that a twist or a somersault of the whole body does not count: knees,
hips (thigh against the trunk), shoulders (upper arm against the trunk), elbows, and the bend of the spine
(pelvis to chest against chest to head), each side on its own, in degrees a second from one picture to the
next but one. The same is measured in the flight of every published clip; the fastest of all clips is the
joint's own pace. A run is listed when a joint goes faster than --over times that pace (1.3: the engine may
hurry a little, a snap is several times as fast).

Printed per run: what he landed, and for each joint the fastest it moved and when (s after the takeoff); a
star marks what is over. Exit code 1 when any run is listed."""
import json
import os
import random
import re
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.dirname(HERE))
import flycheck as fc          # noqa: E402  (plays the game by script, reads its pose dump)
import paths                   # noqa: E402

S = fc.S
JOINTS = ['knee', 'hip', 'shoulder', 'elbow', 'spine']
SHAPES = {'tuck': ['left'], 'pike': ['left', 'down'], 'straight': ['up'], 'open': []}


def measures(o):
    """(N, 16, 3) segment origins -> {joint: (N, sides) degrees}."""
    ang = fc.angle
    trunk = o[:, S['head']] - 0.5 * (o[:, S['thigh_l']] + o[:, S['thigh_r']])
    out = {}
    out['knee'] = np.stack([ang(o[:, S['shank_' + x]] - o[:, S['thigh_' + x]], o[:, S['foot_' + x]] - o[:, S['shank_' + x]]) for x in 'lr'], 1)
    out['hip'] = np.stack([ang(trunk, o[:, S['thigh_' + x]] - o[:, S['shank_' + x]]) for x in 'lr'], 1)
    out['shoulder'] = np.stack([ang(o[:, S['forearm_' + x]] - o[:, S['upperarm_' + x]], -trunk) for x in 'lr'], 1)
    out['elbow'] = np.stack([ang(o[:, S['forearm_' + x]] - o[:, S['upperarm_' + x]], o[:, S['hand_' + x]] - o[:, S['forearm_' + x]]) for x in 'lr'], 1)
    out['spine'] = ang(o[:, S['thorax']] - o[:, S['pelvis']], o[:, S['head']] - o[:, S['thorax']])[:, None]
    return out


def fastest(t, o, flight, margin=0.03):
    """{joint: (deg/s, s after the takeoff)}: the fastest each joint moves between takeoff and landing."""
    air = np.where((t >= margin) & (t <= flight - margin))[0]
    if len(air) < 5:
        return None
    i0, i1 = air[0], air[-1]; m = measures(o[i0 - 1:i1 + 2]); tt = t[i0 - 1:i1 + 2]; out = {}
    for j, a in m.items():
        rate = np.abs(a[2:] - a[:-2]) / (tt[2:] - tt[:-2])[:, None]
        k = int(np.argmax(rate.max(1))); out[j] = (float(rate.max()), float(tt[1 + k]))
    return out


def clip_pace():
    """The fastest each joint moves in the flight of any published clip, and the clip it is from."""
    pace = {j: (0.0, '') for j in JOINTS}
    for f in sorted(os.listdir(paths.CLIPS)):
        if not f.endswith('.json'):
            continue
        ev = json.load(open(os.path.join(paths.CLIPS, f))).get('events', {})
        if 'takeoff' not in ev or 'land' not in ev or ev['land'] - ev['takeoff'] < 0.5:      # a salto's flight, not a whip's
            continue
        t, o, flight = fc.clip_frames(f[:-5]); got = fastest(t, o, flight)
        for j in JOINTS:
            if got and got[j][0] > pace[j][0]:
                pace[j] = (got[j][0], f[:-5])
    return pace


def merge(keys):
    """[(key, down, up)] with touching or overlapping holds of one key joined."""
    out = []
    for k in sorted(dict.fromkeys(x[0] for x in keys), key=lambda k: min(x[1] for x in keys if x[0] == k)):   # (keys of one instant keep the written order)
        spans = sorted((a, b) for kk, a, b in keys if kk == k); cur = list(spans[0])
        for a, b in spans[1:]:
            if a <= cur[1] + 1e-9:
                cur[1] = max(cur[1], b)
            else:
                out.append((k, cur[0], cur[1])); cur = [a, b]
        out.append((k, cur[0], cur[1]))
    return out


def words(keys):
    return ','.join('%s:%.2f-%.2f' % (k, a, b) for k, a, b in merge(keys))


def own_plans():
    plans = []
    names = list(SHAPES)
    for a in names:                                   # from one shape into another, early, in the middle, late
        for b in names:
            if a == b:
                continue
            for at in (0.25, 0.45, 0.65):
                plans.append(words([(k, 0.0, at) for k in SHAPES[a]] + [(k, at, 0.95) for k in SHAPES[b]]))
    for a in names:                                   # the twist key pressed and let go inside a shape
        for s0, s1 in ((0.0, 0.3), (0.2, 0.5), (0.4, 0.8)):
            plans.append(words([(k, 0.0, 0.85) for k in SHAPES[a]] + [('shift', s0, s1)]))
    plans += ['up:0.00-0.60,shift:0.00-1.30', 'up:0.00-0.46,shift:0.00-1.30', 'up:0.00-0.10,up:0.40-0.65,shift:0.00-1.30',      # Miller, Killer, Killer the other way
              'shift:0.00-1.00', 'shift:0.00-0.10,shift:0.50-0.60', 'up:0.00-0.30,up:0.45-0.90', 'left:0.00-0.30,left:0.45-0.80']
    return list(dict.fromkeys(p for p in plans if p))


def random_plans(n, seed):
    rnd = random.Random(seed); plans = []
    while len(plans) < n:
        cuts = sorted(rnd.uniform(0.1, 0.9) for _ in range(rnd.choice((1, 2)))); edges = [0.0] + cuts + [rnd.uniform(max(cuts) + 0.05, 1.15)]
        keys = []
        for a, b in zip(edges[:-1], edges[1:]):
            keys += [(k, round(a, 2), round(b, 2)) for k in SHAPES[rnd.choice(list(SHAPES))]]
        if rnd.random() < 0.7:
            s0 = rnd.uniform(0.0, 0.9); keys.append(('shift', round(s0, 2), round(s0 + rnd.uniform(0.08, 0.9), 2)))
        keys = [k for k in keys if k[2] - k[1] >= 0.03]
        if keys:
            plans.append(words(keys))
    return plans


def run(job):
    root, seq, plan, takeoff, keep, at, presses = job
    dump = os.path.join(keep, re.sub(r'[^\w.]+', '_', plan) + '.txt')
    keys = sorted(presses + [(takeoff + 0.01 + a, k, 1) for k, a, b in fc.plan_of(plan)] + [(takeoff + 0.01 + b, k, 0) for k, a, b in fc.plan_of(plan)], key=lambda x: (x[0], x[2]))
    text = fc.play(root, seq, ','.join('%.3f:%s:%d' % x for x in keys), dump)
    el = [(m.group(1), float(m.group(4)), float(m.group(5))) for m in fc.ELEMENT.finditer(text)]; end = re.search(r'Free play: *(.*)', text)
    if len(el) <= at or not os.path.exists(dump):
        return plan, None, None
    name, tk, fl = el[at]; m = np.loadtxt(dump)
    return plan, '%s, %s' % (name, end.group(1).strip() if end else '?'), fastest(m[:, 0] - tk, m[:, 1:].reshape(len(m), 16, 3), fl)


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith('--'):
        print(__doc__); return 2
    root = os.path.abspath(args[0]); o = dict(plan='', random=0, seed=20261223, whips=5, over=1.3, jobs=3, keep=None, space=None); i = 1
    while i < len(args):
        k = args[i].lstrip('-')
        if k not in o or i + 1 >= len(args):
            print(__doc__); return 2
        o[k] = type(o[k])(args[i + 1]) if o[k] is not None else args[i + 1]; i += 2
    plans = [words(fc.plan_of(p)) for p in o['plan'].split(';') if p.strip()] if o['plan'] else own_plans()
    plans += random_plans(o['random'], o['seed'])
    keep = os.path.abspath(o['keep']) if o['keep'] else tempfile.mkdtemp(prefix='flysnap_'); os.makedirs(keep, exist_ok=True)
    space = None if o['space'] is None else float(o['space'])
    seq, presses, takeoff, at = fc.approach(root, o['whips'], space)
    pace = clip_pace()
    with ThreadPoolExecutor(o['jobs']) as ex:
        got = list(ex.map(run, [(root, seq, p, takeoff, keep, at, presses) for p in plans]))
    W = max(len(p) for p in plans); V = max([20] + [len(g[1]) for g in got if g[1]])
    print('the fastest each joint moves in the flight (deg/s, and when in s after the takeoff); * = over %.1f times the clips\' fastest%s'
          % (o['over'], '' if space is None else '; Space by script %+.3f s from the touchdown' % space))
    print('  %-*s %-*s ' % (W, 'the clips\' fastest', V, '') + ' '.join('%-16s' % ('%s %4.0f' % (j, pace[j][0])) for j in JOINTS))
    print('  %-*s %-*s ' % (W, '', V, '') + ' '.join('%-16s' % ('(%s)' % pace[j][1])[:16] for j in JOINTS))
    listed = 0; not_played = 0
    for plan, what, f in got:
        if not f:
            not_played += 1; print('  %-*s %s' % (W, plan, 'not played')); continue
        over = [j for j in JOINTS if f[j][0] > o['over'] * pace[j][0]]; listed += bool(over)
        print('  %-*s %-*s ' % (W, plan, V, what) + ' '.join('%-16s' % ('%4.0f%s at %.2f' % (f[j][0], '*' if j in over else ' ', f[j][1])) for j in JOINTS))
    print('%d of %d runs with a joint over %.1f times the clips\' fastest%s' % (listed, len(got) - not_played, o['over'], '; not played: %d' % not_played if not_played else ''))
    return 1 if listed or not_played else 0


if __name__ == '__main__':
    sys.exit(main())
