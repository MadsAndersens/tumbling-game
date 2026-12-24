#!/usr/bin/env python3
"""Plays every pair of skills in the engine with the second one picked early, at the last moment and just after
the feet land, and lists the hand-overs where a joint swings faster than the measured clips ever do:

    snapsweep.py HARNESS ENGINE_CODE_DIR [--prev a,b] [--next x,y] [--leads 0.3,0.1,0.06,0.02,-0.03,-0.06]
                 [--whips 3] [--before 0.15] [--after 0.20] [--default whip|stand] [--csv out.csv] [--jobs 4]
                 [--keep DIR]

HARNESS is the compiled tools/twist_hold_test.cpp, ENGINE_CODE_DIR the engine's code/ folder (the harness runs
there). Each run plays round_off, whips, PREV, NEXT, whip with NEXT picked LEAD seconds before PREV's touchdown
(negative: after it), every press graded Perfect, and looks at the joints from --before to --after around that
touchdown with tools/snapcheck.py. --default says what is planned until the pick comes: whip = a weak whip after
every element, set as that element begins, which is what the game does (he goes on by himself); stand = nothing,
so he comes in for a standing landing. The first lead is the reference (picked early, nothing to hurry). A hand-over
is listed when a joint passes snapcheck's limit and is also more than 1.5 times as fast as in the reference.
Exit code 1 when any hand-over is listed."""
import sys, os, json, subprocess, tempfile, shutil
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from snapcheck import peaks, GROUPS, LIMIT

PREV = ['whip', 'back_handspring', 'back_layout', 'full_twist', 'double_full', 'back_tuck', 'back_pike',
        'double_back_tuck', 'double_layout', 'full_in_layout', 'full_out_layout', 'full_full_layout', 'miller',
        'full_in_tuck', 'full_out_tuck', 'full_full_tuck', 'triple_back_tuck']
ENDS = ['half_twist', 'one_half_twist']      # he lands facing forward: the pass ends there
NEXT = PREV + ENDS


def run(job):
    harness, code, whips, a, b, lead, before, after, keep, default = job
    out = os.path.join(keep, '%s__%s__%+.2f.json' % (a, b, lead))
    tail = [] if b in ENDS else ['whip']
    env = dict(os.environ, PASS=' '.join(['round_off'] + ['whip'] * whips + [a, b] + tail), REC_FROM=str(whips),
               PICK_LEAD='0.3,' * whips + '%g,0.3' % lead, AUTO_WHIP='1' if default == 'whip' else '0')
    try:
        r = subprocess.run([harness, '0', '0', '1', 'whip', '-1', '1', out], cwd=code, env=env,
                           capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return a, b, lead, 'timeout', None
    txt = r.stdout + r.stderr
    ev = 'e%d' % (whips + 2)
    try:
        c = json.load(open(out))
    except Exception:
        return a, b, lead, 'no frames', None
    if 'refused' in txt:
        return a, b, lead, 'refused', None
    if ev not in c['events']:
        return a, b, lead, 'no hand-over', None
    return a, b, lead, 'ok', peaks(c, ev, before, after)


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__); return 2
    harness, code = os.path.abspath(args[0]), os.path.abspath(args[1])
    o = dict(prev=PREV, next=NEXT, leads=[0.3, 0.1, 0.06, 0.02, -0.03, -0.06], whips=3, before=0.15, after=0.20,
             csv=None, jobs=4, keep=None, default='whip')
    i = 2
    while i < len(args):
        k = args[i][2:]; v = args[i + 1]; i += 2
        o[k] = (v.split(',') if k in ('prev', 'next') else [float(x) for x in v.split(',')] if k == 'leads'
                else int(v) if k in ('whips', 'jobs') else float(v) if k in ('before', 'after') else v)
    keep = os.path.abspath(o['keep']) if o['keep'] else tempfile.mkdtemp(prefix='snapsweep_')
    os.makedirs(keep, exist_ok=True)
    jobs = [(harness, code, o['whips'], a, b, l, o['before'], o['after'], keep, o['default'])
            for a in o['prev'] for b in o['next'] for l in o['leads']]
    with Pool(o['jobs']) as pool:
        res = pool.map(run, jobs, chunksize=4)
    if not o['keep']:
        shutil.rmtree(keep, ignore_errors=True)
    tab = {(a, b, l): (st, p) for a, b, l, st, p in res}
    names = [n for n, _ in GROUPS]
    if o['csv']:
        with open(o['csv'], 'w') as f:
            f.write('prev,next,lead,status,' + ','.join(names) + '\n')
            for (a, b, l), (st, p) in tab.items():
                f.write('%s,%s,%g,%s,' % (a, b, l, st) + ','.join('%.0f' % p[n][0] if p else '' for n in names) + '\n')
    ref = o['leads'][0]
    listed = 0; played = 0; skipped = {}
    print('hand-overs with a joint over the limit and over 1.5 x the early pick (deg/s, then the early pick):')
    for a in o['prev']:
        for b in o['next']:
            st0, p0 = tab[(a, b, ref)]
            if st0 != 'ok':
                skipped[st0] = skipped.get(st0, 0) + 1; continue
            cells = []
            for l in o['leads'][1:]:
                st, p = tab[(a, b, l)]
                if st != 'ok':
                    skipped[st] = skipped.get(st, 0) + 1; continue
                played += 1
                over = [(p[n][0] / LIMIT[n], n) for n in names if p[n][0] > LIMIT[n] and p[n][0] > 1.5 * p0[n][0]]
                if over:
                    n = max(over)[1]
                    cells.append('%+.2f: %s %.0f (%.0f)' % (-l, n, p[n][0], p0[n][0]))
            if cells:
                listed += len(cells)
                print('  %-17s -> %-17s %s' % (a, b, '   '.join(cells)))
    print('%d of %d late picks listed; not played: %s' % (listed, played, skipped or 'none'))
    return 1 if listed else 0


if __name__ == '__main__':
    sys.exit(main())
