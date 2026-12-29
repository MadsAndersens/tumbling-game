"""Build the straight single saltos: python3 build_all.py [names] [--ends | --as-filmed]
Without an option: the standing versions out/<clip>_v1.json. With --ends: the exits out/<clip>_to_link.json and
out/<clip>_to_whip.json for the layout, the full twist and the double full (a half twist ends the pass). With
--as-filmed: the four twists with the landing the athlete showed in the video (soft mat, nearly upright), as
out/<clip>_as_filmed.json; the review films compare these with the real frames (clips/reference/)."""
import sys
from salto import build, NAMES, OUT
SET = dict(layout=dict(sym_arms=True), half=dict(), full=dict(), one_half=dict(land_pitch=10.0), double=dict())
# standing versions only: the full and the double full come down like the plain layout (built first)
STAND = dict(full=dict(land_like=OUT + 'back_layout_v1.json'), double=dict(land_like=OUT + 'back_layout_v1.json'),
             half=dict(feet_ahead=0.40), one_half=dict(feet_ahead=0.40))        # these two land facing forward: their own pose, the layout's reach
COMMON = dict(vx=2.7, roll=(0.5, 38.), to_shift=0.008)
EXITS = ('layout', 'full', 'double')
if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if '--ends' in sys.argv:
        for name in args or EXITS:
            kw = dict(COMMON, **SET[name])
            L0 = build(name, verbose=False, **kw)[4]['L']            # the standing version's angular momentum
            for end in ('link', 'whip'):
                nm = '%s_to_%s' % (NAMES[name], end)
                sp = 1.0
                for _ in range(5):                                   # the flight time that needs the same angular momentum
                    L = build(name, verbose=False, end=end, speed=sp, **kw)[4]['L']
                    if abs(L / L0 - 1) < 0.004: break
                    sp *= L / L0
                print('%s: flight %.3f of the measured time, angular momentum %.1f (standing %.1f)' % (nm, sp, L, L0))
                build(name, out=OUT + '%s.json' % nm, clipname=nm, end=end, speed=sp, **kw)
    elif '--as-filmed' in sys.argv:
        for name in args or list(STAND):
            build(name, out=OUT + '%s_as_filmed.json' % NAMES[name], clipname=NAMES[name], **dict(COMMON, **SET[name]))
    else:
        for name in args or list(SET):
            build(name, out=OUT + '%s_v1.json' % NAMES[name], clipname=NAMES[name], **dict(COMMON, **SET[name], **STAND.get(name, {})))
