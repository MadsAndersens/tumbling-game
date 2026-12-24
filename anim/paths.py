"""Where the pipeline finds its files. Everything hangs off the folder this file is in:

    <root>/anim/        this folder: the builders, tools/, render/, data/ (tracks and 3D results they read), out/
    <root>/clips/       the published clips (JSON), with review/ and reference/
    <root>/figure/out/  skeleton.json of the game figure
    <root>/poser/web/   the pose tool's web folder; the renderer draws the figure with it

When this folder is a scratch copy without those neighbours, TUMBLE_SHARED names a second root with the same
layout, tried after this one.
Environment variables move single places: TUMBLE_CLIPS, TUMBLE_SKELETON, TUMBLE_POSER_WEB, TUMBLE_ANIM_DATA,
TUMBLE_ANIM_OUT."""
import os

ANIM = os.path.dirname(os.path.abspath(__file__)) + '/'
ROOT = os.path.dirname(ANIM.rstrip('/')) + '/'
SHARED = os.environ.get('TUMBLE_SHARED', '')
if SHARED and not SHARED.endswith('/'):
    SHARED += '/'


def _place(var, rel):
    if os.environ.get(var):
        return os.environ[var]
    for base in (ROOT, SHARED):
        if base and os.path.exists(base + rel):
            return base + rel
    return ROOT + rel


def _dir(p):
    return p if p.endswith('/') else p + '/'


CLIPS = _dir(_place('TUMBLE_CLIPS', 'clips'))
POSER_WEB = _dir(_place('TUMBLE_POSER_WEB', 'poser/web'))
SKELETON = _place('TUMBLE_SKELETON', 'figure/out/skeleton.json')
DATA = _dir(os.environ.get('TUMBLE_ANIM_DATA', ANIM + 'data'))
OUT = _dir(os.environ.get('TUMBLE_ANIM_OUT', ANIM + 'out'))
RENDER = ANIM + 'render/render_clip.mjs'
os.makedirs(OUT + 'sheets', exist_ok=True)      # builders write clips to out/ and their fit plots to out/sheets/
