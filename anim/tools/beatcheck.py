#!/usr/bin/env python3
"""Does the takeoff into the salto change smoothly with the moment Space is pressed?

    beatcheck.py GAME_ROOT [--whips 6] [--beats -0.30,-0.20,...] [--keys "left:0-0.70"] [--after "left:0-0.70"]
                 [--jobs 2] [--keep DIR]

GAME_ROOT is a built copy of the game (GAME_ROOT/build/tumbling_game, needs xvfb-run). The game's own test
player (--seq) picks every element 0.06 s before the feet land, so every scripted check takes off the same way.
A person presses Space around the engine's best beat (0.03 s before the feet land) and misses it by a few
hundredths either way, and the engine has three ways into the takeoff: picked early (it plans the rest of the
whip's flight toward the block), picked in the last moment before the feet land (he comes down as for the whip
and catches up on the floor), and picked on the floor. This tool plays round-off, whips by the test player and
then Space by script at each moment of --beats (seconds from where the game expects the last whip's feet to
land; negative = before), and prints per press, from what the engine says (TUMBLE_KIN_DEBUG, TUMBLE_PUNCH_LOG)
and from the game's pose dump (TUMBLE_POSE_DUMP, 120 a second):

  Space      the moment of the press, and the beat the game made of it
  lands      when the engine begins the contact, against the moment the game expected (s)
  contact    from there until he leaves the floor (s)
  gives      how far the track is pushed down under his feet (cm; the engine's lowest contact point)
  pelvis     its lowest height in the contact (m)
  hip, knee, shoulder, spine   the fastest each moves from 0.02 s before the contact to 0.03 s after it (deg/s)
  lean       the trunk's lean from the vertical as he leaves the floor (deg, + = over toward where he goes)
  flight, up, along, top       the flight (s), the speed up and along at the takeoff (m/s), the top of the
             centre of mass (m)
  skill      what the game names it; with --keys (as flycheck.py --plan: key:down-up in seconds after the
             takeoff) also the engine's word on the kick-out and how the pass went on

--after KEYS: the takeoff out of a salto instead of out of a whip. After the whips the test player takes off for a
salto, KEYS are held in it (left:0-0.70 is a double tuck; use --whips 3 or fewer, so that it is not the last
element), and Space by script comes at each moment around that salto's landing. A press the game does not turn
into a salto there (too late, or he is too far over his feet by then) is printed as what the game played instead
and is left out of the comparison.

Under the table: every pair of neighbouring presses no more than 0.02 s apart between which the contact changes
by more than 0.015 s and by more than one and a half times what the press moved (pressed on the floor the contact
grows steadily with the press, which is no jump), or the flight tops more than 3 cm higher for the later press
(from an early press to a late one the top only falls: early is steep and high, late is flat). A takeoff that
changes smoothly with the press has none; exit code 1 when there is one. The level comes from TUMBLE_LEVEL (the
game's default is Medium).

What to expect. Engine 0f36eef (game fcd5d45, Hard, six whips) had three jumps: pressed 0.045 s or more before
the expected landing the contact was 0.100 s and the track gave 15 cm, pressed 0.040 to 0.005 s before 0.076 s
and 6 cm with the flight 10 cm higher (3.74 m against 3.63), pressed on the landing 0.100 s again and 3.53 m.
Since engine 1ff57c7 (game 672d761) the contact is 0.100 s at every press from 0.30 s before to 0.04 s after
(0.120 s at 0.06 s after), the track gives 14 to 16 cm, and the top falls evenly: on Hard after six whips 3.88 m
at 0.30 s before, 3.65 at 0.06 s before, 3.60 on the landing, 3.18 at 0.04 s after. No pair is listed on Easy,
Medium or Hard, after three whips, or out of a double tuck (--whips 3 --after left:0-0.70; engine 0f36eef had
three there as well, with a contact of 0.060 s). Out of a double a press 0.06 s after the landing makes no salto."""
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

S = fc.S
ROW = re.compile(r'^\s+(\S[^\n]*?)\s+som ([-\d.]+) tw ([-\d.]+) peakCOM ([\d.]+) takeoff ([\d.]+) flight ([\d.]+) vz ([-\d.]+) vx ([-\d.]+)', re.M)
KINSTART = re.compile(r'^kinStart \S+(?: \(\S*\))? t=([\d.]+)')   # TUMBLE_KIN_DEBUG: the engine begins a contact (since engine ac275ac with the clip's name in brackets)
LOWEST = re.compile(r'lowest contact point ([-\d.]+) m')        # ... how far the track went down in it
LEFT = re.compile(r'^kin \S+ t=([\d.]+)')                       # ... and he leaves the floor
BEATS = [-0.30, -0.20, -0.15, -0.10, -0.08, -0.06, -0.05, -0.045, -0.04, -0.03, -0.02, -0.01, -0.005, 0.0, 0.005, 0.01, 0.02, 0.03, 0.04, 0.06]
JOINTS = ['hip', 'knee', 'shoulder', 'spine']
GOES_ON = ('Whip', 'Back handspring', 'Landing')                # what the game plays by itself when Space made no salto


def elements(text):
    """[(name, top of the centre of mass, takeoff time, flight, speed up, speed along)] of the pass the game printed."""
    return [(m.group(1).strip(), float(m.group(4)), float(m.group(5)), float(m.group(6)), float(m.group(7)), float(m.group(8))) for m in ROW.finditer(text)]


def contacts(text):
    """[(begins, track's lowest point in m or None, leaves)] of every contact the engine reports, in order."""
    out = []; begins = None; low = None
    for line in text.splitlines():
        m = KINSTART.match(line)
        if m and begins is None:                        # (picked on the floor the contact is begun a second time)
            begins = float(m.group(1))
        m = LOWEST.search(line)
        if m:
            low = float(m.group(1))
        m = LEFT.match(line)
        if m:
            if begins is not None:
                out.append((begins, low, float(m.group(1))))
            begins = None; low = None
    return out


def contact_of(text, takeoff):
    """The contact that ends with the takeoff at `takeoff`: (begins, lowest point), or None."""
    near = [c for c in contacts(text) if abs(c[2] - takeoff) < 0.003]
    return (near[-1][0], near[-1][1]) if near else None


def body(dump, begins, takeoff):
    """From a pose dump: the pelvis's lowest height in the contact, the fastest joints around it, the lean at the takeoff."""
    m = np.loadtxt(dump); t = m[:, 0]; o = m[:, 1:].reshape(len(m), 16, 3)
    on = (t >= begins) & (t <= takeoff); ms = fs.measures(o); inside = (t[1:-1] >= begins - 0.02) & (t[1:-1] <= takeoff + 0.03)
    fast = {j: float((np.abs(ms[j][2:] - ms[j][:-2]) / (t[2:] - t[:-2])[:, None])[inside].max()) for j in JOINTS}
    trunk = o[:, S['head']] - 0.5 * (o[:, S['thigh_l']] + o[:, S['thigh_r']])
    lean = np.degrees(np.arctan2(trunk[:, 0], trunk[:, 2]))[int(np.argmin(abs(t - takeoff)))]
    return dict(pelvis=float(o[on, S['pelvis'], 2].min()), lean=float(lean), **fast)


def run(job):
    root, seq, at, down, beat, before, keys, keep = job
    space = before + [(down + beat, 'space', 1), (down + beat + 0.05, 'space', 0)]
    script = lambda ev: ','.join('%.3f:%s:%d' % x for x in sorted(ev, key=lambda x: (x[0], x[2])))
    dump = os.path.join(keep, 'space_%+.3f.txt' % beat)
    text = fc.play(root, seq, script(space), None if keys else dump); el = elements(text)
    if len(el) <= at:
        return beat, None
    if keys:                                            # the takeoff's time is known now: the keys go by it
        tk = el[at][2]
        text = fc.play(root, seq, script(space + [(tk + 0.01 + a, k, 1) for k, a, b in keys] + [(tk + 0.01 + b, k, 0) for k, a, b in keys]), dump); el = elements(text)
        if len(el) <= at:
            return beat, None
    name, top, tk, flight, vz, vx = el[at]; c = contact_of(text, tk)
    if name.startswith(GOES_ON):
        return beat, name
    if c is None or not os.path.exists(dump):
        return beat, None
    picks = [float(m.group(2)) for m in fc.PICK.finditer(text) if int(m.group(1)) == at]
    end = re.search(r'Free play: *(.*)', text); kick = fc.KICK.findall(text)
    word = name + (' (%s s: %s)' % kick[-1] if keys and kick else '') + (', ' + end.group(1).strip() if keys and end else '')
    return beat, dict(body(dump, c[0], tk), lands=c[0] - down, contact=tk - c[0], gives=float('nan') if c[1] is None else -100 * c[1],
                      beat=picks[-1] if picks else float('nan'), word=word, flight=flight, vz=vz, vx=vx, top=top)


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith('--'):
        print(__doc__); return 2
    root = os.path.abspath(args[0]); o = dict(whips=6, beats='', keys='', after='', jobs=2, keep=None); i = 1
    while i < len(args):
        k = args[i].lstrip('-')
        if k not in o or i + 1 >= len(args):
            print(__doc__); return 2
        o[k] = type(o[k])(args[i + 1]) if o[k] is not None else args[i + 1]; i += 2
    beats = sorted(float(x) for x in o['beats'].split(',')) if o['beats'] else BEATS
    keys = fc.plan_of(o['keys']) if o['keys'] else []
    keep = os.path.abspath(o['keep']) if o['keep'] else tempfile.mkdtemp(prefix='beatcheck_'); os.makedirs(keep, exist_ok=True)
    after = fc.plan_of(o['after']) if o['after'] else []
    seq = ','.join(['whip'] * o['whips'] + ['salto'] * bool(after)); at = o['whips'] + 1 + bool(after); before = []; first = ''
    if after:                                           # the salto he takes off out of: its keys go by its own takeoff
        el = elements(fc.play(root, seq, ''))
        if len(el) < at or el[at - 1][0].startswith(GOES_ON):
            sys.exit('the game did not play round-off, %d whips, salto: %s' % (o['whips'], [e[0] for e in el]))
        before = [(el[at - 1][2] + 0.01 + a, k, 1) for k, a, b in after] + [(el[at - 1][2] + 0.01 + b, k, 0) for k, a, b in after]
    probe = fc.play(root, seq + ',salto', ','.join('%.3f:%s:%d' % x for x in sorted(before, key=lambda x: (x[0], x[2])))); el = elements(probe)
    picks = [(float(m.group(2)), float(m.group(3))) for m in fc.PICK.finditer(probe) if int(m.group(1)) == at]
    if len(el) <= at or not picks or contact_of(probe, el[at][2]) is None:
        sys.exit('the game did not play round-off, %d whips, %ssalto, or does not say when the salto was picked and when he lands (TUMBLE_PUNCH_LOG, TUMBLE_KIN_DEBUG): %s'
                 % (o['whips'], 'salto, ' * bool(after), [e[0] for e in el]))
    down = picks[-1][1] - picks[-1][0]                  # where the game expects the feet: the test player's press minus its beat
    if after:
        kick = fc.KICK.findall(probe); first = 'a %s by %s (%s), ' % (el[at - 1][0].lower(), o['after'], '%s s: %s' % kick[0] if kick else 'no word on the kick-out')
    print('round-off, %d whips, %sthen Space by script; level %s. The game expects the feet at %.3f s; the test player presses %+.3f s from there'
          % (o['whips'], first, os.environ.get('TUMBLE_LEVEL', 'as the game sets it'), down, picks[-1][0]))
    if keys:
        print('keys after the takeoff: %s' % o['keys'])
    with ThreadPoolExecutor(o['jobs']) as ex:
        got = list(ex.map(run, [(root, seq, at, down, b, before, keys, keep) for b in beats]))
    print('%7s %7s | %6s %7s %5s %6s | %5s %5s %8s %5s | %5s | %6s %5s %5s %5s | %s'
          % ('Space', 'beat', 'lands', 'contact', 'gives', 'pelvis', 'hip', 'knee', 'shoulder', 'spine', 'lean', 'flight', 'up', 'along', 'top', 'skill'))
    for b, r in got:
        if r is None:
            print('%+7.3f  not played' % b); continue
        if isinstance(r, str):
            print('%+7.3f  no salto: the game went on with a %s' % (b, r.lower())); continue
        print('%+7.3f %+7.3f | %+6.3f %7.3f %5.1f %6.3f | %5.0f %5.0f %8.0f %5.0f | %+5.0f | %6.2f %5.2f %5.2f %5.2f | %s'
              % (b, r['beat'], r['lands'], r['contact'], r['gives'], r['pelvis'], r['hip'], r['knee'], r['shoulder'], r['spine'], r['lean'], r['flight'], r['vz'], r['vx'], r['top'], r['word']))
    played = [(b, r) for b, r in got if isinstance(r, dict)]; near = [(x, y) for x, y in zip(played[:-1], played[1:]) if y[0] - x[0] <= 0.02 + 1e-9]; listed = []
    for (b0, r0), (b1, r1) in near:
        if abs(r1['contact'] - r0['contact']) > max(0.015, 1.5 * (b1 - b0)) or r1['top'] - r0['top'] > 0.03:
            listed.append('  Space %+.3f to %+.3f: contact %.3f to %.3f s, the track gives %.0f to %.0f cm, top %.2f to %.2f m, hips %.0f to %.0f deg/s'
                          % (b0, b1, r0['contact'], r1['contact'], r0['gives'], r1['gives'], r0['top'], r1['top'], r0['hip'], r1['hip']))
    print('%d of %d pairs of neighbouring presses with a jump (the contact by more than 0.015 s and faster than the press moved, or a higher top for the later press)%s'
          % (len(listed), len(near), ':' if listed else ''))
    for line in listed:
        print(line)
    return 1 if listed or any(r is None for b, r in got) else 0


if __name__ == '__main__':
    sys.exit(main())
