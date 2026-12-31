#!/usr/bin/env python3
"""Film of clips played one after the other on the game figure, one or more chains side by side:

    joinfilm.py out.mp4 --panel "into a whip" a.json b.json c.json --panel "short" a.json d.json e.json
                [--size 480x600] [--pxm 140] [--yaw 195] [--floor-row 560] [--slow 0.25] [--repeat 2] [--hold 0.4]

Each clip is shifted so that its first pelvis position continues the last one of the clip before. The panels start
together; a shorter chain holds its last frame. The film plays `repeat` times at normal speed, then once at
`slow` speed. The camera follows the figure along the track and keeps the floor on one row."""
import sys, os, json, subprocess, tempfile, shutil
import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from joinsheet import chain

RENDER = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'render', 'render_clip.mjs')
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'


def opt(name, default):
    return type(default)(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


if __name__ == '__main__':
    a = sys.argv[1:]
    out = os.path.abspath(a[0])
    panels = []
    i = 1
    while i < len(a):
        if a[i] == '--panel':
            panels.append([a[i + 1], []]); i += 2
        elif a[i].startswith('--'):
            i += 1 if a[i] == '--keep' else 2
        else:
            panels[-1][1].append(a[i]); i += 1
    w, h = [int(v) for v in opt('--size', '480x600').split('x')]
    slow, rep, hold = opt('--slow', 0.25), opt('--repeat', 2), opt('--hold', 0.4)
    fps = 50
    sub = int(round(1 / slow / 2))            # rendered frames per film frame at normal speed: slow shows each one twice
    dt = 1.0 / (fps * sub)
    tmp = tempfile.mkdtemp(prefix='jf_')
    jobs = []
    for k, (cap, paths) in enumerate(panels):
        clip, marks, names = chain(paths)
        T = np.array([f['t'] for f in clip['frames']])
        times = np.arange(0, T[-1] + 1e-6, dt)
        json.dump(clip, open('%s/chain%d.json' % (tmp, k), 'w'))
        json.dump([float(t) for t in times], open('%s/times%d.json' % (tmp, k), 'w'))
        cmd = ['node', RENDER, '--clip', '%s/chain%d.json' % (tmp, k), '--out', '%s/p%d' % (tmp, k), '--times-file', '%s/times%d.json' % (tmp, k),
               '--size', '%dx%d' % (w, h), '--pxm', str(opt('--pxm', 140.0)), '--yaw', str(opt('--yaw', 195.0)), '--pitch', '6', '--follow',
               '--sigma', '0.10', '--floor-row', str(opt('--floor-row', h - 40)), '--quality', '0.9']
        jobs.append(dict(cmd=cmd, n=len(times), T=T, names=names, marks=marks, cap=cap, times=times))
    for k in range(0, len(jobs), 2):          # two renderers at a time
        ps = [subprocess.Popen(j['cmd'], stdout=subprocess.DEVNULL) for j in jobs[k:k + 2]]
        for p in ps:
            assert p.wait() == 0
    n = max(j['n'] for j in jobs) + int(round(hold / dt))
    f1, f2 = ImageFont.truetype(FONT, 20), ImageFont.truetype(FONT, 14)
    os.makedirs(tmp + '/film')
    for i in range(n):
        S = Image.new('RGB', (w * len(jobs), h), 'white'); d = ImageDraw.Draw(S)
        for k, j in enumerate(jobs):
            ii = min(i, j['n'] - 1)
            S.paste(Image.open('%s/p%d/f_%04d.jpg' % (tmp, k, ii)), (k * w, 0))
            d.text((k * w + 10, 8), j['cap'], fill=(0, 0, 0), font=f1)
            nm = j['names'][int(np.argmin(np.abs(j['T'] - j['times'][ii])))]
            d.text((k * w + 10, 36), nm, fill=(70, 70, 70), font=f2)
            if k:
                d.line([(k * w, 0), (k * w, h)], fill=(255, 255, 255), width=2)
        S.save('%s/film/a_%05d.jpg' % (tmp, i), quality=90)
    # normal speed: every `sub`-th frame; slow: every frame twice
    lst = []
    for r in range(rep):
        lst += list(range(0, n, sub))
    lst += [i for i in range(n) for _ in (0, 1)]
    with open(tmp + '/list.txt', 'w') as f:
        for i in lst:
            f.write("file 'film/a_%05d.jpg'\nduration %.5f\n" % (i, 1.0 / fps))
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'concat', '-safe', '0', '-i', tmp + '/list.txt', '-vf', 'fps=%d,format=yuv420p' % fps,
                    '-c:v', 'libx264', '-crf', '20', '-movflags', '+faststart', out], check=True, cwd=tmp)
    print(out, '%d panels, %d rendered frames each, %.1f s of film' % (len(jobs), n, len(lst) / fps))
    if '--keep' not in sys.argv:
        shutil.rmtree(tmp)
