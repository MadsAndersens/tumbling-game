#!/usr/bin/env python3
"""Still sheet of a hand-over between clips, on the game figure:
    joinsheet.py out.jpg a.json b.json [c.json ...] [--before 0.3] [--after 0.2] [--step 0.025] [--yaw 195] [--pxm 190] [--cols 10] [--all]
The clips are played one after the other (each shifted so that its first pelvis position continues the last one of
the clip before). Without --all the sheet shows the time around the first join; with --all the whole chain."""
import sys, os, json, subprocess, tempfile
import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
RENDER = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'render', 'render_clip.mjs')


def opt(name, default):
    return type(default)(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


def chain(paths):
    fr, marks, names = [], [], []
    for k, p in enumerate(paths):
        c = json.load(open(p)); F = c['frames']
        nm = os.path.basename(p).replace('.json', '')
        if k == 0:
            sh, ts, sl, tw0 = np.zeros(3), -F[0]['t'], F, 0.0
        else:
            last = fr[-1]
            sh = np.array([last['p'][0] - F[0]['p'][0], last['p'][1] - F[0]['p'][1], 0.0]); ts = last['t'] - F[0]['t']; sl = F[1:]
            marks.append(last['t'])
        for f in sl:
            g = dict(f); g['t'] = round(f['t'] + ts, 5); g['p'] = [float(v) for v in np.array(f['p']) + sh]
            fr.append(g); names.append(nm)
    c0 = json.load(open(paths[0]))
    out = dict(c0); out['frames'] = fr; out['events'] = dict(feetDown=0.0, takeoff=c0['events'].get('takeoff', 0.0), land=fr[-1]['t'])
    return out, marks, names


if __name__ == '__main__':
    args = []
    i = 1
    while i < len(sys.argv):
        if sys.argv[i].startswith('--'):
            i += 1 if sys.argv[i] == '--all' else 2
        else:
            args.append(sys.argv[i]); i += 1
    out, paths = args[0], args[1:]
    clip, marks, names = chain(paths)
    T = np.array([f['t'] for f in clip['frames']])
    step = opt('--step', 0.025)
    if '--all' in sys.argv:
        times = np.arange(0, T[-1] + 1e-6, step)
    else:
        times = np.arange(marks[0] - opt('--before', 0.3), min(T[-1], marks[0] + opt('--after', 0.2)) + 1e-6, step)
    tmp = tempfile.mkdtemp(prefix='js_')
    json.dump(clip, open(tmp + '/chain.json', 'w'))
    size = 360
    cmd = ['node', RENDER, '--clip', tmp + '/chain.json', '--out', tmp + '/fig', '--times', ','.join('%.4f' % t for t in times),
           '--size', '%dx%d' % (size, size), '--pxm', str(opt('--pxm', 150.0)), '--yaw', str(opt('--yaw', 195.0)), '--pitch', '6', '--follow', '--vfollow', '--sigma', '0.08']
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
    cols = opt('--cols', 10); rows = (len(times) + cols - 1) // cols
    S = Image.new('RGB', (cols * size, rows * size), 'white'); d = ImageDraw.Draw(S)
    font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 15)
    for k, t in enumerate(times):
        im = Image.open('%s/fig/f_%04d.jpg' % (tmp, k))
        x, y = (k % cols) * size, (k // cols) * size
        S.paste(im, (x, y))
        j = int(np.argmin(np.abs(T - t)))
        rel = t - marks[0] if marks else t
        d.text((x + 6, y + 4), '%s  %+.3f s' % (names[j][:26], rel), fill=(0, 0, 0), font=font)
    S.save(out, quality=88); print(out, S.size, len(times), 'frames; joins at', np.round(marks, 3))
