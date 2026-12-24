#!/usr/bin/env python3
"""How far out to the side the arms are, measured in the replays filmed from the end of the track.

    python3 tools/armspread.py                  # each stretch by moment (touchdown, takeoff, tenths of the flight)
    python3 tools/armspread.py --frames         # every film frame
    python3 tools/armspread.py --only b,c1,dl   # some stretches (names in data/endon/segments.json)
    python3 tools/armspread.py --game GAME_ROOT # the same angle in a built game, next to the film's

The side-on films give the arm's swing in the plane of the somersault (fit.py `sho`) but not how far the arm is out
of that plane. The 2026 Worlds video has three slow-motion replays filmed along the track (12.0 s, 73.6 s, 112.0 s).
There the camera's line of sight is the direction of travel, so the picture's horizontal is the athlete's own
left-right axis during the whole somersault, whichever way up he is (as long as he does not twist). So

    sin(spread) = sideways distance of the wrist from the shoulder / length of the arm

where spread is the angle between the arm and the plane of the somersault: 0 = arm in that plane (swinging straight
forward, up or down), 90 = arm straight out to the side. It needs no knowledge of how far the body has turned.
The arm's length (shoulder to wrist) is taken as 0.33 of the standing height, and the standing height in pixels is
read in each contact while he stands upright (head top to ankle / 0.96) and interpolated between contacts, because
the camera zooms. Checked on one frame where both arms lie in the picture (replay b, frame 13): shoulder to
fingertips measures 123 px against 0.44 x height = 123 px.

Together with the side-on angle the arm's direction is complete: sideways sin(spread), and cos(spread) along the
direction the side-on film shows (`sho`). The side-on film sees the arm shortened to cos(spread) of its length.

What looks like a "T" from the end is not one: when the body is level and points at the camera, an arm that points
overhead and 45 degrees outwards draws a level line in the picture, exactly as an arm straight out to the side
would. Only its length tells them apart, which is what this tool measures.

Read so (2026-12-24, good to about 7 degrees; one arm is often 10 to 15 degrees wider than the other, so the
mean of both is the number to use):
  whips        about 0 in the first half of the contact (hands in front of the chest, inside the shoulders); 10 to
               25 at 80 % of the contact, the arms overhead; 17 to 35 as the feet leave; widest from 5 to 40 % of
               the flight: 27 (first athlete), 43 to 53 (second), 31 to 52 (third); 10 to 36 at 60 %, 6 to 25 at
               70 %, under 12 at 80 %; in front of the body again for the snap-down.
  whip after a full-full: 34 at 80 % of the contact, 47 at the takeoff, 67 for the first 0.05 s of flight, 53 to
               56 until 30 % of the flight. The only one that comes near a T.
  double layout: 21 at the takeoff, 40 at its widest 0.14 s later, 22 at 0.28 s, under 10 from a third of the
               flight to the landing (double_layout.py has this bump already, with 8 at the takeoff).
  tucked saltos: neither athlete in the replays swings the arms up: the third hangs them by the sides through the
               whole contact, the first holds the hands in front of the chest. The clip double_back_tuck is traced
               from another athlete (223.6 s, side-on) who does swing them overhead, so it matches its film.
  full-full    (he twists, so no spread by frame) arms up but bent on the floor, wrapped from 10 to 75 % of the
               flight, one arm out at 79 %, both 20 to 25 degrees out from 84 to 92 %, then he pikes into the
               landing with the arms in front.

--game plays round-off, six whips and a double layout (Up held, as realvsgame_all.py --fly finds it) in the built
game under GAME_ROOT (build/tumbling_game) and reads the same angle from the figure's joints (TUMBLE_POSE_DUMP): the
wrist's distance from the shoulder along the line through both shoulders, over the arm's length. It prints the
game's whips next to the film's five ordinary whips by moment, and the double layout next to the film's at the same
times after the takeoff (the arms act right after the takeoff; the game's last salto flies longer than the film's).

The tracks (data/endon/replay_*.json) are RTMPose points (scripts/track2.py); the tracker's points were checked on
enlarged frames and sit on shoulders, elbows and wrists except near the snap-down, where the arms are in front of
the body (score under 0.45: left out of the tables by moment, marked in the tables by frame). The frames
themselves are not in the repository."""
import sys, os, json, argparse
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ARM, UPPER, TRUNK = 0.33, 0.18, 0.288           # shoulder-wrist, shoulder-elbow, shoulder-hip as parts of the standing height
POINT = dict(SL=5, SR=6, EL=7, ER=8, WL=9, WR=10)
LOW = 0.45                                      # tracker score under which a frame's arms are not trusted


def frame_rows(seg, tracks, fixes):
    """One dict per film frame of the stretch: sideways offsets, spread of each arm and of both, tracker score."""
    tr = tracks[seg['track']]; fix = fixes.get(seg['track'], {})
    first = int(np.floor(seg['td'])) - 1; last = int(np.ceil(seg.get('td2', seg.get('last')))) + (1 if 'td2' in seg else 0)
    rows = []
    for n in range(first, last + 1):
        if str(n) not in tr:
            continue
        xy = np.array(tr[str(n)]['xy'], float); sc = np.array(tr[str(n)]['score'], float)
        for k, v in fix.get(str(n), {}).items():
            xy[POINT[k]] = v; sc[POINT[k]] = 1.0
        H = np.interp(n, [s[0] for s in seg['stature']], [s[1] for s in seg['stature']]); L = ARM * H
        SL, SR = xy[5], xy[6]; across = (SR - SL) / np.linalg.norm(SR - SL)       # the athlete's left-right axis in the picture
        r = dict(n=n, air=n > seg['to'], L=L, fixed=str(n) in fix,
                 trunk=np.linalg.norm(xy[[11, 12]].mean(0) - xy[[5, 6]].mean(0)) / (TRUNK * H))
        for side, S, E, W, sign in (('L', 5, 7, 9, -1.0), ('R', 6, 8, 10, 1.0)):
            r['w' + side] = sign * ((xy[W] - xy[S]) @ across)                     # wrist outside the shoulder, px
            r['e' + side] = sign * ((xy[E] - xy[S]) @ across)
            r['seen' + side] = (np.linalg.norm(xy[E] - xy[S]) + np.linalg.norm(xy[W] - xy[E])) / L
            r['sc' + side] = float(min(sc[5], sc[6], sc[E], sc[W]))
            r['b' + side] = float(np.degrees(np.arcsin(np.clip(r['w' + side] / L, -1, 1))))
            r['u' + side] = float(np.degrees(np.arcsin(np.clip(r['e' + side] / (UPPER * H), -1, 1))))
        r['both'] = float(np.degrees(np.arcsin(np.clip((r['wL'] + r['wR']) / 2 / L, -1, 1))))
        r['upper'] = float(np.degrees(np.arcsin(np.clip((r['eL'] + r['eR']) / 2 / (UPPER * H), -1, 1))))
        r['ok'] = min(r['scL'], r['scR']) >= LOW
        rows.append(r)
    return rows


def when(seg, n):
    """Where frame n lies: part of the contact (0 to 1) before the takeoff, part of the flight (0 to 1) after it."""
    if n <= seg['to']:
        return 'floor', (n - seg['td']) / (seg['to'] - seg['td'])
    end = seg.get('td2')
    if end and n > end:
        return 'floor', float('nan')                # the next contact
    return 'air', (n - seg['to']) / (end - seg['to']) if end else float('nan')


def print_frames(seg, rows):
    print('%s: %s. Touchdown at frame %.1f, takeoff %.1f%s' % (seg['name'], seg['what'], seg['td'], seg['to'],
                                                                 ', next touchdown %.1f' % seg['td2'] if 'td2' in seg else ''))
    print('  frame  where        | wrist outside shoulder px  L     R   arm px | spread deg  L     R  both | upper arm  L     R'
          ' | arm seen  L     R | trunk seen | score')
    for r in rows:
        ph, f = when(seg, r['n'])
        part = '%4.0f %%' % (100 * f) if f == f else '      '
        print('  %5d  %-5s %s  | %25.0f %5.0f %8.0f | %12.0f %5.0f %5.0f | %11.0f %5.0f | %10.2f %5.2f | %10.2f | %.1f %.1f%s%s' % (
            r['n'], ph, part, r['wL'], r['wR'], r['L'], r['bL'], r['bR'], r['both'], r['uL'], r['uR'], r['seenL'], r['seenR'],
            r['trunk'], r['scL'], r['scR'], '  hand read by eye' if r['fixed'] else '', '' if r['ok'] else '  tracker unsure'))
    print()


def at(rows, n, key):
    """The value at frame n (may be a fraction) from the trusted frames around it; None if the nearest is too far."""
    good = [r for r in rows if r['ok']]
    if not good or min(abs(r['n'] - n) for r in good) > 1.0:
        return None
    return float(np.interp(n, [r['n'] for r in good], [r[key] for r in good]))


def print_moments(seg, rows):
    kind = seg['kind']; td, to = seg['td'], seg['to']
    if kind == 'takeoff':
        moments = [('contact %3.0f %%' % (100 * p), td + p * (to - td)) for p in (0.25, 0.5, 0.75, 1.0) if td + p * (to - td) >= rows[0]['n']]
        moments += [('%+.0f frames after' % k, to + k) for k in (1, 2, 4, 6) if to + k <= rows[-1]['n']]
    else:
        end = seg['td2']
        moments = [('touchdown', td), ('contact  50 %', td + 0.5 * (to - td)), ('contact  80 %', td + 0.8 * (to - td)), ('takeoff', to)]
        parts = (0.05, 0.1, 0.15, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9) if kind == 'whip' else (0.03, 0.06, 0.1, 0.15, 0.2, 0.25, 0.3, 0.35, 0.4, 0.5, 0.6, 0.7, 0.8, 0.88)
        moments += [('flight  %3.0f %%' % (100 * p), to + p * (end - to)) for p in parts]
    print('%s: %s' % (seg['name'], seg['what']))
    head = '  moment          frame   spread deg  L     R  both   upper arm L   R'
    if kind == 'salto':
        head += '   s after takeoff'
    print(head)
    for label, n in moments:
        v = [at(rows, n, k) for k in ('bL', 'bR', 'both', 'uL', 'uR')]
        line = '  %-14s %6.1f' % (label, n)
        line += '   (arms in front of the body: the tracker is unsure)' if v[0] is None else '   %12.0f %5.0f %5.0f   %10.0f %3.0f' % tuple(v)
        if kind == 'salto' and n > to and v[0] is not None:
            line += '   %10.2f' % ((n - to) / (seg['td2'] - to) * seg['flight_s'])
        print(line)
    print()


def game_spread(P, t):
    """Spread of the left and right arm in the game's pose dump P (rows: t, then 16 segment origins) at time t."""
    i = int(np.clip(np.searchsorted(P[:, 0], t), 1, len(P) - 1)); w = (t - P[i - 1, 0]) / (P[i, 0] - P[i - 1, 0])
    o = (P[i - 1] * (1 - w) + P[i] * w)[1:].reshape(-1, 3)
    SL, EL, WL, SR, ER, WR = (o[k] for k in (4, 5, 6, 7, 8, 9))                 # tumble::Seg order: an arm's segments start at shoulder, elbow, wrist
    across = (SL - SR) / np.linalg.norm(SL - SR); out = []
    for S, E, W, sign in ((SL, EL, WL, 1.0), (SR, ER, WR, -1.0)):
        L = np.linalg.norm(E - S) + np.linalg.norm(W - E)
        out.append(float(np.degrees(np.arcsin(np.clip(sign * ((W - S) @ across) / L, -1, 1)))))
    return out


def whip_moments(td, to, td2):
    return [('touchdown', td), ('contact  50 %', td + 0.5 * (to - td)), ('contact  80 %', td + 0.8 * (to - td)), ('takeoff', to)] + \
           [('flight  %3.0f %%' % (100 * p), to + p * (td2 - to)) for p in (0.05, 0.1, 0.15, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9)]


def game_report(game_root, cfg, tracks, work, whips=6):
    """Plays the pass in the game and prints its arm spread next to the film's."""
    sys.path.insert(0, HERE)
    import realvsgame_all as R
    os.makedirs(work, exist_ok=True); shots = os.path.join(work, 'shots'); dump = os.path.join(work, 'pose.txt')
    skill = next(k for k in R.SKILLS if k['key'] == 'double_layout'); at = whips + 1
    seq, text, el = R.find_pass(skill, game_root, shots, 71, 'whip', True, whips)
    found = R.find_hold(skill, game_root, shots, 71, seq, el[at][1], at)
    if isinstance(found, str):
        sys.exit(found)
    hold, script = found[0], found[1]
    text = R.play(game_root, seq, shots, 71, ['--fps', '0', '--script', script], env={'TUMBLE_POSE_DUMP': dump})
    el = R.elements(text); P = np.loadtxt(dump)
    segs = {s['name']: s for s in cfg['segments']}; rows = {n: frame_rows(segs[n], tracks, cfg.get('fix', {})) for n in segs}
    film = ['a1', 'a2', 'b', 'c2', 'c3']; mine = list(range(3, whips + 1))      # the game's whips at a steady rhythm
    print('Whips, mean of both arms in degrees. Film: %s. Game: whips %d to %d of round-off, %d whips, %s.' % (
        ', '.join(film), mine[0], mine[-1], whips, el[at][0].lower()))
    print('  moment           ' + ''.join('%5s' % n for n in film) + '   film from-to    game (its whips differ by)')
    game_at = [whip_moments(el[k - 1][1] + el[k - 1][2], el[k][1], el[k][1] + el[k][2]) for k in mine]
    for j, (label, _) in enumerate(whip_moments(0, 1, 2)):
        f = []
        for n in film:
            sg = segs[n]; f.append(at_frame(rows[n], whip_moments(sg['td'], sg['to'], sg['td2'])[j][1]))
        g = [np.mean(game_spread(P, m[j][1])) for m in game_at]; have = [v for v in f if v is not None]
        print('  %-14s   ' % label + ''.join('%5s' % ('-' if v is None else '%.0f' % v) for v in f) +
              ('   %4.0f to %-4.0f' % (min(have), max(have)) if have else '   %12s' % '') + '   %5.0f   (%.0f)' % (np.mean(g), max(g) - min(g)))
    print()
    sg = segs['dl']; to = el[at][1]; fl = el[at][2]
    print('%s, mean of both arms in degrees, at the same times after the takeoff. Film: flight %.2f s. Game: %s, flight %.2f s, keys %s.' % (
        el[at][0], sg['flight_s'], el[at][0].lower(), fl, hold))
    print('  s after takeoff   film   game')
    for t in (-0.05, 0.0, 0.03, 0.06, 0.10, 0.14, 0.18, 0.22, 0.26, 0.30, 0.35, 0.40, 0.50, 0.60, 0.70, 0.80):
        n = sg['to'] + t / sg['flight_s'] * (sg['td2'] - sg['to']) if t >= 0 else sg['to'] + t / 0.12 * (sg['to'] - sg['td'])     # the film's contact taken as 0.12 s
        v = at_frame(rows['dl'], n)
        print('  %15.2f   %4s   %4.0f' % (t, '-' if v is None else '%.0f' % v, np.mean(game_spread(P, to + t))))
    print('  last tenth of the flight: game %.0f' % np.mean(game_spread(P, to + 0.95 * fl)))


def at_frame(rows, n):
    return at(rows, n, 'both')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--data', default=os.path.join(HERE, '..', 'data', 'endon'))
    ap.add_argument('--only', default=''); ap.add_argument('--frames', action='store_true')
    ap.add_argument('--game', help='root of a built game: print its arm spread next to the film')
    ap.add_argument('--work', default='/tmp/armspread'); ap.add_argument('--whips', type=int, default=6)
    a = ap.parse_args()
    cfg = json.load(open(os.path.join(a.data, 'segments.json')))
    tracks = {k: json.load(open(os.path.join(a.data, k + '.json'))) for k in cfg['tracks']}
    if a.game:
        return game_report(a.game, cfg, tracks, a.work, a.whips)
    names = [s for s in a.only.split(',') if s]
    for seg in cfg['segments']:
        if names and seg['name'] not in names:
            continue
        rows = frame_rows(seg, tracks, cfg.get('fix', {}))
        (print_frames if a.frames else print_moments)(seg, rows)


if __name__ == '__main__':
    main()
