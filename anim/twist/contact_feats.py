import sys, json, numpy as np
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from skill import load_features, W
from fit import D2R
from summary import EV
from measure import PASSES
RNG = dict(layout=(80, 122), half=(57, 98), full=(240, 284), one_half=(408, 453), double=(570, 616))
def feats(name):
    clip, sf, tr = PASSES[name]; a, b = RNG[name]
    times = np.arange(700) / 25.0
    F, yaw = load_features(clip, range(a, b + 1), [W + sf], W + tr, times, mirror=True, yaw_deg=15.0)
    t0 = EV[name][0]
    for f in F: f['tr'] = f['t'] - t0; f['pass'] = name
    return F
if __name__ == '__main__':
    for name in sys.argv[1:] or RNG:
        F = feats(name)
        print('---', name, '(time relative to takeoff; deg)')
        print('   n    tr  src | trunk  hipT knee  sho  elb headT | pelT abdT thxT |  ank')
        for f in F:
            if -0.2 <= f['tr'] <= 0.26:
                print('%4d %5.2f  %s | %5.0f %5.0f %4.0f %4.0f %4.0f %5.0f | %4.0f %4.0f %4.0f | %4.0f' % (f['n'], f['tr'], f['src'], np.degrees(f['trunk']), np.degrees(f['hipT']), np.degrees(f['knee']), np.degrees(f['sho']), np.degrees(f['elb']), np.degrees(f['headT']),
                      np.degrees(f.get('pelT', np.nan)), np.degrees(f.get('abdT', np.nan)), np.degrees(f.get('thxT', np.nan)), np.degrees(f['ank'])))
