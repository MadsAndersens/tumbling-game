"""Landing (and takeoff) geometry of clips: how far the balls of the feet are ahead of the centre of mass at an
event, the lean of the hip-shoulder line, hip / knee / ankle angles.

    python3 landcheck.py a.json [b.json ...] [--event land]

Physics only sticks the last skill when the balls of the feet touch down about 0.40 m ahead of the centre of mass."""
import sys, json
import numpy as np
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from tumble_body import Body, S

D2R = np.pi / 180


def row(path, event='land', body=None):
    b = body or Body()
    d = json.load(open(path))
    t = d['events'].get(event)
    if t is None:
        return None
    i = min(int(round(t / d['dt'])), len(d['frames']) - 1)
    f = d['frames'][i]
    a = np.array(f['a'], float)
    R, o = b.fk(np.array(f['p'], float), np.array(f['q'], float), a)
    com = b.com(R, o)
    ball = .5 * (b.contact(R, o, 'ball_l') + b.contact(R, o, 'ball_r'))
    heel = .5 * (b.contact(R, o, 'heel_l') + b.contact(R, o, 'heel_r'))
    hip = .5 * (o[S['thigh_l']] + o[S['thigh_r']]); sh = .5 * (o[S['upperarm_l']] + o[S['upperarm_r']])
    v = sh - hip
    chord = np.arctan2(-v[0], v[2]) / D2R            # lean of the hip-shoulder line, + = top toward -x (forward for a backward lander)
    g = lambda s: .5 * (a[S[s + '_l'], 0] + a[S[s + '_r'], 0]) / D2R
    low = min(b.contact(R, o, n)[2] for n in ('heel_l', 'heel_r', 'ball_l', 'ball_r')) - f.get('floor', 0.)
    return dict(name=d.get('name', path), frame=i, feet_ahead=float(ball[0] - com[0]), heel_ahead=float(heel[0] - com[0]), com_z=float(com[2] - f.get('floor', 0.)),
                chord=float(chord), hip=g('thigh'), knee=g('shank'), ankle=g('foot'), arm=g('upperarm'), low=float(low), tw=f.get('tw', 0.))


if __name__ == '__main__':
    a = sys.argv[1:]
    ev = 'land'
    if '--event' in a:
        i = a.index('--event'); ev = a[i + 1]; del a[i:i + 2]
    b = Body()
    print('%-28s %5s %7s %7s %6s %7s %5s %5s %6s %5s %6s' % ('clip @ ' + ev, 'frame', 'ball-c', 'heel-c', 'com z', 'chord', 'hip', 'knee', 'ankle', 'arm', 'low'))
    for p in a:
        r = row(p, ev, b)
        if r is None:
            print('%-28s no event' % p.split('/')[-1]); continue
        print('%-28s %5d %7.3f %7.3f %6.3f %7.1f %5.0f %5.0f %6.0f %5.0f %6.3f' % (p.split('/')[-1][:-5], r['frame'], r['feet_ahead'], r['heel_ahead'], r['com_z'], r['chord'], r['hip'], r['knee'], r['ankle'], r['arm'], r['low']))
