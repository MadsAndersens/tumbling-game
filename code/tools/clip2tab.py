#!/usr/bin/env python3
"""Convert a skill clip to the engine's clip table (tumble-clip/1).

Accepts
  * clip JSON from the video pipeline: dt, events {feetDown, takeoff, land,
    [handsDown, handsOff]} (s), frames [{p, q, a[16][3]}] (a = tumble::Pose
    {flex, abd, rot} rad in Seg order);
  * pose-tool edits (format tumble-pose-edit/1): phases [{kind, duration,
    angles[S][48]}].
Output: text, one phase per block (v2 lines start with the root:
pelvis origin xyz, quaternion wxyz):
  tumble-clip/2 <skill>
  phase <feet|hands|air> <duration s> <samples>
  <48 numbers> x samples
usage: clip2tab.py in.json out.clip [--samples 33]
"""
import json, sys

def resample(rows, n):
    if len(rows) == 1: return [rows[0]] * n
    out = []
    for i in range(n):
        x = i * (len(rows) - 1) / (n - 1); j = min(int(x), len(rows) - 2); f = x - j
        out.append([a * (1 - f) + b * f for a, b in zip(rows[j], rows[j + 1])])
    return out

def main():
    src, dst = sys.argv[1], sys.argv[2]
    n = int(sys.argv[sys.argv.index('--samples') + 1]) if '--samples' in sys.argv else 33
    d = json.load(open(src))
    skill = d.get('clip') or d.get('skill') or 'unknown'
    phases = []
    if d.get('format', '').startswith('tumble-pose-edit'):
        for p in d['phases']:
            rows = p['angles']
            if 'pelvis' in p and 'pelvisQuat' in p:   # root: p xyz + q wxyz
                rows = [list(a) + list(b) + list(r) for a, b, r in zip(p['pelvis'], p['pelvisQuat'], p['angles'])]
            phases.append((p['kind'], p['duration'], resample(rows, n)))
    else:
        dt = d['dt']; ev = d['events']; fr = d['frames']
        flat = [list(f['p']) + list(f['q']) + [v for j in f['a'] for v in j] for f in fr]
        cuts = [('feet', ev.get('feetDown', 0.0), ev['takeoff'])]
        if 'handsDown' in ev:
            cuts += [('air', ev['takeoff'], ev['handsDown']), ('hands', ev['handsDown'], ev['handsOff']),
                     ('air', ev['handsOff'], ev['land'])]
        else:
            cuts += [('air', ev['takeoff'], ev['land'])]
        for kind, a, b in cuts:
            i0, i1 = int(round(a / dt)), int(round(b / dt))
            i1 = min(i1, len(flat) - 1)
            phases.append((kind, b - a, resample(flat[i0:i1 + 1], n)))
    v2 = all(len(r) == 55 for _, _, rows in phases for r in rows)
    with open(dst, 'w') as f:
        f.write('tumble-clip/%d %s\n' % (2 if v2 else 1, skill))
        for kind, dur, rows in phases:
            f.write('phase %s %.5f %d\n' % (kind, dur, len(rows)))
            for r in rows: f.write(' '.join('%.6f' % v for v in r) + '\n')

main()
