#!/usr/bin/env python3
"""The skills made from video, played in a build of the game and put next to the real frames:
one still sheet per skill and one film. Nine basic ones (whip, layout, half, full, 1 1/2 and double twist, tuck,
pike, double back tuck) and the four big ones traced from the Worlds broadcast (double layout, triple back tuck,
straight full-full, Miller).

    realvsgame_all.py GAME_ROOT OUT_DIR [--tag TEXT] [--only whip,back_layout,...] [--no-film]
                      [--before whip|bhs] [--fly] [--whips 6] [--reuse] [--frames DIR] [--uploads DIR] [--work DIR]
                      [--jobs 3]

GAME_ROOT   a built copy of the game, with GAME_ROOT/build/tumbling_game (needs xvfb-run)
OUT_DIR     gets real_vs_game_<skill>_<tag>.jpg and real_vs_game_<tag>.mp4
--tag       goes into the file names, e.g. the game's commit
--frames    where the videos' frames are, as f_001.png, f_002.png ... (frame n is file n + 1). Default
            /tmp/tumble_frames, filled when empty: laym/, twm/ and tuckm/ are the three side-on videos cut whole from
            --uploads with ffmpeg (about 1 GB); whip/ and dbt/ are the two cuts of the Worlds broadcast the tracks
            were made from, copied from anim/ref_frames (here or under TUMBLE_SHARED); dl/, tb/, ff/ and mi/ (the
            big skills) are cut from the broadcast file among --uploads.
--uploads   the folder with the source videos (default: the environment's TUMBLE_UPLOADS), which are not in the
            repository. Name them layout.mp4 (round-off, whip, handspring, back layout), twists.mp4 (round-off,
            handspring, straight salto with 1/2, 1/1, 1 1/2 and 2/1 twist), standing.mp4 (standing back tuck and
            back pike) and worlds_final.mp4 (the broadcast of the 2026 Worlds final, 25 frames a second).
--work      scratch folder for the game's pictures (default /tmp/realvsgame). Of what is in it already, only
            pictures an earlier run of the game wrote are taken away.
--whips     how many whips come before the skill (default 6: round-off, six whips and the skill are the eight
            elements of a pass, and the skill lands on the end mat. With 5 the skill is the seventh element: it
            still lands on the mat, but from a lower takeoff, the game counts seven elements, and since the mat
            moved 30 cm (game 672d761, 2026-12-23) no hold reaches a clean triple from there: the tool then picks
            a hold the engine calls short, and he comes down on his knees. With 2 to 4 it is a skill mid-track
            and the game goes on with whips after it)
--reuse     do not play the game again: use the pictures the last run left in --work (same game, same options),
            to remake the sheets or the film after a change to how they are drawn
--before    bhs: the last of the whips is a back handspring, so each salto comes out of a handspring, as the
            layout and the twists do in Mads's videos (the whip itself is still taken from a pass of whips)
--fly       the game's controls of 2026-12-23 instead of named skills: Space takes off into a salto and the keys held
            in the air shape it. Layout (nothing held), half, full and double twist (Shift held), back tuck,
            double back tuck and triple (Left held), back pike (Left+Down held), double layout (Up held), and
            by plans of two keys the straight full-full (Up and Shift together) and the Miller (Up and Shift,
            then Up let go and Shift kept); their keys go down 0.1 s before he lands, so that the twist starts on
            the floor as filmed (engine e966f84 on). The triple's Left goes down before he lands too: he then
            leaves the floor with the arms in front, as the filmed triple does (engine f101435 on). For each the tool tries a list of hold times or plans, takes the
            middle one of those the engine calls a clean kick-out (on an engine that does not say: of those the
            game lands as that skill), and prints it; it needs a game built with those controls. The whip (played
            by the game itself) and the 1 1/2 twist (held Shift twists in whole turns) are left out, and so is a
            skill no hold time reaches out of that many whips (the triple out of three); the tool says so.

For each skill the pass round-off, six whips, the skill is played by script twice: once without pictures, to
read the takeoff time and the flight the game prints, and once with 50 pictures a second around the skill (with
the game's own texts switched off: --no-hud). A game that has --track-file and --cam-file (since 2026-12-23) is
filmed with the tool's own side camera, which follows his centre of mass at one scale: the sheets then do not
depend on how a build's own camera frames a high salto (it tilts and widens there), and builds stay comparable;
that costs one more run without pictures. An older game is filmed with its own side camera. Six
whips make the skill the eighth and last one of the pass, so that it lands as in the videos. The whip itself is
taken from a pass of six whips. What the game printed is checked against that pass: a build's test player may use its list
differently (the build of 2026-12-23 09:24, b072f91, drops the first entry), and then the list is lengthened or
shortened until the pass is the wanted one. Sheet: real frame on top, the game below, at the same instants; in
the air the game's time is stretched by its own flight. Film: real video left, game right, each skill at real
speed, then four times slower.

Takes about eight minutes on four cores, most of it the film (--no-film: about three). What differs from the
videos on purpose: README, "Checking a clip"."""
import sys, os, re, json, time, argparse, shutil, subprocess, tempfile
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
STRETCH = ' In the air its time is stretched by its own flight.'
MIDPASS = ' The filmed one is in the middle of a pass.'
MADS, WORLDS = "Mads's video", '2026 Worlds broadcast'
# fixed-rate videos: takeoff and landing in frames; Worlds cuts: in the cut's own time (scripts/world.py), frames uneven
SKILLS = [
    dict(key='whip', title='Whip', seq='whip', dir='whip', track='whip.json', worlds=('whip', 69), touchdown=0.975, period=0.53, half=105, mirror=True, src=WORLDS, note=MIRROR),
    dict(key='back_layout', title='Back layout', seq='layout', dir='laym', track='laym.json', takeoff=88.5, land=116.4, half=260, src=MADS, note=SOFT,
         fly=('', 'Back layout', [0.0])),
    dict(key='half_twist', title='Half twist', seq='half', dir='twm', track='twm_p1.json', takeoff=64.5, land=92.4, half=260, src=MADS, note=SOFT,
         fly=('shift', 'Half twist', [0.05, 0.10])),
    dict(key='full_twist', title='Full twist', seq='full', dir='twm', track='twm_p2.json', takeoff=247.5, land=275.25, half=260, src=MADS, note=LEAN,
         fly=('shift', 'Full twist', [0.15, 0.20, 0.25, 0.30, 0.35, 0.40])),
    dict(key='one_half_twist', title='One and a half twist', seq='onehalf', dir='twm', track='twm_p3.json', takeoff=415.5, land=443.5, half=260, src=MADS, note=SOFT),
    dict(key='double_full', title='Double twist', seq='dfull', dir='twm', track='twm_p4.json', takeoff=579.5, land=606.5, half=260, src=MADS, note=LEAN,
         fly=('shift', 'Double full', [0.45, 0.50, 0.55, 0.60])),
    dict(key='back_tuck', title='Back tuck', seq='tuck', dir='tuckm', track='tuckm_r1.json', takeoff=47.2, land=70.1, half=300, src=MADS + ' (a standing salto)', note=STAND % 'tuck',
         fly=('left', 'Back tuck', [0.15, 0.20, 0.25, 0.30, 0.35])),
    dict(key='back_pike', title='Back pike', seq='pike', dir='tuckm', track='tuckm_r2.json', takeoff=214.7, land=235.8, half=300, src=MADS + ' (a standing salto)', note=STAND % 'pike',
         fly=('left+down', 'Back pike', [0.15, 0.20, 0.25, 0.30, 0.35, 0.40])),
    dict(key='double_back_tuck', title='Double back tuck', seq='db', dir='dbt', track='dbt.json', worlds=('dbt', 50), takeoff_t=0.333, land_t=1.608, half=100, mirror=True, src=WORLDS,
         note=MIRROR, fly=('left', 'Double back tuck', [0.40, 0.45, 0.50, 0.55, 0.60, 0.65, 0.70, 0.75])),
    # the big skills, traced by the thread "Animate straight doubles and triple back" (anim/big in the shared folder)
    dict(key='double_layout', title='Double layout', seq='dlayout', dir='dl', track='big_dl.json', worlds=('dl', 36), takeoff_t=0.20, land_t=1.145, half=90, mirror=True, src=WORLDS,
         # Up goes down before the feet land: held at the touchdown he takes off as the filmed double layout (engine
         # 9a86f49; pressed after the takeoff he starts 21 degrees behind it). Older engines only start it at the takeoff.
         note=MIRROR + MIDPASS, fly=('plan', 'Double layout', ['up:-0.30-0.83', 'up:-0.30-0.87', 'up:-0.30-0.91', 'up:-0.30-0.95'])),
    dict(key='triple_back_tuck', title='Triple back tuck', seq='triple', dir='tb', track='big_tb.json', worlds=('tb', 40), takeoff_t=0.135, land_t=1.45, half=90, mirror=True, src=WORLDS,
         # Left goes down before the feet land: held at the touchdown he leaves the floor as the filmed triple does,
         # with the arms in front at shoulder height (engine f101435 on). Pressed after the takeoff the arms go
         # overhead first and come down to the shins, which is what the filmed double back tuck does: that one and
         # the standing tuck keep their plain hold from the takeoff.
         note=MIRROR, fly=('plan', 'Triple back tuck', ['left:-0.20-%.2f' % h for h in (0.90, 0.95, 1.00, 1.05, 1.10, 1.15, 1.20, 1.25)])),
    # (clean at 0.90 to 1.00 s up to engine 0dd4140, 1.00 to 1.10 s on 9a86f49, 1.15 to 1.25 s since f3b5401, which turns it more slowly)
    dict(key='full_full', title='Full-full', seq='ffl', dir='ff', track='big_ff.json', worlds=('ff', 36), takeoff_t=0.155, land_t=1.165, half=90, mirror=True, src=WORLDS,
         note='The game is mirrored to travel the same way, which turns its twist the other way round.' + MIDPASS,
         # the twist model of 2026-12-23 (engine 08431f5): Up and Shift held together, about one twist a somersault,
         # both let go about 0.82 s after the takeoff; before it (1adf989) Shift was let go at 0.55 to 0.60 s.
         # Since engine e966f84 (2026-12-24) the twist starts on the floor when both keys are down as he lands, as in
         # the film: the first list has them down 0.1 s before the touchdown (0.2 s before the takeoff). Pressed after
         # the takeoff he starts the twist from rest (second list, also what older engines do).
         fly=('plan', ('Full-full (straight)', 'Full-full'), [['up:-0.20-0.78,shift:-0.20-0.78', 'up:-0.20-0.82,shift:-0.20-0.82', 'up:-0.20-0.86,shift:-0.20-0.86'],
                                                              ['up:0-0.78,shift:0-0.78', 'up:0-0.82,shift:0-0.82', 'up:0-0.86,shift:0-0.86',
                                                               'up:0-0.80,shift:0-0.55', 'up:0-0.85,shift:0-0.55', 'up:0-0.90,shift:0-0.55', 'up:0-0.85,shift:0-0.60', 'up:0-0.90,shift:0-0.60']])),
    # A Miller: Up and Shift from the takeoff, then let go of Up and keep Shift. Since engine ac275ac (2026-12-24) the
    # twists that are left are then spread evenly over the rest of the flight, so Up let go early gives the filmed
    # Miller: two of the three twists in the first somersault, the third over the second (first list). Before it he
    # only twisted fast once Up was let go, late (last list: used when no plan of the others is landed as a Miller).
    # Since engine e966f84 the keys go down 0.1 s before the touchdown, so that the twist starts on the floor (second list).
    # On engine d98b914 a grid of key times next to the film's twist at each tenth of the flight (flycheck.py --plan):
    # Up let go 0.55 s after the takeoff and Shift at 1.00 s twists evenly until nine tenths of the flight, as the
    # filmed one does (three turns round at 0.86 of its flight), a quarter turn behind it through the middle. Up let
    # go at 0.25 to 0.50 s is as near on average but has done its three turns at 0.73 to 0.78 and flies on straight;
    # with Up let go before 0.52 s Shift must come up by 1.00 s, or the twist goes on to a fourth turn (first list).
    dict(key='miller', title='Miller', seq='miller', dir='mi', track='big_mi.json', worlds=('mi', 38), takeoff_t=0.158, land_t=1.355, half=90, mirror=True, src=WORLDS,
         note='The game is mirrored to travel the same way, which turns its twist the other way round.',
         fly=('plan', 'Miller', [['up:-0.20-0.55,shift:-0.20-1.00'],
                                 ['up:-0.20-0.20,shift:-0.20-0.90', 'up:-0.20-0.25,shift:-0.20-0.90', 'up:-0.20-0.30,shift:-0.20-0.90'],
                                 ['up:0-0.20,shift:0-0.90', 'up:0-0.25,shift:0-0.90', 'up:0-0.30,shift:0-0.90'],
                                 ['up:0-0.50,shift:0-1.30', 'up:0-0.55,shift:0-1.30', 'up:0-0.60,shift:0-1.30', 'up:0-0.65,shift:0-1.30', 'up:0-0.70,shift:0-1.30']])),
]
UPLOADS = dict(laym='layout.mp4', twm='twists.mp4', tuckm='standing.mp4')      # what each shows: --uploads above
BROADCAST = 'worlds_final.mp4'
CUTS = dict(dl=(2680, 36), tb=(161, 40), ff=(2625, 36), mi=(1525, 38))      # the cut's first frame in that file and its number of frames (frame n of the track = file f_(n+1).png)
ELEMENT = re.compile(r'^\s+(\S.*?)\s+som\s+[-\d.]+\s+tw\s+[-\d.]+\s+peakCOM\s+[-\d.]+\s+takeoff\s+([\d.]+)\s+flight\s+([\d.]+)[^\n]*?(Missed|Auto)?[ \t]*$', re.M)      # the last word marks a whip the game filled in by itself
GCROP = (330, 0, 1050, 720)             # the square cut out of the game's own side camera (builds without --cam-file)
CAM_FOV, CAM_SIZE = 0.4135, 720         # the tool's own side camera: 2.6 m of picture height from 6.2 m away, square
BEFORE = dict(whip='Whip', bhs='Back handspring')      # --before: what the game prints for it
KICK = re.compile(r'^kick-out t=[\d.]+, [\d.]+ s to go: \S+, [-+][\d.]+ s off,.*? (clean|short|over|a fall)\s*$', re.M)      # the engine's word on a kick-out (TUMBLE_KIN_DEBUG)
ON = ' After it the game goes on into a whip.'             # --whips under 5
SOFT_ON = 'Filmed landing: a soft mat he sinks into. In the game the pass goes on: he takes off into a whip.'
LEAN_ON = 'The filmed one lands nearly upright on a soft mat. In the game the pass goes on: he lands leaning forward and takes off into a whip.'
KEYS = {'': 'nothing', 'left': 'Left', 'left+down': 'Left+Down', 'up': 'Up', 'shift': 'Shift', 'down': 'Down', 'plan': 'the keys'}


def ensure_frames(root, uploads):
    for d in sorted(set(s['dir'] for s in SKILLS)):
        if os.path.exists(os.path.join(root, d, 'f_001.png')):
            continue
        os.makedirs(os.path.join(root, d), exist_ok=True)
        if d in UPLOADS:
            if not os.path.exists(os.path.join(uploads, UPLOADS[d])):
                sys.exit('no frames for %s: put them into %s as f_001.png, f_002.png ..., or name the folder with the source videos (--uploads or TUMBLE_UPLOADS)' % (d, os.path.join(root, d)))
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(uploads, UPLOADS[d]), '-vsync', '0', os.path.join(root, d, 'f_%03d.png')], check=True)
        elif d in CUTS and os.path.exists(os.path.join(uploads, BROADCAST)):
            a, n = CUTS[d]
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(uploads, BROADCAST), '-vf', "select='between(n\\,%d\\,%d)'" % (a, a + n - 1), '-vsync', '0',
                            os.path.join(root, d, 'f_%03d.png')], check=True)
        else:
            for base in [os.path.join(paths.ANIM, 'ref_frames', d)] + ([os.path.join(paths.SHARED, 'anim', 'ref_frames', d)] if paths.SHARED else []):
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


def clear_pictures(shots):
    """Takes the pictures the game wrote in an earlier run out of a folder. Whatever else is in it stays."""
    for f in os.listdir(shots) if os.path.isdir(shots) else []:
        if re.fullmatch(r'frame_\d+\.png', f):
            os.remove(os.path.join(shots, f))


def play(game_root, seq, shots, num, more=(), env=None):
    """Runs the game by script on its own virtual display; returns what it printed. A display that would not
    start (the number still taken by the run before) is tried again under another number."""
    os.makedirs(shots, exist_ok=True); text = ''
    for attempt in range(4):
        r = subprocess.run(['xvfb-run', '-n', str(num + 40 * attempt), os.path.join(game_root, 'build', 'tumbling_game'), '--live', '--free', '--seq', seq, '--shots', shots, *more],
                           cwd=game_root, capture_output=True, text=True, timeout=600, env=dict(os.environ, **(env or {})))
        text = r.stdout + r.stderr
        if ELEMENT.search(text):
            break
        time.sleep(1.0)
    return text


def close_camera(game_root, seq, script, shots, num, path):
    """Writes a camera path for the game's --cam-file that stands where its side camera stands and keeps his centre
    of mass in the middle of the picture at one scale, so that the sheets do not depend on how the game's own
    camera frames a high salto (since 2026-12-23 it tilts and widens there). The path comes from a run without
    pictures with --track-file. False when the build has no such option: then the game's own camera is used."""
    track = path + '.track'
    if os.path.exists(track):
        os.remove(track)
    play(game_root, seq, shots, num + 10, ['--fps', '0', '--track-file', track] + (['--script', script] if script else []))
    if not os.path.exists(track) or os.path.getsize(track) == 0:
        return False
    with open(path, 'w') as f:
        for t, x, y, z in np.loadtxt(track):
            f.write('%.3f %.4f 6.2 %.4f %.4f 0 %.4f %.4f\n' % (t, x - 0.3, z + 0.05, x, z, CAM_FOV))
    return True


def elements(text):
    return [(m.group(1), float(m.group(2)), float(m.group(3)), m.group(4)) for m in ELEMENT.finditer(text)]


def fly_script(keys, takeoff, hold):
    """The keys go down 0.01 s after the feet leave the floor and up `hold` seconds later."""
    ks = [k for k in keys.split('+') if k]
    return ','.join(['%.3f:%s:1' % (takeoff + 0.01, k) for k in ks] + ['%.3f:%s:0' % (takeoff + 0.01 + hold, k) for k in ks]) if hold > 0 else ''


def plan_of(text):
    """'up:0-0.45,shift:0-1.0' -> [(key, down, up)] in seconds after the takeoff (as flycheck.py --plan)."""
    out = []
    for part in text.split(','):
        m = re.fullmatch(r'\s*(\w+)\s*:\s*(-?[\d.]+)-(-?[\d.]+)\s*', part)
        if not m:
            sys.exit('cannot read the key plan "%s" (wanted key:down-up, e.g. shift:0-0.9)' % part)
        out.append((m.group(1), float(m.group(2)), float(m.group(3))))
    return out


def plan_script(plan, takeoff):
    return ','.join('%.3f:%s:%d' % x for x in sorted([(takeoff + 0.01 + a, k, 1) for k, a, b in plan] + [(takeoff + 0.01 + b, k, 0) for k, a, b in plan],
                                                     key=lambda x: (x[0], x[2])))   # at one instant: keys come up before others go down, each in the order written


def plan_words(plan):
    """'Up held 0.45 s, Shift held 1.00 s'; a key that goes down later: 'Shift from 0.40 to 0.80 s'; keys that are
    down before the feet leave the floor: 'Up down before he lands, let go 0.87 s after the takeoff', two of them
    'Up and Shift down before he lands, let go 0.25 and 0.90 s after the takeoff'."""
    early = [(k, b) for k, a, b in plan if a < 0]; words = []
    if early:
        times = ['%.2f' % b for _, b in early]
        words.append('%s down before he lands, let go %s s after the takeoff' % (' and '.join(KEYS[k] for k, _ in early), times[0] if len(set(times)) == 1 else ' and '.join(times)))
    return ', '.join(words + ['%s held %.2f s' % (KEYS[k], b) if abs(a) < 1e-9 else '%s from %.2f to %.2f s' % (KEYS[k], a, b) for k, a, b in plan if a >= 0])


def find_hold(s, game_root, shots, num, seq, takeoff, at=6):
    """For --fly: the hold time that makes the salto the wanted skill. Returns (hold, script, what the game printed,
    its elements, how he landed it), or a sentence when no hold time does. Takes the middle one of the holds the engine itself calls a clean kick-out
    (it says so with TUMBLE_KIN_DEBUG set); an engine that does not say goes by how the pass ended, which is the
    salto's own landing only when it is the last element."""
    keys, want, holds = s['fly']; got = []; wants = (want,) if isinstance(want, str) else tuple(want)      # 'plan': the hold times are key plans
    for tier in (holds if isinstance(holds[0], (list, tuple)) else [holds]):       # several lists: the first one with a hold he lands is used
        mine = []
        for h in tier:
            script = plan_script(plan_of(h), takeoff) if keys == 'plan' else fly_script(keys, takeoff, h)
            text = play(game_root, seq, shots, num, ['--fps', '0'] + (['--script', script] if script else []), env={'TUMBLE_KIN_DEBUG': '1'})
            el = elements(text); out = re.search(r'Free play: (\w+)', text); kick = KICK.findall(text)
            mine.append((h, script, text, el, el[at][0] if len(el) > at else '?', out.group(1) if out else '?', kick[-1] if kick else ''))
        got += mine
        for ok in ([g for g in mine if g[4] in wants and g[6] == 'clean'], [g for g in mine if g[4] in wants and g[5] == 'stuck'], [g for g in mine if g[4] in wants and g[5] in ('stuck', 'landed')]):
            if ok:
                g = ok[len(ok) // 2]
                return g[:4] + ('kick-out %s' % g[6] if g[6] else g[5],)
    return 'no hold time of %s made the salto a %s that he lands. Got: %s' % (KEYS[keys], wants[0].lower(), '; '.join('%s: %s, %s %s' % (g[0] if keys == 'plan' else '%.2f s' % g[0], g[4], g[5], g[6]) for g in got))


def find_pass(s, game_root, shots, num, before='whip', fly=False, n=5):
    """The script that makes this build play the round-off, n whips the player chose (not ones the game filled in
    by itself, which it prints as Missed or Auto), and then the skill (for the whip: one more whip). With five
    whips or more the skill is the last element of the pass; with fewer the game goes on with whips after it.
    before='bhs': the last of the n whips is a back handspring. Returns (script, what the game printed, its
    elements)."""
    text = ''; last = 'whip' if s['key'] == 'whip' else before; at = n + 1
    for whips in (n, n + 1, n - 1, n + 2):
        seq = ','.join(['whip'] * (whips - 1) + [last, 'whip' if s['key'] == 'whip' else 'salto' if fly else s['seq']])
        text = play(game_root, seq, shots, num, ['--fps', '0'])
        el = elements(text)
        names = [e[0] for e in el]
        ok = names[:at] == ['Round-off'] + ['Whip'] * (n - 1) + [BEFORE[last]] and not any(e[3] for e in el[1:at])
        if ok and len(el) > at and (names[at] == 'Whip' if s['key'] == 'whip' else names[at] != 'Whip' and (n < 5 or len(el) == at + 1)):
            return seq, text, [e[:3] for e in el]
    sys.exit('%s: the game did not play round-off, %d whips, a %s, the skill. Its last answer:\n%s' % (s['key'], n - 1, BEFORE[last].lower(), text[-900:]))


def capture(job):
    """Plays the skill's pass; returns what the sheet and the film need to find the game's picture for a real time."""
    s, game_root, work, num, before, fly, n = job; at = n + 1
    real, zero, fl = real_frames(s); shots = os.path.join(work, 'shots_' + s['key']); clear_pictures(shots)
    seq, text, el = find_pass(s, game_root, shots, num, before, fly, n)
    script, held = '', None; out = re.search(r'Free play: (\w+)', text); how = (out.group(1) if out else '?') if n >= 5 else 'the pass goes on'
    if fly:
        found = find_hold(s, game_root, shots, num, seq, el[at][1], at)
        if isinstance(found, str):                    # left out of the sheets and the film, and said so
            cap = dict(key=s['key'], skipped=found); json.dump(cap, open(os.path.join(work, 'cap_%s.json' % s['key']), 'w'))
            return cap
        hold, script, text, el, how = found; el = [e[:3] for e in el]
        held = plan_words(plan_of(hold)) if s['fly'][0] == 'plan' else '%s held' % KEYS[s['fly'][0]] + (' %.2f s' % hold if hold > 0 else '')
    if s['key'] == 'whip':
        g_td = el[2][1] + el[2][2]; ratio = (el[4][1] - el[3][1]) / s['period']
        gmap = ('whip', g_td, ratio); lo, hi = g_td + real[0][1] * ratio, g_td + real[-1][1] * ratio
        info = 'touchdown %.3f s, one whip every %.3f s (filmed: %.2f s)' % (g_td, ratio * s['period'], s['period'])
    else:
        name, gto, gfl = el[at]
        gmap = ('flight', gto, gfl, fl); lo, hi = gto + real[0][1], gto + gfl + real[-1][1] - fl
        info = '%s: takeoff %.3f s, flight %.2f s (filmed: %.2f s), %s' % (name, gto, gfl, fl, how) + (', ' + held if held else '')
    g0 = round(lo - 0.06, 2)
    # without the game's own texts: two of the nine pictures are shown mirrored, and the crop would cut the twist counter
    cam = os.path.join(work, 'cam_%s.txt' % s['key']); own = close_camera(game_root, seq, script, shots, num, cam)
    text = play(game_root, seq, shots, num + 20, ['--fps', '50', '--from', '%.2f' % g0, '--to', '%.2f' % (hi + 0.06), '--size', '%dx%d' % ((CAM_SIZE, CAM_SIZE) if own else (1280, 720)),
                                                  '--cam', '0', '--no-hud'] + (['--cam-file', cam] if own else []) + (['--script', script] if script else []))
    if game_count(shots) < 10:
        sys.exit('%s: the game wrote no pictures into %s:\n%s' % (s['key'], shots, text[-600:]))
    cap = dict(key=s['key'], shots=shots, g0=g0, gmap=gmap, info=info, held=held, gcrop=[0, 0, CAM_SIZE, CAM_SIZE] if own else list(GCROP))
    json.dump(cap, open(os.path.join(work, 'cap_%s.json' % s['key']), 'w'))          # for --reuse
    return cap


def game_time(gmap):
    if gmap[0] == 'whip':
        return lambda t: gmap[1] + t * gmap[2]
    return flight_map(gmap[1], gmap[2], gmap[3])


def as_flown(s, cap, sheet_note=False):
    """Says on the sheet and in the film which keys were held (--fly), and where the game's salto flies longer or
    shorter than the filmed one, that its time in the air is stretched: the sheet's note with both flights, the
    film's in short (the film prints the game's own time on its picture)."""
    if cap.get('held'):
        s = dict(s, game='the game (Space, %s)' % cap['held'])
    g = cap['gmap']
    if g[0] == 'flight' and abs(g[2] / g[3] - 1) > 0.04 and 'stretched' not in s['note']:
        if sheet_note:
            s = dict(s, note="The game's salto flies %.2f s, the filmed one %.2f s: in the air the game's time is stretched so that both land together (its own times are on its pictures).\n" % (g[2], g[3]) + s['note'])
        else:
            s = dict(s, note=s['note'] + STRETCH)
    return s


def make_sheet(job):
    s, cap, frames, out = job
    s = as_flown(s, cap, True)
    real, zero, fl = real_frames(s)
    if s['key'] == 'whip':
        pick = [r for r in real if -0.06 <= r[1] <= 0.56]
    else:
        pick = [r for r in real if -0.11 <= r[1] <= fl + 0.37][::2]
    track = json.load(open(os.path.join(paths.DATA, s['track'])))
    g = cap['gmap']         # a flight that is much longer or shorter than the filmed one: the rows share the point of the flight, not the instant
    sheet(pick, os.path.join(frames, s['dir']), track, s['half'], cap['shots'], cap['g0'], game_time(g), s['title'], out, mirror=s.get('mirror', False),
          note=s['note'], zero=zero, source=s['src'], gcrop=tuple(cap.get('gcrop', GCROP)), game=s.get('game', 'the game'),
          when='at the same point of the flight' if g[0] == 'flight' and abs(g[2] / g[3] - 1) > 0.04 else None)
    return out


def fitted(text, width, sizes):
    """The largest of these letter sizes in which the text is no wider than width (the smallest one if none is)."""
    d = ImageDraw.Draw(Image.new('RGB', (8, 8)))
    return next((f for f in map(font, sizes) if d.textlength(text, font=f) <= width), font(sizes[-1]))


def game_label(text, width):
    """The label over the game's picture in the film, as rows of (y, text, font): one line, or, when a plan of two
    keys is too long for the half picture, two lines broken after a comma, in the largest letters that fit."""
    d = ImageDraw.Draw(Image.new('RGB', (8, 8))); f = font(20)
    if d.textlength(text, font=f) <= width:
        return [(20, text, f)]
    for size in range(18, 12, -1):
        f = font(size)
        parts = [(text[:m.end()].rstrip(), text[m.end():]) for m in re.finditer(', ', text)]
        parts = [(max(d.textlength(a, font=f), d.textlength(b, font=f)), a, b) for a, b in parts]
        if parts and min(parts)[0] <= width:
            _, a, b = min(parts)
            return [(7, a, f), (11 + size, b, f)]
    return [(22, text, fitted(text, width, range(18, 9, -1)))]


def film_frames(job):
    """One skill's frames of the film: real video left, game right; at real speed, then four times slower."""
    s, cap, frames, folder, index = job
    s = as_flown(s, cap)
    real, zero, fl = real_frames(s); ns = [n for n, _ in real]; ts = np.array([t for _, t in real]); gt = game_time(cap['gmap'])
    cen = centres(json.load(open(os.path.join(paths.DATA, s['track']))), ns, steady=True); ng = game_count(cap['shots']); P = 632
    f1, f2, f3 = font(30, True), font(20), font(22, True); count = 0; last = (-1, None); glast = (-1, None)
    label_rows = game_label(s.get('game', 'the game'), 1280 - 652 - 10); f4 = fitted(s['note'], 1280 - 24, range(17, 11, -1))     # a long plan or note: smaller letters, nothing runs off the picture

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
                glast = (k, game_crop(cap['shots'], k, tuple(cap.get('gcrop', GCROP)), P, s.get('mirror', False)))
            F = Image.new('RGB', (1280, 720), (16, 16, 20)); d = ImageDraw.Draw(F); F.paste(last[1], (4, 60)); F.paste(glast[1], (644, 60))
            d.text((12, 12), s['title'], font=f1, fill=(255, 255, 255))
            # after the title, however long it is, and clear of the right picture's label, however long the source is
            d.text((max(36 + int(d.textlength(s['title'], font=f1)), min(330, 580 - int(d.textlength(s['src'], font=f2)))), 20), s['src'], font=f2, fill=(200, 200, 200))
            for y, line, f in label_rows:
                d.text((652, y), line, font=f, fill=(200, 200, 200))
            d.text((1270 - int(d.textlength(label, font=f3)), 64), label, font=f3, fill=(255, 220, 0))     # in the picture's corner: a plan of two keys fills the header
            d.text((12, 66), '%+.2f s from %s' % (tau, zero), font=f2, fill=(255, 255, 0)); d.text((12, 696), s['note'], font=f4, fill=(200, 200, 200))
            d.text((652, 66), '%+.2f s' % (gt(tau) - gt(0.0)), font=f2, fill=(255, 255, 0))      # the game's own time: its flight can be longer or shorter
            save(F); tau += 0.04 / slow
        for _ in range(8 if slow == 1 else 12):                 # a short hold after each pass
            save(F)
    return count


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('game_root'); ap.add_argument('out_dir'); ap.add_argument('--tag', default='game'); ap.add_argument('--only')
    ap.add_argument('--no-film', action='store_true'); ap.add_argument('--frames', default='/tmp/tumble_frames'); ap.add_argument('--before', default='whip', choices=sorted(BEFORE)); ap.add_argument('--fly', action='store_true'); ap.add_argument('--reuse', action='store_true'); ap.add_argument('--whips', type=int, default=6)
    ap.add_argument('--uploads', default=os.environ.get('TUMBLE_UPLOADS', '')); ap.add_argument('--work', default='/tmp/realvsgame'); ap.add_argument('--jobs', type=int, default=3)
    a = ap.parse_args()
    skills = [s for s in SKILLS if (not a.only or s['key'] in a.only.split(',')) and (not a.fly or 'fly' in s)]
    if a.before == 'bhs':                                   # said on the sheets and in the film
        skills = [s if s['key'] == 'whip' else dict(s, game='the game out of a handspring', note=s['note'].replace('punched out of a whip', 'punched out of a handspring')) for s in skills]
    if a.fly:                                               # the salto has one takeoff for all of them, and it is a high one
        skills = [dict(s, note=s['note'].replace("The game's %s is punched out of a whip and flies longer" % s['title'].split()[-1], "The game's salto is punched out of a whip and flies longer")) for s in skills]
    if a.whips < 5:                                         # the skill is not the last element: say what follows it
        skills = [s if s['key'] == 'whip' else dict(s, note={SOFT: SOFT_ON, LEAN: LEAN_ON}.get(s['note'], s['note'] + ON)) for s in skills]
    os.makedirs(a.out_dir, exist_ok=True); os.makedirs(a.work, exist_ok=True); ensure_frames(a.frames, a.uploads)
    kept = [os.path.join(a.work, 'cap_%s.json' % s['key']) for s in skills]
    if a.reuse and all(os.path.exists(k) for k in kept):
        caps = [json.load(open(k)) for k in kept]
    else:
        with ThreadPoolExecutor(a.jobs) as ex:
            # the whip's own pass stays one of six whips: its sheet shows the second to the fourth of them
            caps = list(ex.map(capture, [(s, os.path.abspath(a.game_root), a.work, 150 + i, a.before, a.fly, min(a.whips, 5) if s['key'] == 'whip' else a.whips) for i, s in enumerate(skills)]))
    for c in caps:
        print('%-18s %s' % (c['key'], 'left out: ' + c['skipped'] if c.get('skipped') else c['info']))
    skills, caps = [s for s, c in zip(skills, caps) if not c.get('skipped')], [c for c in caps if not c.get('skipped')]
    with ProcessPoolExecutor(a.jobs) as ex:
        for out in ex.map(make_sheet, [(s, c, a.frames, os.path.join(a.out_dir, 'real_vs_game_%s_%s.jpg' % (s['key'], a.tag))) for s, c in zip(skills, caps)]):
            print(out)
        if not a.no_film:
            mp4 = os.path.join(a.out_dir, 'real_vs_game_%s.mp4' % a.tag)
            with tempfile.TemporaryDirectory(prefix='film_', dir=a.work) as folder:
                n = sum(ex.map(film_frames, [(s, c, a.frames, folder, i) for i, (s, c) in enumerate(zip(skills, caps))]))
                subprocess.run(['ffmpeg', '-v', 'error', '-y', '-framerate', '25', '-pattern_type', 'glob', '-i', os.path.join(folder, '*.jpg'), '-c:v', 'libx264', '-pix_fmt', 'yuv420p',
                                '-crf', '22', '-movflags', '+faststart', mp4], check=True)
            print('%s  (%d frames, %.0f s)' % (mp4, n, n / 25.0))


if __name__ == '__main__':
    main()
