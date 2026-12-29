#!/usr/bin/env python3
"""The salto of the game's controls of 2026-12-23 (Space takes off, the keys held in the air shape it) in
numbers, next to the filmed clips measured the same way:

    flycheck.py GAME_ROOT [--keys left|left+down|up|shift|none] [--holds 0.2,0.25,...] [--clips a,b] [--whips 5]
                [--plan "shift:0-0.9;up:0-0.5,shift:0-0.9"] [--body all|0.6,0.65] [--space -0.03] [--jobs 3] [--keep DIR]

GAME_ROOT is a built copy of the game with those controls (GAME_ROOT/build/tumbling_game, needs xvfb-run). Each
run plays round-off, whips, salto by script with the keys going down 0.01 s after the takeoff and up HOLD seconds
later, and reads the figure's joints from the game's own pose dump (TUMBLE_POSE_DUMP, 120 a second):

  what he landed       the skill the game names, how the pass ended (stuck / landed / FALL: with five whips the
                       salto is the last element, with fewer the game goes on with whips), the flight, the
                       somersaults at the landing; in brackets the engine's own word on the kick-out (how much too
                       late or too early he let go; clean, short, over or a fall), where it prints one
  closes               when the knees (Left) or hips (Left+Down) bend past 90 degrees (the knees as the mean of
                       both legs, each measured on its own, so that knees held apart read the same)
  opens                when they come back under 90 degrees, and how many somersaults he has done by then
  open                 when they are under 30 degrees (hips: 40), and the somersaults by then
  spin                 somersaults a second from 0.35 s to the opening
  open before the feet how long he flies stretched before he lands

The lines under "the film" are the published clips, which are the filmed athletes: double_back_tuck and
triple_back_tuck from the 2026 Worlds broadcast, back_tuck and back_pike from Mads's standing saltos. A hold whose
numbers lie on a clip's line looks like that film; Up (the tight straight shape) has no closing to measure and
prints only what he landed.

Under it, for every run: how far the trunk has turned over at each tenth of the flight, as the game's lean minus
that of the published clip of the skill he landed (the twists' last tenths follow the layout's landing, not the
filmed one). Plus = the game is ahead of the film at that point of the flight. The salto does not fly as long as
each filmed skill, so the same tenth is not the same moment. --keys none (nothing held: the layout) and --keys
shift (the twists) have no shape to time and print only this table.

--plan: instead of one set of keys held from the takeoff, runs of their own, separated by ";". Each run lists
keys with the time each goes down and up in seconds after the takeoff: "up:0-0.5,shift:0-0.9" holds Up for the
first half second and Shift for 0.9 s; a key may come twice ("up:0-0.3,up:0.5-0.7,shift:0-1") and may go down
before the takeoff ("up:-0.05-0.85": while the feet are still on the floor).

The twist table (whenever a run twists a quarter turn or more, and always with --keys shift or --plan): the turns
about the long axis at each tenth of the flight (0 = square to the track), when each half turn is round (to within
7 degrees), and the fastest twisting, read from the line through the shoulders. On top the four filmed twists (the published clips of
Mads's video) measured the same way: a held Shift that twists like the film passes its half turns at those times.

--body all, or a list of hold times: for those runs a third table, the body at each twentieth of the flight as
the game minus the clip of the skill he landed: knees and hips (0 = straight), arms (the upper arm from the trunk:
0 = down along the body, 180 = overhead), elbows, and the spin in somersaults a second. It shows where in the
flight the game's shape or turning leaves the film's.

--space BEAT: who presses Space for the salto. Without it the game's own test player does, always 0.06 s before
the feet land. With it the test player plays the whips only and Space goes down by script BEAT seconds from the
moment the game expects the last whip's feet (the game's own beat; negative = before, positive = after) and up
0.05 s later. The engine takes off differently by that moment (tools/beatcheck.py): a press in the last 0.04 s
before the feet land, where its best beat (-0.03) lies and where a person presses, goes through its late-pick
path, with a contact of 0.076 s instead of 0.100 s and a flight 10 cm higher than at the test player's press, so
the holds that stick lie 0.01 to 0.02 s earlier (engine 0f36eef). A key that is down while Space goes down counts
as the game counts it (Space + Down is a handspring).

What to expect (engine 99b1969, five whips): the filmed double back tuck opens at 0.84 s after 1.42 somersaults
and is open for the last 0.30 s; the holds that stick (0.50 to 0.65 s) open at 0.61 to 0.75 s after 1.00 to 1.44
somersaults and are open for 0.52 to 0.36 s. Only the longest hold that still sticks looks like the film; he spins
2.4 to 2.7 somersaults a second tucked against the film's 2.1. In turn-over the double held 0.55 s stays within
21 degrees of the filmed one (ahead in the middle of the flight); held 0.65 s it is 62 degrees ahead at six tenths.
The triple is 50 to 63 degrees behind the filmed one up to the middle (it goes in like the double) and up to 50
ahead at eight tenths. The double layout (Up 0.8 s) starts 20 to 32 degrees behind its clip and is 38 ahead at
seven tenths. Nothing held and Shift held 0.30 or 0.55 s: within 9 degrees of the clip at every tenth, most at the
takeoff, in 1.22 s of flight against the filmed 1.08 to 1.12 s; the half twist (Shift 0.10 s) up to 13 degrees."""
import sys, os, re, json, subprocess, tempfile, shutil
from concurrent.futures import ThreadPoolExecutor
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..'))
import paths
from tumble_body import Body, S

ELEMENT = re.compile(r'^\s+(\S.*?)\s+som\s+([-\d.]+)\s+tw\s+([-\d.]+)\s+peakCOM\s+[-\d.]+\s+takeoff\s+([\d.]+)\s+flight\s+([\d.]+)', re.M)
PICK = re.compile(r'^set (\d+) .*? beat ([-+\d.]+) t ([\d.]+)', re.M)       # TUMBLE_PUNCH_LOG: element, ..., the press from the touchdown, the time
KICK = re.compile(r'^kick-out t=[\d.]+, [\d.]+ s to go: \S+, ([-+][\d.]+) s off,.*? (clean|short|over|a fall)\s*$', re.M)
FILM = {'left': ['double_back_tuck', 'triple_back_tuck', 'back_tuck'], 'left+down': ['back_pike'], 'up': []}     # keys with a shape to time: the clips on top
HOLDS = {'left': [0.2, 0.3, 0.4, 0.45, 0.5, 0.55, 0.6, 0.65, 0.7, 0.75, 0.8, 0.85, 0.9, 0.95, 1.0],
         'left+down': [0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0], 'up': [0.2, 0.4, 0.6, 0.7, 0.8, 0.9, 1.0],
         'shift': [0.1, 0.3, 0.55], 'none': [0.0]}
TWISTS = ['half_twist', 'full_twist', 'one_half_twist', 'double_full']        # the filmed twists, on top of the twist table
HELD = {'left': 'Left', 'left+down': 'Left+Down', 'up': 'Up', 'shift': 'Shift', 'none': 'nothing'}
CLIP_OF = {'Back layout': 'back_layout', 'Half twist': 'half_twist', 'Full twist': 'full_twist', 'Double full': 'double_full', 'Back tuck': 'back_tuck', 'Back pike': 'back_pike',
           'Double back tuck': 'double_back_tuck', 'Triple back tuck': 'triple_back_tuck', 'Double layout': 'double_layout'}     # what the game prints: the published clip
TENTHS = np.linspace(0, 1, 11); TWENTIETHS = np.linspace(0, 1, 21)
PARTS = ['knees', 'hips', 'arms', 'elbows', 'spin']
B = Body()


def angle(u, v):
    return np.degrees(np.arccos(np.clip(np.sum(u * v, -1) / (np.linalg.norm(u, axis=-1) * np.linalg.norm(v, axis=-1) + 1e-12), -1, 1)))


def knee_bend(o):
    """How far the knees are bent (deg, 0 = straight): each leg measured on its own, then the mean of the two. The
    line through the middle of both knees would read a tuck with the knees apart as 5 to 9 degrees less bent than
    it is, and the triple back tuck is published with the knees apart."""
    one = lambda x: angle(o[:, S['shank_' + x]] - o[:, S['thigh_' + x]], o[:, S['foot_' + x]] - o[:, S['shank_' + x]])
    return 0.5 * (one('l') + one('r'))


def shape(t, o, flight, joint):
    """t from the takeoff, o (N, 16, 3) segment origins. Returns the measures as a dict (times in s, NaN = never)."""
    hip = 0.5 * (o[:, S['thigh_l']] + o[:, S['thigh_r']]); knee = 0.5 * (o[:, S['shank_l']] + o[:, S['shank_r']])
    neck = o[:, S['head']]
    bend = knee_bend(o) if joint == 'knee' else angle(neck - hip, hip - knee)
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


def lean(t, o, flight):
    """The trunk's lean from the vertical (deg, growing as he turns over) at each tenth of the flight."""
    hip = 0.5 * (o[:, S['thigh_l']] + o[:, S['thigh_r']]); neck = o[:, S['head']]
    a = np.degrees(np.unwrap(np.arctan2((neck - hip)[:, 0], (neck - hip)[:, 2]))); i0 = int(np.argmin(abs(t)))
    a = (a - 360 * np.round(a[i0] / 360)) * (np.sign(a[int(np.argmin(abs(t - 0.5 * flight)))] - a[i0]) or 1)
    return np.interp(TENTHS * flight, t, a)


def body(t, o, flight):
    """Knees, hips, arms, elbows (deg) and spin (somersaults a second) at each twentieth of the flight."""
    side = lambda a, b: 0.5 * (o[:, S[a]] + o[:, S[b]])
    hip, knee, neck = side('thigh_l', 'thigh_r'), side('shank_l', 'shank_r'), o[:, S['head']]
    arm = lambda x: (angle(o[:, S['forearm_' + x]] - o[:, S['upperarm_' + x]], hip - neck), angle(o[:, S['forearm_' + x]] - o[:, S['upperarm_' + x]], o[:, S['hand_' + x]] - o[:, S['forearm_' + x]]))
    (al, el), (ar, er) = arm('l'), arm('r')
    a = np.unwrap(np.arctan2((neck - hip)[:, 0], (neck - hip)[:, 2])) / (2 * np.pi)
    a = a * (np.sign(a[int(np.argmin(abs(t - 0.5 * flight)))] - a[int(np.argmin(abs(t)))]) or 1)
    at = TWENTIETHS * flight; spin = (np.interp(at + 0.03, t, a) - np.interp(at - 0.03, t, a)) / 0.06
    f = lambda v: np.interp(at, t, v)
    return dict(knees=f(knee_bend(o)), hips=f(angle(neck - hip, hip - knee)), arms=f(0.5 * (al + ar)), elbows=f(0.5 * (el + er)), spin=spin)


def twist(t, o, flight):
    """Turns about the long axis from the line through the shoulders: at each tenth of the flight, when each half
    turn is round to within 7 degrees (s after the takeoff), and the fastest twisting (deg/s)."""
    hip = 0.5 * (o[:, S['thigh_l']] + o[:, S['thigh_r']]); ax = o[:, S['head']] - hip; ax = ax / np.linalg.norm(ax, axis=1)[:, None]
    sh = o[:, S['upperarm_l']] - o[:, S['upperarm_r']]
    e1 = np.array([0.0, 1.0, 0.0]) - ax * ax[:, 1:2]; e1 = e1 / np.linalg.norm(e1, axis=1)[:, None]; e2 = np.cross(ax, e1)     # across the track, seen along the body
    psi = np.unwrap(np.arctan2(np.sum(sh * e2, 1), np.sum(sh * e1, 1))) / (2 * np.pi)
    air = (t >= 0) & (t <= flight); tt = t[air]; w = psi[air] - 0.5 * np.round(psi[air][0] / 0.5)      # from square to the track: a filmed twist has begun as he leaves the floor
    w = w * (np.sign(w[int(np.argmax(abs(w)))]) or 1)
    halves = []
    for k in range(1, 12):
        over = np.nonzero(w >= 0.5 * k - 0.02)[0]
        if not len(over):
            break
        halves.append(tt[over[0]])
    n = max(1, int(round(0.05 / max(1e-6, np.median(np.diff(tt))))))
    fastest = 360 * np.max(w[n:] - w[:-n]) / (tt[n] - tt[0]) if len(w) > n else 0.0
    return np.interp(TENTHS * flight, tt, w), halves, fastest


def plan_of(text):
    """'up:0-0.5,shift:0-0.9' -> [(key, down, up)] in seconds after the takeoff."""
    out = []
    for part in text.split(','):
        m = re.fullmatch(r'\s*(\w+)\s*:\s*(-?[\d.]+)-(-?[\d.]+)\s*', part)          # a time before the takeoff is negative: "up:-0.05-0.85"
        if not m:
            sys.exit('--plan: cannot read "%s" (wanted key:down-up, e.g. shift:0-0.9)' % part)
        out.append((m.group(1), float(m.group(2)), float(m.group(3))))
    return out


def clip_frames(name):
    d = json.load(open(os.path.join(paths.CLIPS, name + '.json'))); ev = d['events']
    t = np.array([f['t'] for f in d['frames']]) - ev['takeoff']
    o = np.array([B.fk(np.array(f['p']), np.array(f['q']), np.array(f['a']))[1] for f in d['frames']])
    return t, o, ev['land'] - ev['takeoff']


def clip_shape(name, joint):
    t, o, flight = clip_frames(name)
    return flight, shape(t, o, flight, joint)


def play(root, seq, script, dump=None):
    d = tempfile.mkdtemp(prefix='flycheck_')
    cmd = ['xvfb-run', '-a', os.path.join(root, 'build', 'tumbling_game'), '--live', '--free', '--seq', seq, '--fps', '0', '--shots', d] + (['--script', script] if script else [])
    try:
        r = subprocess.run(cmd, cwd=root, capture_output=True, text=True, timeout=300,
                           env=dict(os.environ, TUMBLE_KIN_DEBUG='1', TUMBLE_PUNCH_LOG='1', **({'TUMBLE_POSE_DUMP': dump} if dump else {})))
    finally:
        shutil.rmtree(d, ignore_errors=True)
    return r.stdout + r.stderr


def approach(root, whips, space=None):
    """Plays round-off, whips, salto with no key held and returns (seq, presses, takeoff, at): the list for --seq,
    the presses [(time, key, down)] that go in front of every run's script, the salto's takeoff time and its place
    in the pass. space None: the game's test player takes off (0.06 s before the feet land). A number: the test
    player plays the whips only, and Space goes down by script that many seconds from the moment the game expects
    the last whip's feet."""
    ok = lambda el: len(el) > at and [e[0] for e in el[:at]] == ['Round-off'] + ['Whip'] * whips
    seq = ','.join(['whip'] * whips + ['salto']); at = whips + 1
    text = play(root, seq, ''); el = [(m.group(1), float(m.group(4))) for m in ELEMENT.finditer(text)]
    if not ok(el):
        sys.exit('the game did not play round-off, %d whips, salto (is it built with the new controls?): %s' % (whips, [e[0] for e in el]))
    if space is None:
        return seq, [], el[at][1], at
    picks = [(float(m.group(2)), float(m.group(3))) for m in PICK.finditer(text) if int(m.group(1)) == at]
    if not picks:
        sys.exit('--space: this game does not print when the salto was picked (TUMBLE_PUNCH_LOG), so the touchdown is not known')
    down = picks[-1][1] - picks[-1][0] + space          # the game expects the feet at the test player's press minus its beat
    presses = [(down, 'space', 1), (down + 0.05, 'space', 0)]; seq = ','.join(['whip'] * whips)
    el = [(m.group(1), float(m.group(4))) for m in ELEMENT.finditer(play(root, seq, ','.join('%.3f:%s:%d' % x for x in presses)))]
    if not ok(el):
        sys.exit('Space %+.3f s from the touchdown did not take off for a salto after %d whips: %s' % (space, whips, [e[0] for e in el]))
    return seq, presses, el[at][1], at


def run(job):
    root, seq, label, plan, takeoff, keep, joint, at, presses = job
    dump = os.path.join(keep, re.sub(r'[^\w.]+', '_', label) + '.txt')
    # keys of one instant come up before others go down, each in the order they are written: with Left+Down, Left is
    # let go first, so the kick-out comes out of the pike (Down let go first leaves Left alone for a moment, and the
    # engine then names the double a tucked one)
    keys = sorted(presses + [(takeoff + 0.01 + a, k, 1) for k, a, b in plan] + [(takeoff + 0.01 + b, k, 0) for k, a, b in plan], key=lambda x: (x[0], x[2]))
    script = ','.join('%.3f:%s:%d' % x for x in keys)
    text = play(root, seq, script, dump); el = [(m.group(1), float(m.group(2)), float(m.group(4)), float(m.group(5)), float(m.group(3))) for m in ELEMENT.finditer(text)]
    end = re.search(r'Free play: *(.*)', text)
    if len(el) <= at or not os.path.exists(dump):
        return label, None, 'not played', None, None, None, None
    name, som, tk, fl, tw = el[at]; m = np.loadtxt(dump); t, o = m[:, 0] - tk, m[:, 1:].reshape(len(m), 16, 3)
    end = end.group(1).strip() if end else '?'; kick = KICK.findall(text)       # the engine's own word on the kick-out, where it prints one
    if kick:
        end += ' (%s s: %s)' % kick[-1]
    return label, (name, som, fl, tw), end, shape(t, o, fl, joint or 'knee'), lean(t, o, fl), body(t, o, fl), twist(t, o, fl)


def line(label, what, flight, m, joint, W=13, V=44):
    f = lambda x, n=2: ('%.*f' % (n, x)) if x == x else '-'
    if joint is None:
        return '  %-*s %-*s %s s' % (W, label, V, what, f(flight))
    return '  %-*s %-*s %s s %5s  %6s %5.0f  %6s %5s  %6s %5s  %6s  %6s' % (W, label, V, what, f(flight), f(m['som']), f(m['closes']), m['tightest'], f(m['opens']), f(m['som_opens']),
                                                                           f(m['open']), f(m['som_open']), f(m['spin']), f(m['floats']))


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith('--'):
        print(__doc__); return 2
    root = os.path.abspath(args[0]); o = dict(keys='left', holds='', clips='', whips=5, jobs=3, keep=None, body='', plan='', space=None); i = 1
    while i < len(args):
        k = args[i].lstrip('-')
        if k not in o or i + 1 >= len(args):
            print(__doc__); return 2
        o[k] = type(o[k])(args[i + 1]) if o[k] is not None else args[i + 1]; i += 2
    keys = o['keys']
    if keys not in HOLDS:
        print(__doc__); return 2
    joint = None if o['plan'] else {'left': 'knee', 'left+down': 'hip'}.get(keys)
    holds = [float(x) for x in o['holds'].split(',')] if o['holds'] else HOLDS[keys]; clips = o['clips'].split(',') if o['clips'] else FILM.get(keys, [])
    if o['plan']:                                   # runs of their own: (what the tables call the run, its keys)
        runs = [(x.strip(), plan_of(x)) for x in o['plan'].split(';') if x.strip()]
    else:
        runs = [('held %.2f s' % h if h > 0 and keys != 'none' else 'nothing held', [(k, 0.0, h) for k in keys.split('+')] if h > 0 and keys != 'none' else []) for h in holds]
    keep = os.path.abspath(o['keep']) if o['keep'] else tempfile.mkdtemp(prefix='flycheck_'); os.makedirs(keep, exist_ok=True)
    space = None if o['space'] is None else float(o['space'])
    seq, presses, takeoff, at = approach(root, o['whips'], space)
    by = 'Space' if space is None else 'Space by script %+.3f s from the touchdown' % space
    with ThreadPoolExecutor(o['jobs']) as ex:
        got = list(ex.map(run, [(root, seq, label, plan, takeoff, keep, joint, at, presses) for label, plan in runs]))
    W = max([13] + [len(g[0]) for g in got]); shapes = keys in FILM and not o['plan']
    V = max([44] + [len('%s, %s' % (g[1][0], g[2])) for g in got if g[1]])           # the widest 'what he landed'
    if shapes and joint:
        print('  %-*s %-*s %6s %5s  %6s %5s  %6s %5s  %6s %5s  %6s  %6s' % (W, '', V, '', 'flight', 'som', 'closes', 'most', 'opens', 'som', 'open', 'som', 'spin', 'floats'))
        print('the film (the published clips, %s measured the same way)' % {'knee': 'knees', 'hip': 'hips'}[joint])
        for c in clips:
            fl, m = clip_shape(c, joint); print(line('', c, fl, m, joint, W, V))
    if o['plan']:
        print('the game: %s, then the keys of each run, in seconds after the takeoff (%d whips before it, takeoff at %.3f s)' % (by, o['whips'], takeoff))
    else:
        print('the game: %s, then %s held from the takeoff (%d whips before it, takeoff at %.3f s)' % (by, HELD[keys], o['whips'], takeoff))
    if shapes or o['plan']:
        for label, e, end, m, ln, bd, tw in got:
            print('  %-*s %s' % (W, label, end) if e is None else line(label, '%s, %s' % (e[0], end), e[2], m, joint, W, V))
    print("the trunk's lean from the vertical (deg) at each tenth of the flight: the published clip, then the game minus that clip")
    print('  %-*s %-*s %6s   %s' % (W, '', V, '', 'flight', ' '.join('%5.1f' % x for x in TENTHS)))
    shown = None
    for label, e, end, m, ln, bd, tw in got:
        name = CLIP_OF.get(e[0].split(' - ')[0]) if e else None
        if name is None:
            print('  %-*s %s' % (W, label, end if e is None else '%s, %s: no clip to compare with' % (e[0], end))); continue
        ct, co, cfl = clip_frames(name); c = lean(ct, co, cfl)
        if name != shown:
            print('  %-*s %-*s %4.2f s   %s' % (W, 'the clip', V, name, cfl, ' '.join('%5d' % round(x) for x in c))); shown = name
        print('  %-*s %-*s %4.2f s   %s' % (W, label, V, '%s, %s' % (e[0], end), e[2], ' '.join('%+5d' % round(x) for x in ln - c)))
    if o['plan'] or 'shift' in keys or any(g[6] is not None and g[6][0][-1] >= 0.25 for g in got):
        print('the twist (turns) at each tenth of the flight; the fastest twisting (deg/s); when each half turn is round (s after the takeoff); the turns the game counts')
        print('  %-*s %-*s %6s   %s  %7s  %s' % (W, '', V, '', 'flight', ' '.join('%5.1f' % x for x in TENTHS), 'fastest', 'half turns round at'))
        row = lambda label, what, fl, tw, counted: '  %-*s %-*s %4.2f s   %s  %7d  %s%s' % (W, label, V, what, fl, ' '.join('%5.2f' % x for x in tw[0]), round(tw[2]),
                                                                                         ' '.join('%.2f' % x for x in tw[1]) or '-', counted)
        for c in TWISTS:
            if os.path.exists(os.path.join(paths.CLIPS, c + '.json')):
                ct, co, cfl = clip_frames(c); print(row('the film', c, cfl, twist(ct, co, cfl), ''))
        for label, e, end, m, ln, bd, tw in got:
            print('  %-*s %s' % (W, label, end) if e is None else row(label, '%s, %s' % (e[0], end), e[2], tw, '   (counts %.2f)' % abs(e[3])))
    want = None if o['body'] == 'all' else [x.strip() for x in o['body'].split(',')] if o['body'] else []
    if want is None or want:
        print('the body at each twentieth of the flight (knees, hips, arms, elbows in deg; spin in somersaults a second): the published clip, then the game minus that clip')
        print('  %-*s %-26s %-7s %s' % (W, '', '', '', ' '.join('%5.2f' % x for x in TWENTIETHS)))
        row = lambda k, v, d: ' '.join((('%+5.1f' if d else '%5.1f') % x) if k == 'spin' else (('%+5d' if d else '%5d') % round(x)) for x in v)
        asked = lambda label: want is None or any(label == w or label == 'held %.2f s' % float(w) for w in want if w == label or re.fullmatch(r'[\d.]+', w))
        shown = None
        for label, e, end, m, ln, bd, tw in got:
            name = CLIP_OF.get(e[0].split(' - ')[0]) if e else None
            if name is None or not asked(label):
                continue
            ct, co, cfl = clip_frames(name); c = body(ct, co, cfl)
            if name != shown:
                for i, k in enumerate(PARTS):
                    print('  %-*s %-26s %-7s %s' % (W, 'the clip' if i == 0 else '', name if i == 0 else '', k, row(k, c[k], False)))
                shown = name
            for i, k in enumerate(PARTS):
                print('  %-*s %-26s %-7s %s' % (W, label if i == 0 else '', ('%s, %s' % (e[0], end))[:26] if i == 0 else '', k, row(k, bd[k] - c[k], True)))
    if not o['keep']:
        shutil.rmtree(keep, ignore_errors=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
