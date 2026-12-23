#!/usr/bin/env python3
"""Real video frames over the game's own pictures at the same instants after takeoff:

    realvsgame.py --frames DIR --track TRACK.json --takeoff FRAME --land FRAME
                  --shots GAME_DIR --gfrom S --gtakeoff S --gflight S --title TEXT --out sheet.jpg
                  [--step 0.08] [--before 0.08] [--after 0.40] [--fps 25] [--gfps 50] [--half 260]
                  [--gcrop 300,0,1020,720] [--cols 10] [--cell 200] [--mirror] [--note TEXT]

--frames, --track   the video's frames (f_001.png ...: frame n is file n + 1) and the tracker's points, which
                    centre each crop on the athlete; --takeoff, --land: frames at which the feet leave the floor
                    and come down (README, "Inputs")
--shots             pictures of the game, frame_0000.png ..., as written by
                        tumbling_game --live --free --seq "whip,whip,whip,whip,whip,layout" --fps 50 --from 2.90
                                      --to 4.74 --size 1280x720 --cam 0 --shots GAME_DIR
                    --gfrom: the --from of that run; --gtakeoff, --gflight: takeoff time and flight of the skill
                    as the game prints them when the pass is over
--mirror            flip the game's pictures (it travels right to left in the broadcast camera)
--note              a line of text under the sheet

One column per instant: the real frame on top, the game's picture below, each with its own time from takeoff.
In the air the game's time is stretched by its own flight time, so that takeoff and touchdown line up when the
game's flight is longer or shorter than the filmed one. Five whips before the skill make it the last one of the
pass, so that it lands as in the video; mid-pass the game goes on into a whip and the end of the flight differs.

Two things differ by design (2026-12-23): the game's tuck and pike are punched out of a whip while Mads's are
standing saltos, and the filmed layouts land on a soft mat the athlete sinks into and stands tall on, while the
game lands on a firm floor with a squat, as the athlete of the tuck video does."""
import sys, json, os, argparse
from PIL import Image, ImageDraw, ImageFont, ImageOps

FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans%s.ttf'


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    for k in ('frames', 'track', 'shots', 'title', 'out'):
        ap.add_argument('--' + k, required=True)
    for k in ('takeoff', 'land', 'gfrom', 'gtakeoff', 'gflight'):
        ap.add_argument('--' + k, type=float, required=True)
    ap.add_argument('--step', type=float, default=0.08); ap.add_argument('--before', type=float, default=0.08); ap.add_argument('--after', type=float, default=0.40)
    ap.add_argument('--fps', type=float, default=25.0); ap.add_argument('--gfps', type=float, default=50.0); ap.add_argument('--half', type=int, default=260)
    ap.add_argument('--gcrop', default='300,0,1020,720'); ap.add_argument('--cols', type=int, default=10); ap.add_argument('--cell', type=int, default=200)
    ap.add_argument('--mirror', action='store_true'); ap.add_argument('--note')
    a = ap.parse_args()
    tr = json.load(open(a.track)); gc = tuple(int(v) for v in a.gcrop.split(',')); flight = (a.land - a.takeoff) / a.fps
    have = os.path.exists(FONT % '')
    fb = ImageFont.truetype(FONT % '-Bold', 22) if have else ImageFont.load_default(); fs = ImageFont.truetype(FONT % '', 17) if have else ImageFont.load_default()
    dts = []; d = -a.before
    while d <= flight + a.after + 1e-6:
        dts.append(d); d += a.step
    cw, cols = a.cell, a.cols; nb = (len(dts) + cols - 1) // cols; band = 34
    out = Image.new('RGB', (cols * cw, nb * (2 * cw + band) + (band if a.note else 0)), (18, 18, 22)); dr = ImageDraw.Draw(out)
    if a.note:
        dr.text((8, nb * (2 * cw + band) + 6), a.note, font=fs, fill=(210, 210, 210))
    ng = len([f for f in os.listdir(a.shots) if f.startswith('frame_')])
    for n, d in enumerate(dts):
        f = int(round(a.takeoff + d * a.fps)); t = (f - a.takeoff) / a.fps                     # the real frame nearest to this instant
        xy = tr[min(tr.keys(), key=lambda k: abs(int(k) - f))]['xy']; xs = [p[0] for p in xy]; ys = [p[1] for p in xy]
        cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2; h = a.half
        cell = Image.new('RGB', (2 * h, 2 * h), (0, 0, 0)); p = os.path.join(a.frames, 'f_%03d.png' % (f + 1))
        if os.path.exists(p):
            im = Image.open(p).convert('RGB'); x0, y0 = int(cx - h), int(cy - h)
            cell.paste(im.crop((max(0, x0), max(0, y0), min(im.size[0], x0 + 2 * h), min(im.size[1], y0 + 2 * h))), (max(0, -x0), max(0, -y0)))
        bx, by = (n % cols) * cw, (n // cols) * (2 * cw + band)
        if n % cols == 0:
            dr.text((8, by + 5), '%s: real video (top) and the game at the same instants after takeoff (bottom)' % a.title, font=fb, fill=(255, 255, 255))
        out.paste(cell.resize((cw, cw), Image.LANCZOS), (bx, by + band)); dr.text((bx + 5, by + band + 3), '%+.2f s' % t, font=fs, fill=(255, 255, 0))
        tg = a.gtakeoff + (t if t <= 0 else t * a.gflight / flight if t < flight else a.gflight + t - flight)
        k = max(0, min(ng - 1, int(round((tg - a.gfrom) * a.gfps))))
        g = Image.open(os.path.join(a.shots, 'frame_%04d.png' % k)).convert('RGB').crop(gc).resize((cw, cw), Image.LANCZOS)
        out.paste(ImageOps.mirror(g) if a.mirror else g, (bx, by + band + cw)); dr.text((bx + 5, by + band + cw + 3), '%+.2f s' % (a.gfrom + k / a.gfps - a.gtakeoff), font=fs, fill=(255, 255, 0))
    out.save(a.out, quality=90); print(out.size, a.out)


if __name__ == '__main__':
    main()
