#!/usr/bin/env python3
"""The salto of the game's controls of 2026-12-23 (Space takes off, the keys held in the air shape it) in
numbers, next to the filmed clips measured the same way:

    flycheck.py GAME_ROOT [--keys left|left+down|up] [--holds 0.2,0.25,...] [--clips a,b] [--whips 5]
                [--jobs 3] [--keep DIR]

GAME_ROOT is a built copy of the game with those controls (GAME_ROOT/build/tumbling_game, needs xvfb-run). Each
run plays round-off, whips, salto by script with the keys going down 0.01 s after the takeoff and up HOLD seconds
later, and reads the figure's joints from the game's own pose dump (TUMBLE_POSE_DUMP, 120 a second):

  what he landed       the skill the game names, stuck / landed / FALL, the flight, the somersaults at the landing
  closes               when the knees (Left) or hips (Left+Down) bend past 90 degrees
  opens                when they come back under 90 degrees, and how many somersaults he has done by then
  open                 when they are under 30 degrees (hips: 40), and the somersaults by then
  spin                 somersaults a second from 0.35 s to the opening
  open before the feet how long he flies stretched before he lands

The lines under "the film" are the published clips, which are the filmed athletes: double_back_tuck and
triple_back_tuck from the 2026 Worlds broadcast, back_tuck and back_pike from Mads's standing saltos. A hold whose
numbers lie on a clip's line looks like that film; Up (the tight straight shape) has no closing to measure and
prints only what he landed.

What to expect (engine 99b1969, five whips): the filmed double back tuck opens at 0.84 s after 1.42 somersaults
and is open for the last 0.30 s; the holds that stick (0.50 to 0.65 s) open at 0.61 to 0.75 s after 1.00 to 1.44
somersaults and are open for 0.52 to 0.36 s. Only the longest hold that still sticks looks like the film; he spins
2.4 to 2.7 somersaults a second tucked against the film's 2.1."""
import sys, os, re, json, subprocess, tempfile, shutil
from concurrent.futures import ThreadPoolExecutor
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..'))
import paths
from tumble_body import Body, S

ELEMENT = re.compile(r'^\s+(\S.*?)\s+som\s+([-\d.]+)\s+tw\s+[-\d.]+\s+peakCOM\s+[-\d.]+\s+takeoff\s+([\d.]+)\s+flight\s+([\d.]+)', re.M)
FILM = {'left': ['double_back_tuck', 'triple_back_tuck', 'back_tuck'], 'left+down': ['back_pike'], 'up': []}
HOLDS = {'left': [0.2, 0.3, 0.4, 0.45, 0.5, 0.55, 0.6, 0.65, 0.7, 0.75, 0.8, 0.85, 0.9, 0.95, 1.0],
         'left+down': [0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0], 'up': [0.2, 0.4, 0.6, 0.7, 0.8, 0.9, 1.0]}
B = Body()


def angle(u, v):
    return np.degrees(np.arccos(np.clip(np.sum(u * v, -1) / (np.linalg.norm(u, axis=-1) * np.linalg.norm(v, axis=-1) + 1e-12), -1, 1)))


def shape(t, o, flight, joint):
    """t from the takeoff, o (N, 16, 3) segment origins. Returns the measures as a dict (times in s, NaN = never)."""
    hip = 0.5 * (o[:, S['thigh_l']] + o[:, S['thigh_r']]); knee = 0.5 * (o[:, S['shank_l']] + o[:, S['shank_r']])
    ankle = 0.5 * (o[:, S['foot_l']] + o[:, S['foot_r']]); neck = o[:, S['head']]
    bend = angle(knee - hip, ankle - knee) if joint == 'knee' else angle(neck - hip, hip - knee)
    a = np.unwrap(np.arctan2((neck - hip)[:, 0], (neck - hip)[:, 2])); i0 = int(np.argmin(abs(t)))
    som = (a - a[i0]) / (2 * np.pi); som = som * (np.sign(som[int(np.argmin(abs(t - min(0.5, flight))))]) or 1)
    air = (t >= 0) & (t <= flight); tt, b, s = t[air], bend[air], som[air]; low = 30 if joint == 'knee' else 40
    up = [i for i in range(1, len(b)) if b[i - 1] < 90 <= b[i]]; down = [i for i in range(1, len(b)) if b[i - 1] >= 90 > b[i]]
    flat = [i for i in range(1, len(b)) if b[i - 1] >= low > b[i] and (not down or i > down[-1])]
    at = lambda i: (tt[i], s[i]); nan = (float('nan'), float('nan'))
    closes = tt[up[0]] if up else float('nan'); (opens, som_opens) = at(down[-1]) if down else nan; (open_, som_open) = at(flat[0]) if flat else nan
    i35 = int(np.argmin(abs(tt - 0.35)))
    spin = (som_opens - s[i35]) / (opens - 0.35) if opens == opens and opens > 0.45 else float('nan')
    return dict(closes=closes, tightest=b.max(), opens=opens, som_opens=som_opens, open=open_, som_open=som_open, spin=spin,
                floats=flight - open_, som=s[-1])


def clip_shape(name, joint):
    d = json.load(open(os.path.join(paths.CLIPS, name + '.json'))); ev = d['events']
    t = np.array([f['t'] for f in d['frames']]) - ev['takeoff']
    o = np.array([B.fk(np.array(f['p']), np.array(f['q']), np.array(f['a']))[1] for f in d['frames']])
    return ev['land'] - ev['takeoff'], shape(t, o, ev['land'] - ev['takeoff'], joint)


def play(root, seq, script, dump=None):
    d = tempfile.mkdtemp(prefix='flycheck_')
    cmd = ['xvfb-run', '-a', os.path.join(root, 'build', 'tumbling_game'), '--live', '--free', '--seq', seq, '--fps', '0', '--shots', d] + (['--script', script] if script else [])
    try:
        r = subprocess.run(cmd, cwd=root, capture_output=True, text=True, timeout=300, env=dict(os.environ, **({'TUMBLE_POSE_DUMP': dump} if dump else {})))
    finally:
        shutil.rmtree(d, ignore_errors=True)
    return r.stdout + r.stderr


def run(job):
    root, seq, keys, takeoff, hold, keep, joint, at = job
    ks = keys.split('+'); dump = os.path.join(keep, '%s_%.2f.txt' % (keys.replace('+', '_'), hold))
    script = ','.join(['%.3f:%s:1' % (takeoff + 0.01, k) for k in ks] + ['%.3f:%s:0' % (takeoff + 0.01 + hold, k) for k in ks])
    text = play(root, seq, script, dump); el = [(m.group(1), float(m.group(2)), float(m.group(3)), float(m.group(4))) for m in ELEMENT.finditer(text)]
    end = re.search(r'Free play: *(.*)', text)
    if len(el) <= at or not os.path.exists(dump):
        return hold, None, 'not played', None
    name, som, tk, fl = el[at]; m = np.loadtxt(dump)
    return hold, (name, som, fl), end.group(1).strip() if end else '?', shape(m[:, 0] - tk, m[:, 1:].reshape(len(m), 16, 3), fl, joint)


def line(label, what, flight, m, joint):
    f = lambda x, n=2: ('%.*f' % (n, x)) if x == x else '-'
    if joint is None:
        return '  %-13s %-44s %s s' % (label, what, f(flight))
    return '  %-13s %-44s %s s %5s  %6s %5.0f  %6s %5s  %6s %5s  %6s  %6s' % (label, what, f(flight), f(m['som']), f(m['closes']), m['tightest'], f(m['opens']), f(m['som_opens']),
                                                                             f(m['open']), f(m['som_open']), f(m['spin']), f(m['floats']))


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith('--'):
        print(__doc__); return 2
    root = os.path.abspath(args[0]); o = dict(keys='left', holds='', clips='', whips=5, jobs=3, keep=None); i = 1
    while i < len(args):
        k = args[i].lstrip('-')
        if k not in o or i + 1 >= len(args):
            print(__doc__); return 2
        o[k] = type(o[k])(args[i + 1]) if o[k] is not None else args[i + 1]; i += 2
    keys = o['keys']
    if keys not in HOLDS:
        print(__doc__); return 2
    joint = {'left': 'knee', 'left+down': 'hip', 'up': None}[keys]
    holds = [float(x) for x in o['holds'].split(',')] if o['holds'] else HOLDS[keys]; clips = o['clips'].split(',') if o['clips'] else FILM[keys]
    keep = o['keep'] or tempfile.mkdtemp(prefix='flycheck_'); os.makedirs(keep, exist_ok=True)
    seq = ','.join(['whip'] * o['whips'] + ['salto']); at = o['whips'] + 1
    el = [(m.group(1), float(m.group(3))) for m in ELEMENT.finditer(play(root, seq, ''))]
    if len(el) <= at or [e[0] for e in el[:at]] != ['Round-off'] + ['Whip'] * o['whips']:
        sys.exit('the game did not play round-off, %d whips, salto (is it built with the new controls?): %s' % (o['whips'], [e[0] for e in el]))
    takeoff = el[at][1]
    with ThreadPoolExecutor(o['jobs']) as ex:
        got = list(ex.map(run, [(root, seq, keys, takeoff, h, keep, joint or 'knee', at) for h in holds]))
    part = {'knee': 'knees', 'hip': 'hips', None: ''}[joint]
    if joint:
        print('  %-13s %-44s %6s %5s  %6s %5s  %6s %5s  %6s %5s  %6s  %6s' % ('', '', 'flight', 'som', 'closes', 'most', 'opens', 'som', 'open', 'som', 'spin', 'floats'))
        print('the film (the published clips, %s measured the same way)' % part)
        for c in clips:
            fl, m = clip_shape(c, joint); print(line('', c, fl, m, joint))
    print('the game: Space, then %s held from the takeoff (%d whips before it, takeoff at %.3f s)' % ({'left': 'Left', 'left+down': 'Left+Down', 'up': 'Up'}[keys], o['whips'], takeoff))
    for hold, e, end, m in got:
        if e is None:
            print('  held %.2f s   %s' % (hold, end)); continue
        print(line('held %.2f s' % hold, '%s, %s' % (e[0], end), e[2], m, joint))
    if not o['keep']:
        shutil.rmtree(keep, ignore_errors=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
