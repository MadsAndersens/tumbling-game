#!/usr/bin/env python3
"""Real video frames over the game's own pictures at the same instants after takeoff:

    realvsgame.py --frames DIR --track TRACK.json --takeoff FRAME --land FRAME
                  --shots GAME_DIR --gfrom S --gtakeoff S --gflight S --title TEXT --out sheet.jpg
                  [--step 2] [--before 0.10] [--after 0.36] [--fps 25] [--gfps 50] [--half 260]
                  [--gcrop 300,0,1020,720] [--cols 10] [--cell 200] [--mirror] [--note TEXT]

--frames, --track   the video's frames (f_001.png ...: frame n is file n + 1) and the tracker's points, which
                    centre each crop on the athlete; --takeoff, --land: frames at which the feet leave the floor
                    and come down (README, "Inputs in data/")
--shots             pictures of the game, frame_0000.png ..., as written by
                        tumbling_game --live --free --seq "whip,whip,whip,whip,whip,layout" --fps 50 --from 2.90
                                      --to 4.74 --size 1280x720 --cam 0 --shots GAME_DIR
                    --gfrom: the --from of that run; --gtakeoff, --gflight: takeoff time and flight of the skill
                    as the game prints them when the pass is over
--step              every how many video frames a column is drawn
--mirror            flip the game's pictures (it travels right to left in the broadcast camera)
--note              a line of text under the sheet

One column per instant: the real frame on top, the game's picture below, each with its own time from takeoff.
In the air the game's time is stretched by its own flight time, so that takeoff and touchdown line up when the
game's flight is longer or shorter than the filmed one. Five whips before the skill make it the last one of the
pass, so that it lands as in the video; mid-pass the game goes on into a whip and the end of the flight differs.

tools/realvsgame_all.py does this for all nine skills from video in one go, captures the game itself and makes
a film as well. What differs from the videos on purpose is listed in the README under "Checking a clip"."""
import sys, json, os, argparse
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps

FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans%s.ttf'


def font(size, bold=False):
    p = FONT % ('-Bold' if bold else '')
    return ImageFont.truetype(p, size) if os.path.exists(p) else ImageFont.load_default()


def flight_map(gtakeoff, gflight, flight):
    """Game time for a video time t from takeoff: the same before the takeoff and after the touchdown, stretched
    by the game's own flight time in between."""
    return lambda t: gtakeoff + (t if t <= 0 else t * gflight / flight if t < flight else gflight + t - flight)


def centres(track, ns, steady=False):
    """Middle of the tracker's points for each frame number in ns (the nearest tracked frame outside the track);
    steady: the mean over five frames, for a film."""
    keys = sorted(int(k) for k in track); c = []
    for n in ns:
        p = np.array(track[str(min(max(n, keys[0]), keys[-1]))]['xy'])
        c.append(((p[:, 0].min() + p[:, 0].max()) / 2, (p[:, 1].min() + p[:, 1].max()) / 2))
    c = np.array(c)
    return np.array([c[max(0, i - 2):i + 3].mean(0) for i in range(len(c))]) if steady else c


def real_crop(frames_dir, n, centre, half, size):
    """The square of side 2 * half around centre in video frame n (file f_(n+1).png), scaled to size."""
    cell = Image.new('RGB', (2 * half, 2 * half), (0, 0, 0)); p = os.path.join(frames_dir, 'f_%03d.png' % (n + 1))
    if os.path.exists(p):
        im = Image.open(p).convert('RGB'); x0, y0 = int(centre[0] - half), int(centre[1] - half)
        cell.paste(im.crop((max(0, x0), max(0, y0), min(im.size[0], x0 + 2 * half), min(im.size[1], y0 + 2 * half))), (max(0, -x0), max(0, -y0)))
    return cell.resize((size, size), Image.LANCZOS)


def game_count(shots):
    return len([f for f in os.listdir(shots) if f.startswith('frame_')])


def game_crop(shots, k, gcrop, size, mirror):
    g = Image.open(os.path.join(shots, 'frame_%04d.png' % k)).convert('RGB').crop(gcrop).resize((size, size), Image.LANCZOS)
    return ImageOps.mirror(g) if mirror else g


def sheet(real, frames_dir, track, half, shots, gfrom, gmap, title, out, gfps=50.0, cols=10, cell=200, mirror=False, note=None,
          gcrop=(300, 0, 1020, 720), zero='takeoff', source='real video', game='the game', when=None):
    """real: [(frame number, time from the zero instant)], one column each. gmap: that time -> game time. when: what
    the title says the two rows share (default: the same instants after the zero instant)."""
    when = when or 'at the same instants after the %s' % zero
    cen = centres(track, [n for n, _ in real]); ng = game_count(shots); fb, fs = font(22, True), font(17)
    nb = (len(real) + cols - 1) // cols; band = 34
    lines = note.split('\n') if note else []               # a note may have more than one line
    S = Image.new('RGB', (cols * cell, nb * (2 * cell + band) + (10 + 24 * len(lines) if lines else 0)), (18, 18, 22)); d = ImageDraw.Draw(S)
    head = '%s: %s (top) and %s %s (bottom)' % (title, source, game, when)
    fb = next((f for f in (font(z, True) for z in range(22, 12, -1)) if d.textlength(head, font=f) <= cols * cell - 16), font(12, True))     # a long list of keys: smaller letters, so that the line fits
    for i, (n, t) in enumerate(real):
        bx, by = (i % cols) * cell, (i // cols) * (2 * cell + band)
        if i % cols == 0:
            d.text((8, by + 5), head, font=fb, fill=(255, 255, 255))
        S.paste(real_crop(frames_dir, n, cen[i], half, cell), (bx, by + band)); d.text((bx + 5, by + band + 3), '%+.2f s' % t, font=fs, fill=(255, 255, 0))
        k = max(0, min(ng - 1, int(round((gmap(t) - gfrom) * gfps))))
        S.paste(game_crop(shots, k, gcrop, cell, mirror), (bx, by + band + cell))
        d.text((bx + 5, by + band + cell + 3), '%+.2f s' % (gfrom + k / gfps - gmap(0.0)), font=fs, fill=(255, 255, 0))
    for j, text in enumerate(lines):
        d.text((8, nb * (2 * cell + band) + 6 + 24 * j), text, font=fs, fill=(210, 210, 210))
    S.save(out, quality=90)
    return S.size


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    for k in ('frames', 'track', 'shots', 'title', 'out'):
        ap.add_argument('--' + k, required=True)
    for k in ('takeoff', 'land', 'gfrom', 'gtakeoff', 'gflight'):
        ap.add_argument('--' + k, type=float, required=True)
    ap.add_argument('--step', type=int, default=2); ap.add_argument('--before', type=float, default=0.10); ap.add_argument('--after', type=float, default=0.36)
    ap.add_argument('--fps', type=float, default=25.0); ap.add_argument('--gfps', type=float, default=50.0); ap.add_argument('--half', type=int, default=260)
    ap.add_argument('--gcrop', default='300,0,1020,720'); ap.add_argument('--cols', type=int, default=10); ap.add_argument('--cell', type=int, default=200)
    ap.add_argument('--mirror', action='store_true'); ap.add_argument('--note')
    a = ap.parse_args()
    flight = (a.land - a.takeoff) / a.fps
    n0 = int(np.ceil(a.takeoff - a.before * a.fps - 1e-9)); n1 = int(np.floor(a.land + a.after * a.fps + 1e-9))
    real = [(n, (n - a.takeoff) / a.fps) for n in range(n0, n1 + 1, a.step)]
    size = sheet(real, a.frames, json.load(open(a.track)), a.half, a.shots, a.gfrom, flight_map(a.gtakeoff, a.gflight, flight), a.title, a.out,
                 gfps=a.gfps, cols=a.cols, cell=a.cell, mirror=a.mirror, note=a.note, gcrop=tuple(int(v) for v in a.gcrop.split(',')))
    print(size, a.out)


if __name__ == '__main__':
    main()
