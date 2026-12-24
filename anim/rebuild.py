#!/usr/bin/env python3
"""Rebuild every clip of this pipeline into out/ and compare each with the published clip of the same name:

    python3 rebuild.py            # all builders, in the order they need each other (about a minute)
    python3 rebuild.py --compare  # only compare what is in out/ already

A clip counts as the same when every number in it equals the published one. Building blocks that other clips are
made from (double_back_tuck, whip, whip_to_salto, round_off and the big skills' ways down) are read from the
published clips folder, not from out/, so one changed builder does not silently change the rest. The triple back
tuck is made from the clip as it was traced (clips/reference/triple_back_tuck_as_traced.json) by cowboy.py.

After the comparison every rebuilt clip is searched for one-frame jumps (tools/snapcheck.py --steps): a joint that
turns much further in one frame than in the frames around it. There should be none."""
import sys, os, json, subprocess
import numpy as np
from paths import ANIM, OUT, CLIPS

STEPS = [('whip.py', []), ('dbt.py', []), ('variants.py', []), ('build_all.py', []), ('build_all.py', ['--ends']), ('build_all.py', ['--as-filmed']),
         ('tuck.py', []), ('tuck.py', ['--ends']), ('dbt.py', ['--ends']), ('cowboy.py', []), ('parts.py', ['--out', OUT]), ('fall.py', [])]
# published name -> file in out/ (where they differ)
OUT_NAME = dict(whip='whip_v3', double_back_tuck='dbt_v3', back_layout='back_layout_v1', half_twist='half_twist_v1', full_twist='full_twist_v1',
                one_half_twist='one_half_twist_v1', double_full='double_full_v1', back_tuck='back_tuck_v1', back_pike='back_pike_v1')
CLIP_NAMES = ['whip', 'whip_from_round_off', 'whip_to_salto',
              'double_back_tuck', 'double_back_tuck_to_link', 'double_back_tuck_to_whip', 'double_back_tuck_short', 'double_back_tuck_over',
              'back_layout', 'back_layout_to_link', 'back_layout_to_whip', 'half_twist', 'full_twist', 'full_twist_to_link', 'full_twist_to_whip',
              'one_half_twist', 'double_full', 'double_full_to_link', 'double_full_to_whip',
              'back_tuck', 'back_tuck_to_link', 'back_tuck_to_whip', 'back_pike', 'back_pike_to_link', 'back_pike_to_whip',
              'triple_back_tuck', 'parts', 'twist_poses', 'fall_over',
              'reference/half_twist_as_filmed', 'reference/full_twist_as_filmed', 'reference/one_half_twist_as_filmed', 'reference/double_full_as_filmed']


def numbers(x, out, skip=('meta',)):
    if isinstance(x, dict):
        for k in sorted(x):
            if k not in skip: numbers(x[k], out, skip)
    elif isinstance(x, list):
        for v in x: numbers(v, out, skip)
    elif isinstance(x, (int, float)) and not isinstance(x, bool):
        out.append(float(x))
    return out


def compare():
    bad = 0
    for n in CLIP_NAMES:
        a, b = OUT + OUT_NAME.get(n, os.path.basename(n)) + '.json', CLIPS + n + '.json'
        if not os.path.exists(a) or not os.path.exists(b):
            print('%-38s MISSING %s' % (n, a if not os.path.exists(a) else b)); bad += 1; continue
        if open(a, 'rb').read() == open(b, 'rb').read():
            print('%-38s same file' % n); continue
        A, B = numbers(json.load(open(a)), []), numbers(json.load(open(b)), [])
        if len(A) != len(B):
            print('%-38s DIFFERENT: %d numbers, published %d' % (n, len(A), len(B))); bad += 1; continue
        d = float(np.abs(np.array(A) - np.array(B)).max())
        if d == 0:
            print('%-38s same numbers (the text differs: meta, or -0.0 against 0.0)' % n)
        else:
            print('%-38s DIFFERENT: largest difference %.1e' % (n, d)); bad += d > 1e-4
    a, b = OUT + 'exit_over__landing.clip', CLIPS + 'exit_over__landing.clip'       # the engine table of fall_over
    same = os.path.exists(a) and os.path.exists(b) and open(a, 'rb').read() == open(b, 'rb').read()
    how = 'same file' if same else 'MISSING' if not (os.path.exists(a) and os.path.exists(b)) else 'DIFFERENT'
    if how == 'DIFFERENT':                          # say by how much, as for the clips; any difference counts
        A, B = [[float(v) for l in open(p).read().split('\n')[2:] for v in l.split()] for p in (a, b)]
        how += ': largest difference %.1e' % float(np.abs(np.array(A) - np.array(B)).max()) if len(A) == len(B) else ': %d numbers, published %d' % (len(A), len(B))
    print('%-38s %s' % ('exit_over__landing.clip', how)); bad += not same
    return bad


if __name__ == '__main__':
    if '--compare' not in sys.argv:
        for script, args in STEPS:
            print('==', script, ' '.join(args), flush=True)
            r = subprocess.run([sys.executable, ANIM + script] + args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, cwd=ANIM)
            open(OUT + 'log_%s%s.txt' % (script[:-3], ''.join(a.replace('--', '_').replace('-', '_') for a in args if a.startswith('--') and a != '--out')), 'w').write(r.stdout)
            if r.returncode:
                print(r.stdout[-2000:]); sys.exit('%s failed' % script)
    bad = compare()
    sys.path.insert(0, ANIM + 'tools')
    from snapcheck import steps
    jumps = 0
    for n in CLIP_NAMES:
        a = OUT + OUT_NAME.get(n, os.path.basename(n)) + '.json'
        c = json.load(open(a)) if os.path.exists(a) else {}
        if isinstance(c.get('frames'), list) and c['frames'] and 'a' in c['frames'][0]:
            for seg, t, ang, nb in steps(c):
                print('%-38s JUMP: %s turns %.1f deg in one frame at %.3f s, %.1f in the frames around it' % (n, seg, ang, t, nb)); jumps += 1
    print('one-frame jumps in the rebuilt clips: %s' % (jumps or 'none'))
    sys.exit(1 if bad or jumps else 0)
