#!/usr/bin/env python3
"""Engine clip table (tumble-clip/2, code/clips/*.clip) -> clip JSON for the renderers and builders:
    tab2json.py in.clip out.json
All phases are joined into one frame list at the phase's own sample spacing; events: feetDown 0 and one
'<kind><n>' per phase start, 'end' at the last frame."""
import sys, json


def read(path):
    lines = open(path).read().split('\n')
    name = lines[0].split()[1]
    phases, i = [], 1
    while i < len(lines) and lines[i].startswith('phase'):
        _, kind, dur, n = lines[i].split()
        rows = [[float(v) for v in lines[i + 1 + k].split()] for k in range(int(n))]
        phases.append((kind, float(dur), rows)); i += 1 + int(n)
    return name, phases


def to_json(path):
    name, phases = read(path)
    frames, events, t0 = [], dict(feetDown=0.0), 0.0
    for k, (kind, dur, rows) in enumerate(phases):
        events['%s%d' % (kind, k)] = round(t0, 5)
        for j, r in enumerate(rows[:-1] if k + 1 < len(phases) else rows):
            assert len(r) == 55, 'tumble-clip/2 rows have 55 numbers (root + 48 angles)'
            frames.append(dict(t=round(t0 + dur * j / (len(rows) - 1), 5), p=r[0:3], q=r[3:7],
                               a=[r[7 + 3 * s:10 + 3 * s] for s in range(16)], floor=0.0))
        t0 += dur
    events['end'] = round(t0, 5)
    dt = phases[0][1] / (len(phases[0][2]) - 1)
    return dict(format='tumble-skill-clip/1', clip=name, dt=dt, events=events, meta=dict(source='converted from ' + path.split('/')[-1]), frames=frames)


if __name__ == '__main__':
    json.dump(to_json(sys.argv[1]), open(sys.argv[2], 'w'))
