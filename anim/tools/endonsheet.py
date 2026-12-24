#!/usr/bin/env python3
"""The game filmed from the end of the track next to the replays filmed from there: do the arms go out to the side?

    python3 tools/endonsheet.py GAME_ROOT OUT_DIR --frames ROOT [--tag COMMIT] [--whips 6] [--work DIR]

GAME_ROOT is a built game (build/tumbling_game). ROOT holds the replay pictures, ROOT/<track>/f_%03d.png for the
tracks of data/endon/segments.json (they are not in the repository; that file says how to cut them from the
video). Writes two sheets into OUT_DIR:

    end_on_whip_<tag>.jpg            a whip of the second and of the third athlete, and the game's fifth whip
    end_on_double_layout_<tag>.jpg   the third athlete's double layout and the game's

Each column is one moment: the same part of the contact and of the flight for the whips, the same time after the
takeoff for the double layout. Under every picture stands the arm spread measured there (tools/armspread.py: the
angle between the arm and the plane of the somersault, mean of both arms; the game's from its own joints).

The game is filmed by a camera of its own (--cam-file) that stays 12 m ahead of him on the track's line, a little
above him, and looks back along the track, as the broadcast's camera at the end of the track does: he is seen from
behind while he stands and from the front while he is upside down. He is kept in the middle at one scale, and the
film's pictures are cut to the same scale around the middle of the trunk."""
import sys, os, json, argparse, shutil
import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import armspread as A
import realvsgame_all as R
from realvsgame import font, real_crop, game_count

CELL, SHOT = 198, 480
AHEAD, ABOVE, PICTURE = 12.0, 1.25, 2.52          # the game's camera: metres ahead of him, above him, and of picture height at his distance
FOV = 2 * np.arctan(PICTURE / 2 / np.hypot(AHEAD, ABOVE))


def film_cell(root, seg, track, n, rows):
    """The film's picture at frame n (rounded), cut around the middle of the trunk at the game's scale."""
    k = int(round(n)); k = min(max(k, min(int(x) for x in track)), max(int(x) for x in track))
    xy = np.array(track[str(k)]['xy'], float); H = np.interp(k, [s[0] for s in seg['stature']], [s[1] for s in seg['stature']])
    centre = xy[[5, 6, 11, 12]].mean(0); half = int(round(H * PICTURE / 1.68 / 2))     # the game's figure is 1.68 m tall
    return real_crop(os.path.join(root, seg['track']), k, centre, half, CELL), A.at(rows, n, 'both')


def camera_file(game_root, seq, script, shots, path):
    """A camera path that looks back along the track at his centre of mass from 12 m ahead of him."""
    track = path + '.track'
    R.play(game_root, seq, shots, 73, ['--fps', '0', '--track-file', track] + (['--script', script] if script else []))
    if not os.path.exists(track) or os.path.getsize(track) == 0:
        sys.exit('this build of the game has no --track-file: it cannot be filmed with a camera of our own')
    with open(path, 'w') as f:
        for t, x, y, z in np.loadtxt(track):
            f.write('%.3f %.4f 0 %.4f %.4f 0 %.4f %.4f\n' % (t, x + AHEAD, z + ABOVE, x, z, FOV))


def game_pictures(game_root, seq, script, shots, cam, t0, t1):
    shutil.rmtree(shots, ignore_errors=True)
    text = R.play(game_root, seq, shots, 75, ['--fps', '50', '--from', '%.2f' % t0, '--to', '%.2f' % t1, '--size', '%dx%d' % (SHOT, SHOT), '--cam', '0', '--no-hud',
                                              '--cam-file', cam] + (['--script', script] if script else []))
    if game_count(shots) < 5:
        sys.exit('the game wrote no pictures into %s:\n%s' % (shots, text[-600:]))


def game_cell(shots, t0, t):
    k = max(0, min(game_count(shots) - 1, int(round((t - t0) * 50))))
    return Image.open(os.path.join(shots, 'frame_%04d.png' % k)).convert('RGB').resize((CELL, CELL), Image.LANCZOS)


def sheet(title, labels, rows, out, note):
    """rows: [(name, [(picture, spread or None)])]; one column per label."""
    band, name_h, foot = 34, 22, 30; cols = len(labels); fb, fs, fn = font(20, True), font(15), font(16)
    S = Image.new('RGB', (cols * CELL, band + len(rows) * (CELL + name_h) + foot), (18, 18, 22)); d = ImageDraw.Draw(S)
    d.text((8, 6), title, font=fb, fill=(255, 255, 255))
    for r, (name, cells) in enumerate(rows):
        y = band + r * (CELL + name_h)
        d.text((8, y + 2), name, font=fn, fill=(200, 220, 255))
        for c, (pic, spread) in enumerate(cells):
            S.paste(pic, (c * CELL, y + name_h))
            d.text((c * CELL + 4, y + name_h + 2), labels[c], font=fs, fill=(255, 255, 0), stroke_width=2, stroke_fill=(0, 0, 0))
            if spread is not None:
                d.text((c * CELL + 4, y + name_h + CELL - 22), 'arms %.0f deg out' % spread, font=fs, fill=(140, 255, 140), stroke_width=2, stroke_fill=(0, 0, 0))
    d.text((8, band + len(rows) * (CELL + name_h) + 6), note, font=fs, fill=(210, 210, 210))
    S.save(out, quality=90); print(out, S.size)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('game_root'); ap.add_argument('out_dir'); ap.add_argument('--frames', required=True)
    ap.add_argument('--tag', default='game'); ap.add_argument('--whips', type=int, default=6); ap.add_argument('--work', default='/tmp/endonsheet')
    ap.add_argument('--data', default=os.path.join(HERE, '..', 'data', 'endon'))
    a = ap.parse_args()
    cfg = json.load(open(os.path.join(a.data, 'segments.json'))); tracks = {k: json.load(open(os.path.join(a.data, k + '.json'))) for k in cfg['tracks']}
    segs = {s['name']: s for s in cfg['segments']}; rows = {n: A.frame_rows(segs[n], tracks, cfg.get('fix', {})) for n in ('b', 'c2', 'dl')}
    os.makedirs(a.work, exist_ok=True); os.makedirs(a.out_dir, exist_ok=True); shots = os.path.join(a.work, 'shots'); dump = os.path.join(a.work, 'pose.txt')
    skill = next(k for k in R.SKILLS if k['key'] == 'double_layout'); at = a.whips + 1
    seq, text, el = R.find_pass(skill, a.game_root, shots, 71, 'whip', True, a.whips)
    found = R.find_hold(skill, a.game_root, shots, 71, seq, el[at][1], at)
    if isinstance(found, str):
        sys.exit(found)
    script = found[1]
    el = R.elements(R.play(a.game_root, seq, shots, 71, ['--fps', '0', '--script', script], env={'TUMBLE_POSE_DUMP': dump})); P = np.loadtxt(dump)
    cam = os.path.join(a.work, 'cam.txt'); camera_file(a.game_root, seq, script, shots, cam)
    note = 'Numbers: how far the arms are out of the plane of the somersault (0 = straight up or forward, 90 = straight out to the side), mean of both arms.'

    # the whip: the same parts of the contact and of the flight
    k = a.whips - 1; g = A.whip_moments(el[k - 1][1] + el[k - 1][2], el[k][1], el[k][1] + el[k][2]); pick = [2, 3, 4, 5, 7, 8, 9, 10, 11, 12]
    t0 = g[0][1] - 0.06; game_pictures(a.game_root, seq, script, shots, cam, t0, g[-1][1] + 0.1)
    labels = [g[j][0].replace('  ', ' ') for j in pick]; out_rows = []
    for name, what in (('b', 'Film: second athlete'), ('c2', 'Film: third athlete')):
        sg = segs[name]; m = A.whip_moments(sg['td'], sg['to'], sg['td2'])
        out_rows.append((what, [film_cell(a.frames, sg, tracks[sg['track']], m[j][1], rows[name]) for j in pick]))
    out_rows.append(('The game %s' % a.tag, [(game_cell(shots, t0, g[j][1]), float(np.mean(A.game_spread(P, g[j][1])))) for j in pick]))
    sheet('A whip seen from the end of the track: two replays of the 2026 Worlds final and the game, at the same parts of the contact and of the flight',
          labels, out_rows, os.path.join(a.out_dir, 'end_on_whip_%s.jpg' % a.tag), note)

    # the double layout: the same times after the takeoff
    sg = segs['dl']; to, fl = el[at][1], el[at][2]; times = (-0.05, 0.0, 0.03, 0.06, 0.10, 0.14, 0.18, 0.22, 0.30, 0.40)
    t0 = to - 0.12; game_pictures(a.game_root, seq, script, shots, cam, t0, to + 0.6)
    frame = lambda t: sg['to'] + t / sg['flight_s'] * (sg['td2'] - sg['to']) if t >= 0 else sg['to'] + t / 0.12 * (sg['to'] - sg['td'])
    out_rows = [('Film: third athlete', [film_cell(a.frames, sg, tracks[sg['track']], frame(t), rows['dl']) for t in times]),
                ('The game %s (%s)' % (a.tag, R.plan_words(R.plan_of(found[0]))), [(game_cell(shots, t0, to + t), float(np.mean(A.game_spread(P, to + t)))) for t in times])]
    sheet('A double layout seen from the end of the track: the replay of the 2026 Worlds final and the game, at the same times after the takeoff',
          ['%+.2f s' % t for t in times], out_rows, os.path.join(a.out_dir, 'end_on_double_layout_%s.jpg' % a.tag), note)


if __name__ == '__main__':
    main()
