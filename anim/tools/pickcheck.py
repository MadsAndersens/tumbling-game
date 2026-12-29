#!/usr/bin/env python3
"""How a salto leaves the floor in the engine when it is picked early or late, next to its clip:

    pickcheck.py HARNESS ENGINE_CODE_DIR [--skills back_layout,full_twist,back_tuck,double_back_tuck]
                 [--leads 0.45,0.35,0.25,0.15,0.10,0.06,0.02] [--whips 5] [--before whip|back_handspring]
                 [--limit 18] [--legs 22] [--keep DIR] [--jobs 4]

HARNESS is the compiled tools/twist_hold_test.cpp, ENGINE_CODE_DIR the engine's code/ folder (the harness runs
there). Each run plays round_off, whips, the skill by the game's rule (a weak whip is planned after every element
until the pick comes; the whips are picked early, 0.3 s before their touchdown) with the skill picked LEAD seconds
before the feet come down for it, every press graded Perfect, and reads from the engine's frames (--before
back_handspring: the last of the whips is a back handspring, so the salto is picked out of a handspring, as in
Mads's videos):

  at the touchdown   shoulder, hip and knee angle: is he prepared for the salto, or still in the whip's snap-down?
                     and the lean of the legs (minus = feet ahead of the hips, the block)
  0.12 s later       the lean of the trunk as he leaves the floor (+ = back, toward the direction of travel), and
                     how far that is from the clip
  the flight         its time and the somersault in it

The first line of each skill is the clip itself. A run is marked '!' when, against the clip, the trunk leans more
than --limit degrees differently as he leaves the floor or the legs more than --legs degrees differently at the
touchdown; the exit code is 1 then.

What to expect (2026-12-23). Engine dc588b0: prepared at every pick time (shoulder 86 to 96, hip 45 to 52, knee 33
to 36; the clip 85, 53, 36), legs -16 to -28 at the touchdown against the clip's -35, trunk 3 to 8 degrees further
back than the clip for picks 0.35 s or more ahead and at the last moment, up to 17 for picks 0.25 to 0.10 s ahead:
no marks with the default limits. Engine dd5ae06 lost the preparation for picks in the last 0.15 s (shoulder 71,
hip 67, legs -4 to -10, trunk 16 to 25 further back; 16 of 28 marked): in the game the layout was then 20 degrees
ahead of the video through the first third of its flight, which is how it was found. The game's --seq test player
and a Perfect press are both such late picks. Engine 34e689f: as dc588b0 again, no marks.

Out of a handspring (--before back_handspring), engine 34e689f: the same pose at every pick time from 0.45 to
0.10 s (shoulder 116, hip 50, knee 12, legs -23; trunk 3 to 7 degrees further back than the clip) and flights as
out of a whip (layout 1.12 s; dc588b0 flew it 0.87 s). The pick 0.02 s before the feet is too late to prepare in a
handspring's short second flight: shoulder 99, hip 63, legs -12, trunk 10 to 15 further back, and the block catches
up on the floor (hips up to 1190 deg/s). It is marked for the legs: 4 of 28; dc588b0 had the same touchdown with
the legs at -14, just inside the limit.

--keep DIR keeps the frame dumps as <skill>_<lead>.json, ready for tools/clipsheet.py (--event feetDown --still)."""
import sys, os, re, json, subprocess, tempfile, shutil
from multiprocessing.pool import ThreadPool
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..'))
import paths
from videocheck import model_series
from tumble_body import S

RESULT = re.compile(r'RESULT (\S+): somersault ([-\d.]+), twist ([-\d.]+) turns, flight ([\d.]+) s, (\w+)')
JOINTS = (('shoulder', ('upperarm_l', 'upperarm_r')), ('hip', ('thigh_l', 'thigh_r')), ('knee', ('shank_l', 'shank_r')))


def measure(path):
    """Pose and lean at the first touchdown in the file, and the trunk's lean 0.12 s after it."""
    rows, ev = model_series(path); d = json.load(open(path))
    t = rows[:, 0]; i0 = int(np.argmin(abs(t - ev.get('feetDown', 0.0)))); i1 = int(np.argmin(abs(t - t[i0] - 0.12)))
    a = np.degrees(np.array(d['frames'][i0]['a']))
    out = {name: 0.5 * (a[S[l]][0] + a[S[r]][0]) for name, (l, r) in JOINTS}
    out.update(legs=np.degrees(rows[i0, 2]), trunk=np.degrees(rows[i1, 1]))
    return out


def run(job):
    harness, code, skill, lead, whips, keep, before = job
    out = os.path.join(keep, '%s_%.2f.json' % (skill, lead))
    env = dict(os.environ, PASS=' '.join(['round_off'] + ['whip'] * (whips - 1) + [before, skill]), ALL_PUNCH='1', AUTO_WHIP='1',
               PICK_LEAD='0.3,' * (whips - 1) + '%g' % lead, REC_FROM=str(whips + 1))
    try:
        r = subprocess.run([harness, '0', '0', '1', 'whip', '-1', '1', out], cwd=code, env=env, capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return skill, lead, 'timeout', None
    text = r.stdout + r.stderr; res = [m for m in RESULT.finditer(text) if m.group(1) == skill]
    if 'refused' in text or not res or not os.path.exists(out):
        return skill, lead, 'refused' if 'refused' in text else 'no result', None
    m = measure(out); m.update(som=float(res[-1].group(2)), flight=float(res[-1].group(4)), end=res[-1].group(5))
    return skill, lead, 'ok', m


def main():
    args = sys.argv[1:]
    if len(args) < 2 or args[0].startswith('--'):
        print(__doc__); return 2
    harness, code = os.path.abspath(args[0]), os.path.abspath(args[1])
    o = dict(skills='back_layout,full_twist,back_tuck,double_back_tuck', leads='0.45,0.35,0.25,0.15,0.10,0.06,0.02', whips=5, before='whip', limit=18.0, legs=22.0, keep=None, jobs=4)
    i = 2
    while i < len(args):
        k = args[i].lstrip('-')
        if k not in o or i + 1 >= len(args):
            print(__doc__); return 2
        o[k] = type(o[k])(args[i + 1]) if o[k] is not None else args[i + 1]; i += 2
    skills = o['skills'].split(','); leads = [float(x) for x in o['leads'].split(',')]
    keep = os.path.abspath(o['keep']) if o['keep'] else tempfile.mkdtemp(prefix='pickcheck_'); os.makedirs(keep, exist_ok=True)
    with ThreadPool(o['jobs']) as pool:
        got = {(s, l): (st, m) for s, l, st, m in pool.map(run, [(harness, code, s, l, o['whips'], keep, o['before']) for s in skills for l in leads])}
    bad = 0
    for s in skills:
        c = measure(os.path.join(paths.CLIPS, s + '.json'))
        print('%s, after %d whips' % (s, o['whips']) if o['before'] == 'whip' else '%s, after %d whips and a %s' % (s, o['whips'] - 1, o['before'].replace('_', ' ')))
        print('  %-26s %8s %5s %5s %6s   %-22s %7s %10s' % ('at the touchdown:', 'shoulder', 'hip', 'knee', 'legs', '0.12 s later: trunk', 'flight', 'somersault'))
        print('  %-26s %8.0f %5.0f %5.0f %6.0f   %5.0f' % ('the clip', c['shoulder'], c['hip'], c['knee'], c['legs'], c['trunk']))
        for l in leads:
            st, m = got[(s, l)]; name = 'picked %.2f s before' % l
            if st != 'ok':
                print('  %-26s %s' % (name, st)); bad += 1; continue
            off = m['trunk'] - c['trunk']; mark = '!' if abs(off) > o['limit'] or abs(m['legs'] - c['legs']) > o['legs'] else ' '; bad += mark == '!'
            print('  %-26s %8.0f %5.0f %5.0f %6.0f   %5.0f  (%+3.0f)%s        %7.3f %7.2f  %s' % (name, m['shoulder'], m['hip'], m['knee'], m['legs'], m['trunk'], off, mark, m['flight'], m['som'], m['end']))
    print('%d of %d runs marked (trunk more than %.0f degrees off the clip as he leaves the floor, legs more than %.0f at the touchdown, or not played)' % (bad, len(skills) * len(leads), o['limit'], o['legs']))
    if not o['keep']:
        shutil.rmtree(keep, ignore_errors=True)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
