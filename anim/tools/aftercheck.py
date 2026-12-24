#!/usr/bin/env python3
"""What follows a salto in the middle of the track, by the moment of the kick-out?

    aftercheck.py GAME_ROOT [--whips 3] [--keys left] [--holds 0.20,0.25,...] [--plan "up:0-0.9,shift:0-0.3;..."]
                  [--space -0.03] [--over 1.3] [--jobs 2] [--keep DIR]

GAME_ROOT is a built copy of the game (GAME_ROOT/build/tumbling_game, needs xvfb-run). In free play the game goes
on by itself after a salto that is not the last element: into a whip when the kick-out was clean, into a higher,
slower whip when he came down short, into a back handspring when he came down over-rotated. Each run plays
round-off, whips, salto with the keys of --keys held from the takeoff for one of --holds seconds (or the keys of
one --plan, as flycheck.py --plan: key:down-up in seconds after the takeoff, runs separated by ";"), presses
nothing after it, and prints:

  he lands   the game's name for the salto and how the pass ended, and the engine's word on the kick-out
             (TUMBLE_KIN_DEBUG: seconds off the best moment, then clean, short, over or a fall)
  next       the element the game played after it: its flight (s), the top of the centre of mass (m), the speed
             along (m/s), and the same for the element after that one
  joints     the fastest knees, hips, shoulders, elbows and spine move from 0.05 s before the salto's feet land
             to 0.15 s after the next takeoff (deg/s, and when in seconds from that landing), measured as
             flysnap.py does from the game's pose dump (TUMBLE_POSE_DUMP, 120 a second). A star marks a joint
             over --over times the fastest it moves anywhere, floor or air, in a published clip.
  jump       the largest one-frame jump of a joint in that window, when there is one: a step more than 3 degrees
             and more than twice as far as the steps before and after it (snapcheck.py's rule). A smooth motion
             has none however fast it is.

--space BEAT: Space for the salto goes down by script BEAT seconds from the last whip's touchdown instead of by
the game's test player (see flycheck.py). The level comes from TUMBLE_LEVEL (the game's default is Medium). Use
--whips 4 or fewer: after more the salto is the last element and lands on the mat.

Exit code 1 when a joint is over, a joint jumps, a run was not played, or the engine called the kick-out clean
and he did not go on into a whip.

What to expect (engine d319505 in game 0292ce0, three whips, Medium): a tuck held 0.20 to 0.35 s is a clean
single and 0.65 to 0.80 s a clean double; after both he goes on into a whip of 0.37 to 0.39 s at 6.0 to 6.2 m/s.
Held 0.55 or 0.60 s the double is short and the whip after it flies 0.51 s, 1.20 m high, at 4.6 m/s. Held 0.40
to 0.50 or 0.85 to 0.90 s he is over and goes into a back handspring, then whips from 4.7 m/s. Held 0.95 s he
falls. Pike, Up (the double layout) and the twisting saltos go on the same way, and nothing is listed: no joint
is over the limit and none jumps. On Hard with --space -0.03 the windows are narrower and a tuck held 0.50 s
falls. Up to engine 0a92294 one jump was listed, in every handspring after an over-rotated salto: both elbows
bent 15 degrees in one picture 0.29 s after the salto's landing, as the hands' contact began (a handspring the
player picks had none); the engine's owner fixed it in d319505."""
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
import paths                   # noqa: E402

JOINTS = fs.JOINTS
ROW = re.compile(r'^\s+(\S[^\n]*?)\s+som ([-\d.]+) tw ([-\d.]+) peakCOM ([\d.]+) takeoff ([\d.]+) flight ([\d.]+) vz ([-\d.]+) vx ([-\d.]+)', re.M)
HOLDS = '0.20,0.25,0.30,0.35,0.40,0.45,0.50,0.55,0.60,0.65,0.70,0.75,0.80,0.85,0.90,0.95'


def elements(text):
    """[(name, top of the centre of mass, takeoff time, flight, speed along)] of the pass the game printed."""
    return [(m.group(1).strip(), float(m.group(4)), float(m.group(5)), float(m.group(6)), float(m.group(8))) for m in ROW.finditer(text)]


def rates(t, o):
    """{joint: (deg/s, time)}: the fastest each joint moves, from one picture to the next but one."""
    out = {}
    for j, a in fs.measures(o).items():
        r = np.abs(a[2:] - a[:-2]) / (t[2:] - t[:-2])[:, None]
        k = int(np.argmax(r.max(1))); out[j] = (float(r.max()), float(t[1 + k]))
    return out


def jump(t, o):
    """(degrees, joint, time) of the largest one-frame jump, or None."""
    best = None
    for j, a in fs.measures(o).items():
        d = np.abs(np.diff(a, axis=0))
        if len(d) < 3:
            continue
        mid = d[1:-1]; side = np.maximum(d[:-2], d[2:]); hit = (mid > 3 + side) & (mid > 2 * side)
        if hit.any():
            k = np.unravel_index(int(np.argmax(np.where(hit, mid, 0))), mid.shape)
            if best is None or mid[k] > best[0]:
                best = (float(mid[k]), j, float(t[1 + k[0]]))
    return best


def clip_pace():
    """The fastest each joint moves anywhere (floor and air) in any published clip, and the clip it is from."""
    pace = {j: (0.0, '') for j in JOINTS}
    for f in sorted(os.listdir(paths.CLIPS)):
        if not f.endswith('.json'):
            continue
        try:
            t, o, _ = fc.clip_frames(f[:-5])
        except (KeyError, TypeError, ValueError):       # (parts.json and twist_poses.json are not clips)
            continue
        if len(t) < 5:
            continue
        got = rates(t, o)
        for j in JOINTS:
            if got[j][0] > pace[j][0]:
                pace[j] = (got[j][0], f[:-5])
    return pace


def run(job):
    root, seq, plan, takeoff, keep, at, presses = job
    dump = os.path.join(keep, re.sub(r'[^\w.]+', '_', plan) + '.txt')
    keys = sorted(presses + [(takeoff + 0.01 + a, k, 1) for k, a, b in fc.plan_of(plan)] + [(takeoff + 0.01 + b, k, 0) for k, a, b in fc.plan_of(plan)], key=lambda x: (x[0], x[2]))
    text = fc.play(root, seq, ','.join('%.3f:%s:%d' % x for x in keys), dump); el = elements(text)
    if len(el) <= at or not os.path.exists(dump):
        return plan, None
    end = re.search(r'Free play: *(.*)', text); kick = fc.KICK.findall(text)
    name, top, tk, flight, vx = el[at]; land = tk + flight; nxt = el[at + 1:at + 3]
    m = np.loadtxt(dump); t = m[:, 0]; o = m[:, 1:].reshape(len(m), 16, 3)
    w = np.where((t >= land - 0.05) & (t <= (nxt[0][2] + 0.15 if nxt else land + 0.6)))[0]
    if len(w) < 6:
        return plan, None
    tt = t[w[0] - 1:w[-1] + 2] - land; oo = o[w[0] - 1:w[-1] + 2]
    return plan, dict(name=name, end=end.group(1).strip() if end else '?', kick=kick[0] if kick else None, nxt=nxt, fast=rates(tt, oo), jump=jump(tt, oo))


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith('--'):
        print(__doc__); return 2
    root = os.path.abspath(args[0]); o = dict(whips=3, keys='left', holds=HOLDS, plan='', space=None, over=1.3, jobs=2, keep=None); i = 1
    while i < len(args):
        k = args[i].lstrip('-')
        if k not in o or i + 1 >= len(args):
            print(__doc__); return 2
        o[k] = type(o[k])(args[i + 1]) if o[k] is not None else args[i + 1]; i += 2
    if o['plan']:
        plans = [p.strip() for p in o['plan'].split(';') if p.strip()]; labels = plans
    else:
        holds = [float(x) for x in o['holds'].split(',')]
        plans = [','.join('%s:0-%.2f' % (k, h) for k in o['keys'].split('+')) for h in holds]; labels = ['held %.2f s' % h for h in holds]
    keep = os.path.abspath(o['keep']) if o['keep'] else tempfile.mkdtemp(prefix='aftercheck_'); os.makedirs(keep, exist_ok=True)
    space = None if o['space'] is None else float(o['space'])
    seq, presses, takeoff, at = fc.approach(root, o['whips'], space)
    pace = clip_pace()
    with ThreadPoolExecutor(o['jobs']) as ex:
        got = list(ex.map(run, [(root, seq, p, takeoff, keep, at, presses) for p in plans]))
    print('round-off, %d whips, salto%s, nothing pressed after it; level %s; Space %s'
          % (o['whips'], '' if o['plan'] else ' with %s held from the takeoff' % o['keys'], os.environ.get('TUMBLE_LEVEL', 'as the game sets it'),
             'by the test player' if space is None else 'by script %+.3f s from the touchdown' % space))
    print('the fastest in any published clip (deg/s): ' + ', '.join('%s %.0f (%s)' % (j, pace[j][0], pace[j][1]) for j in JOINTS) + '; * = over %.1f times that' % o['over'])
    L = max(len(x) for x in labels); V = max([24] + [len('%s, %s' % (r['name'], r['end'])) for p, r in got if r])
    print('%-*s  %-*s  %-16s | %-34s | %-28s | %s | %s' % (L, '', V, 'he lands', "the engine's word", 'next: flight, top, along', 'then', ' '.join('%-11s' % j for j in JOINTS), 'jump'))
    bad = 0
    for label, (plan, r) in zip(labels, got):
        if r is None:
            print('%-*s  not played' % (L, label)); bad += 1; continue
        k = r['kick']; nxt = r['nxt']
        show = lambda e: '%-15s %.2f s %.2f m %.2f' % (e[0][:15], e[3], e[1], e[4])
        js = ' '.join('%-11s' % ('%4.0f%s %+.2f' % (r['fast'][j][0], '*' if r['fast'][j][0] > o['over'] * pace[j][0] else ' ', r['fast'][j][1])) for j in JOINTS)
        over = sum(r['fast'][j][0] > o['over'] * pace[j][0] for j in JOINTS)
        odd = bool(k) and k[1] == 'clean' and not (nxt and nxt[0][0].startswith('Whip'))
        print('%-*s  %-*s  %-16s | %-34s | %-28s | %s | %s%s' % (L, label, V, '%s, %s' % (r['name'], r['end']), '%s s: %s' % k if k else '-', show(nxt[0]) if nxt else 'nothing', show(nxt[1])[:28] if len(nxt) > 1 else '-', js,
                                                                '%.0f deg %s %+.2f' % r['jump'] if r['jump'] else '-', '   CLEAN, BUT NO WHIP AFTER IT' if odd else ''))
        bad += over + bool(r['jump']) + odd
    print('%d joint speeds over the limit, one-frame jumps, runs not played or clean kick-outs without a whip after them' % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
