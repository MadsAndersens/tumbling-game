#!/usr/bin/env python3
"""Still sheet of one or more clips on the game figure, one row per clip:
    clipsheet.py out.jpg a.json [b.json ...] [--event land] [--before 0.25] [--after 0.3] [--step 0.025]
                 [--yaw 195] [--pxm 150] [--size 360] [--still]
Times run from `before` s ahead of the clip's event to `after` s past it (default event: feetDown, i.e. the whole
clip with --after 9). --still keeps the camera where the pelvis is at the event instead of following the figure."""
import sys, os, json, subprocess, tempfile
import numpy as np
from PIL import Image, ImageDraw, ImageFont

RENDER = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'render', 'render_clip.mjs')


def opt(name, default):
    return type(default)(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


if __name__ == '__main__':
    args, i = [], 1
    while i < len(sys.argv):
        if sys.argv[i].startswith('--'):
            i += 1 if sys.argv[i] == '--still' else 2
        else:
            args.append(sys.argv[i]); i += 1
    out, paths = args[0], args[1:]
    event, step, size = opt('--event', 'feetDown'), opt('--step', 0.025), opt('--size', 360)
    rows = []
    for p in paths:
        c = json.load(open(p)); T = np.array([f['t'] for f in c['frames']])
        te = c['events'].get(event, 0.0)
        times = np.arange(max(T[0], te - opt('--before', 0.0)), min(T[-1], te + opt('--after', 9.0)) + 1e-6, step)
        tmp = tempfile.mkdtemp(prefix='cs_')
        cmd = ['node', RENDER, '--clip', p, '--out', tmp + '/fig', '--times', ','.join('%.4f' % t for t in times), '--size', '%dx%d' % (size, size),
               '--pxm', str(opt('--pxm', 150.0)), '--yaw', str(opt('--yaw', 195.0)), '--pitch', '6', '--sigma', '0.08']
        cmd += [] if '--still' in sys.argv else ['--follow', '--vfollow']
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        rows.append((os.path.basename(p).replace('.json', ''), times - te, ['%s/fig/f_%04d.jpg' % (tmp, k) for k in range(len(times))]))
    cols = max(len(r[1]) for r in rows)
    wrap = opt('--cols', cols); per = (cols + wrap - 1) // wrap
    S = Image.new('RGB', (wrap * size, len(rows) * per * size), 'white'); d = ImageDraw.Draw(S)
    font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 15)
    for r, (nm, rel, files) in enumerate(rows):
        for k, f in enumerate(files):
            x, y = (k % wrap) * size, (r * per + k // wrap) * size
            S.paste(Image.open(f), (x, y))
            d.text((x + 6, y + 4), '%s  %+.3f s' % (nm[:24], rel[k]), fill=(0, 0, 0), font=font)
    S.save(out, quality=88); print(out, S.size)
