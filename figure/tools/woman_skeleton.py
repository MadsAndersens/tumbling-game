"""The woman's skeleton: the physics' own, with shorter arms and hands (they are only drawn shorter).

    woman_skeleton.py <skeleton.json> <out.json>

The share for the arms is kWomanArm in include/tumble_figure/bone_pose.hpp, which the game uses for the same bones.
"""
import json
import os
import re
import sys

import numpy as np

HAND = 0.95     # share of the hand's length [GUESS]


def main(src, out):
    header = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../include/tumble_figure/bone_pose.hpp')
    with open(header) as f:
        arm = float(re.search(r'kWomanArm = ([0-9.]+);', f.read())[1])
    with open(src) as f:
        d = json.load(f)
    seg = {s['name']: s for s in d['segments']}
    for side in 'lr':
        upper, fore, hand = (seg[n + '_' + side] for n in ('upperarm', 'forearm', 'hand'))
        shoulder = np.array(upper['origin'])
        for s in (fore, hand):
            s['origin'] = (shoulder + (np.array(s['origin']) - shoulder) * arm).tolist()
            s['jointPos'] = (np.array(s['jointPos']) * arm).tolist()
        for s, k in ((upper, arm), (fore, arm), (hand, HAND)):
            for key in ('distal', 'com'):
                s[key] = (np.array(s[key]) * k).tolist()
    with open(out, 'w') as f:
        json.dump(d, f)


if __name__ == '__main__':
    main(*sys.argv[1:3])
