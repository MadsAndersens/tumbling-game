#!/usr/bin/env python3
"""Does he land the last skill on his feet, or do the knees come down to the mat?

    kneecheck.py GAME_ROOT [--whips 6] [--plan "left:0-0.70;left:0-1.20;up:0-0.87,shift:0-0.25;..."]
                 [--space -0.03] [--limit 0.15] [--jobs 2] [--keep DIR]

GAME_ROOT is a built copy of the game (GAME_ROOT/build/tumbling_game, needs xvfb-run). Each run plays round-off,
--whips whips and a salto with the keys of one plan held (as flycheck.py --plan: key:down-up in seconds after the
takeoff, runs separated by ";"; "left+down:0-0.66" holds both keys, "none" holds nothing; without --plan the list
PLANS below: every skill of the sheets and the Killer at a hold the engine calls clean on Medium, the triple at
three). After six whips the salto is the eighth and last element and lands on the end mat. For the second after
its feet land the tool reads the game's pose dump (TUMBLE_POSE_DUMP, 120 a second) and prints:

  he lands   the game's name for the salto, how the pass ended (stuck; landed = with a step; FALL) and the
             engine's word on the kick-out (TUMBLE_KIN_DEBUG: seconds off the best moment, then clean, short,
             over or a fall)
  landing    the engine's own line on that landing: degrees short of upright, how fast he comes down, how much
             deeper it makes the squat for that, and how much faster than the landing clip's the pelvis is going
             down as the feet touch (m/s; the z of "A" in its "kinStart landing" line)
  knees      the lowest the knee joints come above the mat's surface at rest (cm), for how long they are under
             --limit (s), and the angle of that shank to the mat at that moment (deg)
  pelvis, hands   the lowest they come (cm)
  bend       the deepest knee bend (deg; 0 is a straight leg)

The knee joint is the middle of the knee, the figure's leg is about 6 cm thick around it, and the feet sink 4 to
6 cm into the mat: a knee joint 6 cm above the surface is a knee on the mat, and one under 15 cm is a shank lying
nearly flat (under 30 degrees) with the seat on the heels. A squat on the feet keeps the knee joints above 15 cm
and the shanks steeper than 40 degrees. A star marks a run with the knee joints under --limit.

--space BEAT: Space for the salto goes down by script BEAT seconds from the last whip's touchdown instead of by
the game's test player (see flycheck.py). The level comes from TUMBLE_LEVEL (the game's default is Medium).

Exit code 1 when a run was not played, or when the knee joints come under --limit in a landing the game does
not call a fall.

What to expect (game 0292ce0 = engine d319505, six whips, Medium; the same on game 2244f85 = engine 0f36eef;
there the Miller was flown with Up let go at 0.65 s and Shift at 1.30 s, which lands 5.8 degrees over):
five of the sixteen landings are starred, all of them called clean by the engine and stuck by the game. The
double back tuck and the double pike land in a deep squat (knee joints 26 cm up, shanks 50 degrees, knees bent
98 degrees). The triple back tuck held 1.10 / 1.20 s comes down to 6 / 12 cm (shanks 14 / 24 degrees, under
15 cm for 0.13 / 0.06 s, bent 121 / 117 degrees) and only held 1.30 s stays at 21 cm; the double layout, the
straight full-in and the straight full-full come down to 11 to 12 cm (shanks 25 degrees, bent 116 degrees). The
Miller and the tucked full-in stay at 17 to 18 cm. The single saltos (layout, full and double twist, tuck,
pike) stay at 15 to 18 cm with shanks of 28 to 30 degrees: just over the limit. The half twist lands facing
the other way and stays at 35 cm. Every one of them comes down at 7.4 to 7.7 m/s and gets the deepest squat
the engine gives (0.140 m deeper). The starred ones are those whose pelvis is going down 2.4 to 3.7 m/s
faster than the landing clip's at the touchdown; the others have 0.9 to 1.6, but for the Miller (2.4, lands
5.8 degrees over) and the half twist. Short kick-outs come lower still (triple held 1.00 s and double layout
held 0.75 s: 5 cm). On Hard and on Easy the same skills are low by the same amounts (triple held 1.20 s: 8 cm
on Hard, 13 on Easy). On game a16253b (engine ff17b04: the twists of a Miller and a Killer are spread over the
flight when Up is let go early) the Miller and the Killer of the list, kicked out on time, come down to 10 cm.
Reported to the engine's owner on 2026-12-24, who confirmed it: the pelvis' extra speed at the touchdown was
taken out over 0.35 s, and the two landing clips begin more folded than the filmed landings."""
import os
import re
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.dirname(HERE))
import flycheck as fc          # noqa: E402  (plays the game by script, reads its pose dump)
import flysnap as fs           # noqa: E402  (joint angles from the segment origins)

S = fs.S
PLANS = ('none;shift:0-0.10;shift:0-0.25;shift:0-0.50;left:0-0.25;left+down:0-0.25;left:0-0.70;left+down:0-0.66;'
         'left:0-0.70,shift:0-0.25;up:0-0.90;up:0-0.87,shift:0-0.25;up:0-0.82,shift:0-0.82;up:0-0.25,shift:0-0.90;up:0-0.20,shift:0-1.00;'
         'left:0-1.10;left:0-1.20;left:0-1.30')
LANDING = re.compile(r'landing: ([-\d.]+) deg short,.*?comes down at ([\d.]+) m/s: ([-\d.]+) m deeper')
KIN = re.compile(r'^kinStart landing .*?A=\(([-\d.]+) ([-\d.]+)\)', re.M)


def keys_of(plan):
    """'left+down:0-0.66,shift:0-0.25' -> [(key, down, up)]; 'none' -> []."""
    if plan.strip() == 'none':
        return []
    parts = []
    for part in plan.split(','):
        k, _, rest = part.partition(':')
        parts += ['%s:%s' % (kk, rest) for kk in k.split('+')]
    return fc.plan_of(','.join(parts))


def run(job):
    root, seq, plan, takeoff, keep, at, presses, limit = job
    dump = os.path.join(keep, re.sub(r'[^\w.]+', '_', plan) + '.txt'); held = keys_of(plan)
    # keys of one instant come up before others go down, each in the order they are written (see flycheck.py)
    keys = sorted(presses + [(takeoff + 0.01 + a, k, 1) for k, a, b in held] + [(takeoff + 0.01 + b, k, 0) for k, a, b in held], key=lambda x: (x[0], x[2]))
    text = fc.play(root, seq, ','.join('%.3f:%s:%d' % x for x in keys), dump)
    el = [(m.group(1), float(m.group(4)), float(m.group(5))) for m in fc.ELEMENT.finditer(text)]
    if len(el) <= at or not os.path.exists(dump):
        return plan, None
    end = re.search(r'Free play: *(.*)', text); kick = fc.KICK.findall(text); land = LANDING.findall(text); kin = KIN.findall(text)
    m = np.loadtxt(dump); t, o = m[:, 0], m[:, 1:].reshape(len(m), 16, 3)
    T = el[at][1] + el[at][2]; w = (t > T - 0.02) & (t < T + 1.0)        # from the salto's own landing: a later touchdown may be the step
    if w.sum() < 12:
        return plan, None
    o = o[w]; knees = np.stack([o[:, S['shank_l'], 2], o[:, S['shank_r'], 2]], 1); low = np.unravel_index(knees.argmin(), knees.shape)
    side = 'lr'[low[1]]; shank = o[low[0], S['foot_' + side]] - o[low[0], S['shank_' + side]]
    return plan, dict(name=el[at][0], end=end.group(1).strip() if end else '?', kick=kick[-1] if kick else None,
                      land=land[-1] if land else None, sink=float(kin[-1][1]) if kin else None,
                      knee=knees.min(), under=(knees.min(1) < limit).sum() / 120.0,
                      shank=np.degrees(np.arcsin(min(1.0, abs(shank[2]) / np.linalg.norm(shank)))),
                      pelvis=o[:, S['pelvis'], 2].min(), hands=min(o[:, S['hand_l'], 2].min(), o[:, S['hand_r'], 2].min()),
                      bend=fs.measures(o)['knee'].max())


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith('--'):
        print(__doc__); return 2
    root = os.path.abspath(args[0]); o = dict(whips=6, plan=PLANS, space=None, limit=0.15, jobs=2, keep=None); i = 1
    while i < len(args):
        k = args[i].lstrip('-')
        if k not in o or i + 1 >= len(args):
            print(__doc__); return 2
        o[k] = type(o[k])(args[i + 1]) if o[k] is not None else args[i + 1]; i += 2
    plans = [p.strip() for p in o['plan'].split(';') if p.strip()]
    keep = o['keep'] or tempfile.mkdtemp(prefix='kneecheck_'); os.makedirs(keep, exist_ok=True)
    space = None if o['space'] is None else float(o['space'])
    seq, presses, takeoff, at = fc.approach(root, o['whips'], space)
    with ThreadPoolExecutor(o['jobs']) as ex:
        got = list(ex.map(run, [(root, seq, p, takeoff, keep, at, presses, o['limit']) for p in plans]))
    print('round-off, %d whips, salto with the keys of each run (seconds after the takeoff); level %s; Space %s'
          % (o['whips'], os.environ.get('TUMBLE_LEVEL', 'as the game sets it'), 'by the test player' if space is None else 'by script %+.3f s from the touchdown' % space))
    L = max(len(p) for p in plans); V = max([24] + [len('%s, %s' % (r['name'], r['end'])) for p, r in got if r])
    print('%-*s  %-*s  %-16s | %-44s | %-28s | %6s %5s | %5s' % (L, '', V, 'he lands', "the engine's word", 'landing: short, comes down, deeper, pelvis', 'knees: lowest, under, shank', 'pelvis', 'hands', 'bend'))
    bad = 0
    for plan, r in got:
        if r is None:
            print('%-*s  not played' % (L, plan)); bad += 1; continue
        low = r['knee'] < o['limit']; fall = r['end'].upper().startswith('FALL')
        land = '%5.1f deg, %4.2f m/s, %5.3f m' % tuple(float(x) for x in r['land']) if r['land'] else '-'
        print('%-*s  %-*s  %-16s | %-44s | %5.1f cm%s %5.3f s %3.0f deg  | %6.1f %5.1f | %5.0f' % (
            L, plan, V, '%s, %s' % (r['name'], r['end']), '%s s: %s' % r['kick'] if r['kick'] else '-',
            land + (', %+5.2f m/s' % r['sink'] if r['sink'] is not None else ''), 100 * r['knee'], '*' if low else ' ', r['under'], r['shank'],
            100 * r['pelvis'], 100 * r['hands'], r['bend']))
        bad += low and not fall
    print('%d runs not played or with the knee joints under %.0f cm in a landing the game does not call a fall' % (bad, 100 * o['limit']))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
