#!/usr/bin/env python3
"""The nine skills made from video, played in a build of the game and put next to the real frames:
one still sheet per skill and one film.

    realvsgame_all.py GAME_ROOT OUT_DIR [--tag TEXT] [--only whip,back_layout,...] [--no-film]
                      [--before whip|bhs] [--frames DIR] [--uploads DIR] [--work DIR] [--jobs 3]

GAME_ROOT   a built copy of the game, with GAME_ROOT/build/tumbling_game (needs xvfb-run)
OUT_DIR     gets real_vs_game_<skill>_<tag>.jpg and real_vs_game_<tag>.mp4
--tag       goes into the file names, e.g. the game's commit
--frames    where the videos' frames are, as f_001.png, f_002.png ... (frame n is file n + 1). Default
            /tmp/tumble_frames, filled when empty: laym/, twm/ and tuckm/ are Mads's three videos cut whole from
            --uploads with ffmpeg (about 1 GB); whip/ and dbt/ are the two cuts of the Worlds broadcast the tracks
            were made from, copied from anim/ref_frames in the shared project folder.
--work      scratch folder for the game's pictures and the film's frames (default /tmp/realvsgame)
--before    bhs: the last of the five whips is a back handspring, so each salto comes out of a handspring, as the
            layout and the twists do in Mads's videos (the whip itself is still taken from a pass of whips)

For each skill the pass round-off, five whips, the skill is played by script twice: once without pictures, to
read the takeoff time and the flight the game prints, and once with 50 pictures a second around the skill (with
the game's own texts switched off: --no-hud). Five
whips make the skill the last one of the pass, so that it lands as in the videos. The whip itself is taken from a
pass of six whips. What the game printed is checked against that pass: a build's test player may use its list
differently (the build of 2026-12-23 09:24, b072f91, drops the first entry), and then the list is lengthened or
shortened until the pass is the wanted one. Sheet: real frame on top, the game below, at the same instants; in
the air the game's time is stretched by its own flight. Film: real video left, game right, each skill at real
speed, then four times slower.

Takes about eight minutes on four cores, most of it the film (--no-film: about three). What differs from the
videos on purpose: README, "Checking a clip"."""
import sys, os, re, json, time, argparse, shutil, subprocess
from concurrent.futures import ThreadPoolExecutor, ProcessPoolExecutor
import numpy as np
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..')); sys.path.insert(0, os.path.join(HERE, '..', 'scripts'))
import paths, world
from realvsgame import sheet, flight_map, centres, real_crop, game_crop, game_count, font

SOFT = 'Filmed landing: a soft mat he sinks into. Game: a firm floor, so he squats, then stands with the arms up.'
LEAN = 'In the game he comes down leaning forward like the layout, to stop on a firm floor; the filmed one lands nearly upright on a soft mat.'
STAND = "The game's %s is punched out of a whip and flies longer than the filmed standing one; in the air its time is stretched so that both land together."
MIRROR = 'The game is mirrored to travel the same way.'
MADS, WORLDS = "Mads's video", '2026 Worlds broadcast'
# fixed-rate videos: takeoff and landing in frames; Worlds cuts: in the cut's own time (scripts/world.py), frames uneven
SKILLS = [
    dict(key='whip', title='Whip', seq='whip', dir='whip', track='whip.json', worlds=('whip', 69), touchdown=0.975, period=0.53, half=105, mirror=True, src=WORLDS, note=MIRROR),
    dict(key='back_layout', title='Back layout', seq='layout', dir='laym', track='laym.json', takeoff=88.5, land=116.4, half=260, src=MADS, note=SOFT),
    dict(key='half_twist', title='Half twist', seq='half', dir='twm', track='twm_p1.json', takeoff=64.5, land=92.4, half=260, src=MADS, note=SOFT),
    dict(key='full_twist', title='Full twist', seq='full', dir='twm', track='twm_p2.json', takeoff=247.5, land=275.25, half=260, src=MADS, note=LEAN),
    dict(key='one_half_twist', title='One and a half twist', seq='onehalf', dir='twm', track='twm_p3.json', takeoff=415.5, land=443.5, half=260, src=MADS, note=SOFT),
    dict(key='double_full', title='Double twist', seq='dfull', dir='twm', track='twm_p4.json', takeoff=579.5, land=606.5, half=260, src=MADS, note=LEAN),
    dict(key='back_tuck', title='Back tuck', seq='tuck', dir='tuckm', track='tuckm_r1.json', takeoff=47.2, land=70.1, half=300, src=MADS + ' (a standing salto)', note=STAND % 'tuck'),
    dict(key='back_pike', title='Back pike', seq='pike', dir='tuckm', track='tuckm_r2.json', takeoff=214.7, land=235.8, half=300, src=MADS + ' (a standing salto)', note=STAND % 'pike'),
    dict(key='double_back_tuck', title='Double back tuck', seq='db', dir='dbt', track='dbt.json', worlds=('dbt', 50), takeoff_t=0.333, land_t=1.608, half=100, mirror=True, src=WORLDS,
         note=MIRROR + ' In the air its time is stretched by its own flight.'),
]
UPLOADS = dict(laym='f29b0cd5-0d95-43be-a49c-2a43b3a90629', twm='f3951872-8462-40e2-8721-47a869f27255', tuckm='0a23d8ba-949d-424c-92a5-f10329eeb1a6')
ELEMENT = re.compile(r'^\s+(\S.*?)\s+som\s+[-\d.]+\s+tw\s+[-\d.]+\s+peakCOM\s+[-\d.]+\s+takeoff\s+([\d.]+)\s+flight\s+([\d.]+)[^\n]*?(Missed|Auto)?[ \t]*$', re.M)      # the last word marks a whip the game filled in by itself
GCROP = (330, 0, 1050, 720)
BEFORE = dict(whip='Whip', bhs='Back handspring')      # --before: what the game prints for it


def ensure_frames(root, uploads):
    for d in sorted(set(s['dir'] for s in SKILLS)):
        if os.path.exists(os.path.join(root, d, 'f_001.png')):
            continue
        os.makedirs(os.path.join(root, d), exist_ok=True)
        if d in UPLOADS:
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(uploads, UPLOADS[d]), '-vsync', '0', os.path.join(root, d, 'f_%03d.png')], check=True)
        else:
            for base in (os.path.join(paths.ANIM, 'ref_frames', d), os.path.join(paths.SHARED, 'anim', 'ref_frames', d)):
                if os.path.exists(os.path.join(base, 'f_001.png')):
                    shutil.copytree(base, os.path.join(root, d), dirs_exist_ok=True); break
            else:
                sys.exit('no frames for %s: put the cut of the Worlds broadcast into %s' % (d, os.path.join(root, d)))


def real_frames(s):
    """[(frame number, time from the zero instant)] of everything shown, the zero instant's name, and the real
    flight time (None for the whip, whose zero is the touchdown)."""
    if s['key'] == 'whip':
        t = world.times(*s['worlds']) - s['touchdown']
        return [(n, t[n]) for n in range(len(t)) if -0.09 <= t[n] <= 1.15], 'touchdown', None
    if 'worlds' in s:
        t = world.times(*s['worlds']) - s['takeoff_t']; fl = s['land_t'] - s['takeoff_t']
        return [(n, t[n]) for n in range(len(t)) if -0.15 <= t[n] <= fl + 0.56], 'takeoff', fl
    fl = (s['land'] - s['takeoff']) / 25.0
    n0, n1 = int(np.ceil(s['takeoff'] - 4)), int(np.floor(s['land'] + 14))
    return [(n, (n - s['takeoff']) / 25.0) for n in range(n0, n1 + 1)], 'takeoff', fl


def play(game_root, seq, shots, num, more=()):
    """Runs the game by script on its own virtual display; returns what it printed. A display that would not
    start (the number still taken by the run before) is tried again under another number."""
    os.makedirs(shots, exist_ok=True); text = ''
    for attempt in range(4):
        r = subprocess.run(['xvfb-run', '-n', str(num + 40 * attempt), os.path.join(game_root, 'build', 'tumbling_game'), '--live', '--free', '--seq', seq, '--shots', shots, *more],
                           cwd=game_root, capture_output=True, text=True, timeout=600)
        text = r.stdout + r.stderr
        if ELEMENT.search(text):
            break
        time.sleep(1.0)
    return text


def find_pass(s, game_root, shots, num, before='whip'):
    """The script that makes this build play the round-off, five whips the player chose (not ones the game filled in
    by itself, which it prints as Missed or Auto), and then the skill as the last element of the pass (for the whip:
    a sixth whip). before='bhs': the fifth whip is a back handspring. Returns (script, what the game printed, its
    elements)."""
    text = ''; last = 'whip' if s['key'] == 'whip' else before
    for whips in (5, 6, 4, 7):
        seq = ','.join(['whip'] * (whips - 1) + [last, 'whip' if s['key'] == 'whip' else s['seq']])
        text = play(game_root, seq, shots, num, ['--fps', '0'])
        el = [(m.group(1), float(m.group(2)), float(m.group(3)), m.group(4)) for m in ELEMENT.finditer(text)]
        names = [e[0] for e in el]
        ok = names[:6] == ['Round-off'] + ['Whip'] * 4 + [BEFORE[last]] and not any(e[3] for e in el[1:6])
        if ok and (len(el) >= 7 and names[6] == 'Whip' if s['key'] == 'whip' else len(el) == 7 and names[6] != 'Whip'):
            return seq, text, [e[:3] for e in el]
    sys.exit('%s: the game did not play round-off, four whips, a %s, the skill as the last element. Its last answer:\n%s' % (s['key'], BEFORE[last].lower(), text[-900:]))


def capture(job):
    """Plays the skill's pass; returns what the sheet and the film need to find the game's picture for a real time."""
    s, game_root, work, num, before = job
    real, zero, fl = real_frames(s); shots = os.path.join(work, 'shots_' + s['key']); shutil.rmtree(shots, ignore_errors=True)
    seq, text, el = find_pass(s, game_root, shots, num, before)
    if s['key'] == 'whip':
        g_td = el[2][1] + el[2][2]; ratio = (el[4][1] - el[3][1]) / s['period']
        gmap = ('whip', g_td, ratio); lo, hi = g_td + real[0][1] * ratio, g_td + real[-1][1] * ratio
        info = 'touchdown %.3f s, one whip every %.3f s (filmed: %.2f s)' % (g_td, ratio * s['period'], s['period'])
    else:
        name, gto, gfl = el[6]
        gmap = ('flight', gto, gfl, fl); lo, hi = gto + real[0][1], gto + gfl + real[-1][1] - fl
        out = re.search(r'Free play: (\w+)', text)
        info = '%s: takeoff %.3f s, flight %.2f s (filmed: %.2f s), %s' % (name, gto, gfl, fl, out.group(1) if out else '?')
    g0 = round(lo - 0.06, 2)
    # without the game's own texts: two of the nine pictures are shown mirrored, and the crop would cut the twist counter
    text = play(game_root, seq, shots, num + 20, ['--fps', '50', '--from', '%.2f' % g0, '--to', '%.2f' % (hi + 0.06), '--size', '1280x720', '--cam', '0', '--no-hud'])
    if game_count(shots) < 10:
        sys.exit('%s: the game wrote no pictures into %s:\n%s' % (s['key'], shots, text[-600:]))
    return dict(key=s['key'], shots=shots, g0=g0, gmap=gmap, info=info)


def game_time(gmap):
    if gmap[0] == 'whip':
        return lambda t: gmap[1] + t * gmap[2]
    return flight_map(gmap[1], gmap[2], gmap[3])


def make_sheet(job):
    s, cap, frames, out = job
    real, zero, fl = real_frames(s)
    if s['key'] == 'whip':
        pick = [r for r in real if -0.06 <= r[1] <= 0.56]
    else:
        pick = [r for r in real if -0.11 <= r[1] <= fl + 0.37][::2]
    track = json.load(open(os.path.join(paths.DATA, s['track'])))
    sheet(pick, os.path.join(frames, s['dir']), track, s['half'], cap['shots'], cap['g0'], game_time(cap['gmap']), s['title'], out, mirror=s.get('mirror', False),
          note=s['note'], zero=zero, source=s['src'], gcrop=GCROP, game=s.get('game', 'the game'))
    return out


def film_frames(job):
    """One skill's frames of the film: real video left, game right; at real speed, then four times slower."""
    s, cap, frames, folder, index = job
    real, zero, fl = real_frames(s); ns = [n for n, _ in real]; ts = np.array([t for _, t in real]); gt = game_time(cap['gmap'])
    cen = centres(json.load(open(os.path.join(paths.DATA, s['track']))), ns, steady=True); ng = game_count(cap['shots']); P = 632
    f1, f2, f3, f4 = font(30, True), font(20), font(22, True), font(17); count = 0; last = (-1, None); glast = (-1, None)

    def save(F):
        nonlocal count
        F.save(os.path.join(folder, 's%02d_%04d.jpg' % (index, count)), quality=88); count += 1

    for slow, label in ((1, 'real speed'), (4, '4 times slower')):
        tau = ts[0]
        while tau <= ts[-1] + 1e-9:
            i = max(0, int(np.searchsorted(ts, tau + 1e-6)) - 1)
            if i != last[0]:
                last = (i, real_crop(os.path.join(frames, s['dir']), ns[i], cen[i], s['half'], P))
            k = max(0, min(ng - 1, int(round((gt(tau) - cap['g0']) * 50))))
            if k != glast[0]:
                glast = (k, game_crop(cap['shots'], k, GCROP, P, s.get('mirror', False)))
            F = Image.new('RGB', (1280, 720), (16, 16, 20)); d = ImageDraw.Draw(F); F.paste(last[1], (4, 60)); F.paste(glast[1], (644, 60))
            d.text((12, 12), s['title'], font=f1, fill=(255, 255, 255))
            # after the title, however long it is, and clear of the right picture's label, however long the source is
            d.text((max(36 + int(d.textlength(s['title'], font=f1)), min(330, 580 - int(d.textlength(s['src'], font=f2)))), 20), s['src'], font=f2, fill=(200, 200, 200))
            d.text((652, 20), s.get('game', 'the game'), font=f2, fill=(200, 200, 200)); d.text((1060, 16), label, font=f3, fill=(255, 220, 0))
            d.text((12, 66), '%+.2f s from %s' % (tau, zero), font=f2, fill=(255, 255, 0)); d.text((12, 696), s['note'], font=f4, fill=(200, 200, 200))
            save(F); tau += 0.04 / slow
        for _ in range(8 if slow == 1 else 12):                 # a short hold after each pass
            save(F)
    return count


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('game_root'); ap.add_argument('out_dir'); ap.add_argument('--tag', default='game'); ap.add_argument('--only')
    ap.add_argument('--no-film', action='store_true'); ap.add_argument('--frames', default='/tmp/tumble_frames'); ap.add_argument('--before', default='whip', choices=sorted(BEFORE))
    ap.add_argument('--uploads', default='/mnt/project-files/uploads/hearth'); ap.add_argument('--work', default='/tmp/realvsgame'); ap.add_argument('--jobs', type=int, default=3)
    a = ap.parse_args()
    skills = [s for s in SKILLS if not a.only or s['key'] in a.only.split(',')]
    if a.before == 'bhs':                                   # said on the sheets and in the film
        skills = [s if s['key'] == 'whip' else dict(s, game='the game out of a handspring', note=s['note'].replace('punched out of a whip', 'punched out of a handspring')) for s in skills]
    os.makedirs(a.out_dir, exist_ok=True); os.makedirs(a.work, exist_ok=True); ensure_frames(a.frames, a.uploads)
    with ThreadPoolExecutor(a.jobs) as ex:
        caps = list(ex.map(capture, [(s, os.path.abspath(a.game_root), a.work, 150 + i, a.before) for i, s in enumerate(skills)]))
    for c in caps:
        print('%-18s %s' % (c['key'], c['info']))
    with ProcessPoolExecutor(a.jobs) as ex:
        for out in ex.map(make_sheet, [(s, c, a.frames, os.path.join(a.out_dir, 'real_vs_game_%s_%s.jpg' % (s['key'], a.tag))) for s, c in zip(skills, caps)]):
            print(out)
        if not a.no_film:
            folder = os.path.join(a.work, 'film'); shutil.rmtree(folder, ignore_errors=True); os.makedirs(folder)
            n = sum(ex.map(film_frames, [(s, c, a.frames, folder, i) for i, (s, c) in enumerate(zip(skills, caps))]))
            mp4 = os.path.join(a.out_dir, 'real_vs_game_%s.mp4' % a.tag)
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-framerate', '25', '-pattern_type', 'glob', '-i', os.path.join(folder, '*.jpg'), '-c:v', 'libx264', '-pix_fmt', 'yuv420p',
                            '-crf', '22', '-movflags', '+faststart', mp4], check=True)
            print('%s  (%d frames, %.0f s)' % (mp4, n, n / 25.0))


if __name__ == '__main__':
    main()
