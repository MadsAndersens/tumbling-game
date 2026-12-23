#!/usr/bin/env python3
"""Add a skill clip (video or round-off thread, clips/<skill>.json) to motions.json as another starting motion.

usage: import_clip.py <clip.json> <web/motions.json> "<version label>" [<name> "<title>" <skill it goes before, or - for last>]   (the last three: a new skill)
Existing versions stay in the file, because saved edits belong to one exact motion (its id).
"""
import hashlib, json, sys

src, dst, label, *new = sys.argv[1:]
d = json.load(open(src))
name, ev, fr, dt = new[0] if new else d.get('skill', d['name']), d['events'], d['frames'], d['dt']
motions = json.load(open(dst))
title = new[1] if new else next(m['title'] for m in motions if m['name'] == name)

if name == 'round_off':   # from the last right-foot running step to both feet landing
    start, end = ev['rightFootDown'], fr[-1]['t']   # the last frame, one after feetDown, is the first whip's first pose
    limbs = {'foot_r': [('rightFootDown', 'rightFootOff'), ('backFootDown', 'backFootOff')], 'foot_l': [('frontFootDown', 'frontFootOff')],
             'hand_l': [('firstHand', 'firstHandOff')], 'hand_r': [('secondHand', 'handsOff')]}
    cuts = [('rightFootDown', 'feet'), ('rightFootOff', 'air'), ('backFootDown', 'feet'), ('frontFootOff', 'air'), ('firstHand', 'hands'), ('handsOff', 'air')]
    marks = [('rightFootDown', 'Last step'), ('rightFootOff', 'Hurdle push'), (('rightFootOff', 'backFootDown'), 'Hurdle'), ('backFootDown', 'Back foot down'),
             ('frontFootDown', 'Front foot down'), (('frontFootDown', 'frontFootOff'), 'Lunge'), ('frontFootOff', 'Front foot off'), ('firstHand', 'First hand'), ('secondHand', 'Second hand'),
             ('firstHandOff', 'First hand off'), ('handsOff', 'Hands off'), (('handsOff', 'feetDown'), 'Snap-down'), ('feetDown', 'Landing')]
else:
    start, end = ev['feetDown'], ev.get('stand', ev.get('end', ev['land']))
    limbs = {'foot_l': [('feetDown', 'takeoff')], 'foot_r': [('feetDown', 'takeoff')], 'hand_l': [], 'hand_r': []}
    cuts, marks = [('feetDown', 'feet'), ('takeoff', 'air')], None
    if 'handsDown' in ev:
        limbs['hand_l'] = limbs['hand_r'] = [('handsDown', 'handsOff')]
        cuts += [('handsDown', 'hands'), ('handsOff', 'air')]

i0 = min(range(len(fr)), key=lambda i: abs(fr[i]['t'] - start))
i1 = min(range(len(fr)), key=lambda i: abs(fr[i]['t'] - end))
at = lambda t: max(0, min(i1 - i0, round((t - fr[i0]['t']) / dt)))
sel = fr[i0:i1 + 1]
land = i1 - i0 if name == 'round_off' else at(ev['land'])
lim = {k: [[at(ev[a]), at(ev[b])] for a, b in limbs[k]] for k in ('hand_l', 'hand_r', 'foot_l', 'foot_r')}
for k in ('foot_l', 'foot_r'):
    lim[k].append([land, i1 - i0])
b = [at(ev[c]) for c, _ in cuts] + [land]
rec = dict(name=name, title=title, version=label, source=d.get('meta', {}).get('source', d.get('about', src)), t0=fr[i0]['t'], events=ev,
           t=[round(f['t'] - fr[i0]['t'], 5) for f in sel], p=[f['p'] for f in sel], q=[f['q'] for f in sel],
           a=[[v for j in f['a'] for v in j] for f in sel],
           phases=[[b[i], b[i + 1], k] for i, (_, k) in enumerate(cuts)] + [[land, i1 - i0, 'feet']], limbs=lim)
if any(f.get('floor') for f in sel):   # height of the track under the feet: it gives way
    rec['floor'] = [round(f['floor'], 4) for f in sel]
if marks:
    rec['moments'] = [dict(i=at(ev[m]) if isinstance(m, str) else round((at(ev[m[0]]) + at(ev[m[1]])) / 2), label=l) for m, l in marks]
    rec['moments'][-1]['i'] = land
rec['id'] = hashlib.sha1(json.dumps([rec['t'], rec['p'], rec['q'], rec['a']]).encode()).hexdigest()[:10]
for m in motions:
    if m['name'] == name and m['id'] != rec['id'] and 'real' in m:
        rec['real'] = m['real']
if any(m['id'] == rec['id'] for m in motions):
    sys.exit(f'{name} {rec["id"]} is already there')
motions.insert(next((i for i, m in enumerate(motions) if m['name'] == (new[2] if new else name)), len(motions)), rec)     # newest version first
with open(dst, 'w') as f:
    f.write('[\n' + ',\n'.join(json.dumps(r, separators=(',', ':')) for r in motions) + '\n]\n')
print(name, rec['id'], len(sel), 'frames', rec['phases'], rec['limbs'])
