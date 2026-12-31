"""Whip variants for the joins of a pass:
  whip_from_round_off  first whip: starts exactly in the round-off's last frame
  whip_to_salto        last whip: lands in the block position that the saltos start from (first frame of the
                       double back clip), feet further ahead and body straighter than whip to whip"""
import sys, json
import numpy as np
from paths import ANIM, DATA, OUT, CLIPS
sys.path.insert(0, ANIM + 'scripts')
from whip import *
from tumble_body import Body, quat_mat

CL = CLIPS


def com_vel(frames, i, dt, body):
    c = []
    for fr in frames[i - 2:i + 1]:
        R, o = body.fk(fr['p'], fr['q'], np.array(fr['a'])); c.append(body.com(R, o))
    return (3 * c[2] - 4 * c[1] + c[0]) / (2 * dt)


JOIN = 0.20

if __name__ == '__main__':
    fits = load_fits()
    body = Body()
    which = sys.argv[1:] or ['from_round_off', 'to_salto']
    if 'to_salto' in which:
        fr = json.load(open(CL + 'double_back_tuck.json'))['frames']
        d = fr[0]
        a3 = [np.array(fr[k]['a'], float) for k in range(3)]
        rate = (-3 * a3[0] + 4 * a3[1] - a3[2]) * 60.0          # joint speeds the block starts with (dt = 1/120)
        rate[[S['foot_l'], S['foot_r']]] = 0
        print('--- whip_to_salto')
        build(fits, end=dict(a=np.array(d['a']), pitch=quat_pitch(d['q']), rate=rate, join=JOIN), name='whip_to_salto', out=OUT + 'whip_to_salto.json', xmode='cubic',
              meta_extra=dict(variant='lands in the block position for a salto (first frame of double_back_tuck) with the joint speeds that clip starts with; the last %.2f s of the flight are blended, not measured' % JOIN))
    if 'from_round_off' in which:
        ro = json.load(open(CL + 'round_off.json'))
        fr = ro['frames'][-1]
        v = com_vel(ro['frames'], len(ro['frames']) - 1, ro['dt'], body)
        print('--- whip_from_round_off; round-off ends with COM velocity', np.round(v, 2))
        build(fits, start=dict(a=np.array(fr['a']), q=np.array(fr['q']), v=(v[0], v[2])), name='whip_from_round_off', out=OUT + 'whip_from_round_off.json', xmode='cubic', NC=11, N=63, fade=0.085, vx=6.08,
              meta_extra=dict(variant='starts in the last frame of round_off.json; the difference to the whip fades out during the contact (blended, not measured)'))
