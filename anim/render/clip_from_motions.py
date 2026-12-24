#!/usr/bin/env python3
"""Convert an engine motion from the pose tool's motions.json to the shared clip format.

    clip_from_motions.py <skill> <out.json> [--motions path/to/motions.json] [--tail]

Clip format (one file per skill):
  name, skill, dt (= 1/120 s), events in seconds {feetDown, takeoff, land, [handsDown, handsOff]},
  frames [{t, p[3] pelvis origin (m; x travel, y left, z up), q[4] pelvis orientation (w, x, y, z),
           a[16][3] joint angles {flex, abd, rot} in rad, tumble::Seg order}].
The clip is cut at the landing (the last frame is the landing pose). --tail keeps the engine's
landing absorption after it.
"""
import json, math, sys

import os
MOTIONS = (os.environ.get('TUMBLE_POSER_WEB') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'poser', 'web')).rstrip('/') + '/motions.json'
HZ = 120


def slerp(a, b, u):
    d = sum(x * y for x, y in zip(a, b))
    if d < 0:
        b, d = [-x for x in b], -d
    if d > 0.9999:
        q = [x + (y - x) * u for x, y in zip(a, b)]
    else:
        th = math.acos(d)
        s = math.sin(th)
        q = [x * math.sin((1 - u) * th) / s + y * math.sin(u * th) / s for x, y in zip(a, b)]
    n = math.sqrt(sum(x * x for x in q))
    return [x / n for x in q]


def lerp(a, b, u):
    return [x + (y - x) * u for x, y in zip(a, b)]


def convert(m, tail=False):
    t = m['t']
    phases = m['phases']                      # [first frame, last frame, 'feet' | 'hands' | 'air']
    ev = {}
    feet = [p for p in phases if p[2] == 'feet']
    hands = [p for p in phases if p[2] == 'hands']
    if feet and feet[0][0] == 0:
        ev['feetDown'] = 0.0
        ev['takeoff'] = t[feet[0][1]]
    if hands:
        ev['handsDown'] = t[hands[0][0]]
        ev['handsOff'] = t[hands[0][1]]
    land = [p for p in feet if p[0] > 0]
    end = t[-1]
    if land:
        ev['land'] = t[land[-1][0]]
        if not tail:
            end = ev['land']
    snap = lambda x: round(x * HZ) / HZ        # the engine steps at 120 Hz; t is rounded to 0.1 ms
    ev = {k: round(snap(v), 6) for k, v in ev.items()}
    n = int(round(end * HZ))
    frames, j = [], 0
    for k in range(n + 1):
        tk = k / HZ
        while j < len(t) - 2 and snap(t[j + 1]) <= tk:
            j += 1
        t0, t1 = snap(t[j]), snap(t[j + 1])
        u = min(1.0, max(0.0, (tk - t0) / (t1 - t0))) if t1 > t0 else 0.0
        a = lerp(m['a'][j], m['a'][j + 1], u)
        frames.append({
            't': round(tk, 6),
            'p': [round(v, 5) for v in lerp(m['p'][j], m['p'][j + 1], u)],
            'q': [round(v, 6) for v in slerp(m['q'][j], m['q'][j + 1], u)],
            'a': [[round(v, 5) for v in a[3 * s:3 * s + 3]] for s in range(16)],
        })
    return {'name': m['name'], 'skill': m['name'], 'dt': 1 / HZ, 'events': ev,
            'source': 'engine motion %s (%s)' % (m.get('id', '?'), m.get('source', '')), 'frames': frames}


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        sys.exit(__doc__)
    path = args[args.index('--motions') + 1] if '--motions' in args else MOTIONS
    motions = {m['name']: m for m in json.load(open(path))}
    if args[0] not in motions:
        sys.exit('no motion %r; have: %s' % (args[0], ', '.join(motions)))
    clip = convert(motions[args[0]], '--tail' in args)
    json.dump(clip, open(args[1], 'w'), separators=(',', ':'))
    print('%s: %d frames, %.4f s, events %s' % (args[1], len(clip['frames']), clip['frames'][-1]['t'], clip['events']))


main()
