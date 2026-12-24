"""Held shapes for the engine's salto as single poses in the engine's joint angles (tumble::Pose, {flex, abd, rot}
per joint): the tight straight wrap for three and four twists, and the pike three ways: as filmed (film_pike), the
deepest fold proposed for a double (double_pike), and the closed pike with the chest on the thighs (tight_pike: in
the engine since 08431f5, found too deep by Mads on 2026-12-23, kept for comparison).

    python3 shapes.py [--out DIR] [--glb figure.glb] [--sheet]

Writes DIR/shapes.json (format tumble-shapes/1), DIR/shapes.txt (the 15 joints of each shape in degrees and
radians, and as lines for the engine's code) and, with --sheet, DIR/shapes.jpg (each shape on the figure from six
sides). DIR is anim/shapes/ unless given; --glb takes another figure than
figure/out/gymnast.glb (shapes.json names the figure its numbers were made with). The comparison row of the
full-full wrap is read from the big-skill clip full_full_layout.json, which is not in the repository: it is left
out unless TUMBLE_SHARED names a folder whose clips/ has it.

What is from film and what is built is said per shape in SHAPES below and repeated in both files. The hands are put
on the figure's own skin (surface.py: the skin of gymnast.glb per segment), and every shape is measured for parts
that pass through each other (depth of the arms' skin inside the trunk, of the chest inside the thighs).
"""
import os, sys, json
import numpy as np
from scipy.optimize import least_squares
from scipy.spatial import ConvexHull
import surface
from tumble_body import Body, S, SEG
from parts import inertia
from paths import ANIM

D2R = np.pi / 180
JOINT = ['-', 'Lumbar', 'Thoracic', 'Neck', 'ShoulderL', 'ElbowL', 'WristL', 'ShoulderR', 'ElbowR', 'WristR', 'HipL', 'KneeL', 'AnkleL',
         'HipR', 'KneeR', 'AnkleR']


class Skin:
    """The figure's skin per segment with a test for points inside a segment: the segment is cut into 1 cm slices
    along its long axis and a point counts as inside when it lies in the convex outline of its slice."""

    def __init__(self, glb=None):
        if glb:
            surface.GLB = glb
            surface.CACHE = os.path.splitext(glb)[0] + '_surface.npz'
        self.sf = surface.Surface()
        self.pts = self.sf.pts
        self.slices = {}

    def _slices(self, seg):
        if seg not in self.slices:
            p = self.pts[seg]
            z0 = float(p[:, 2].min())
            out = []
            for k in range(int(np.ceil((p[:, 2].max() - z0) / 0.01)) + 1):
                m = np.abs(p[:, 2] - (z0 + 0.01 * k)) < 0.012
                eq = None
                if m.sum() >= 8:
                    try:
                        eq = ConvexHull(p[m, :2]).equations
                    except Exception:
                        eq = None
                out.append(eq)
            self.slices[seg] = (z0, out)
        return self.slices[seg]

    def depth(self, R, o, seg, pts):
        """How deep (m, > 0 inside) each world point lies inside segment `seg`; negative outside."""
        q = (np.asarray(pts) - o[seg]) @ R[seg]
        z0, sl = self._slices(seg)
        k = np.round((q[:, 2] - z0) / 0.01).astype(int)
        d = np.full(len(q), -1.0)
        for kk in np.unique(k):
            if kk < 0 or kk >= len(sl) or sl[kk] is None:
                continue
            m = k == kk
            eq = sl[kk]
            d[m] = (-(q[m, :2] @ eq[:, :2].T + eq[:, 2])).min(1)
        return d

    def world(self, R, o, seg):
        return self.sf.world(R, o, seg)

    def through(self, body, a, pairs):
        """Deepest point of segment A inside segment B for each pair of names: {(A, B): m} (0 when nothing is inside)."""
        R, o = body.fk(np.zeros(3), [1, 0, 0, 0], np.asarray(a, float))
        out = {}
        for A, B in pairs:
            d = self.depth(R, o, S[B], self.world(R, o, S[A]))
            out[(A, B)] = float(max(0.0, d.max()))
        return out

    def front(self, seg, y, z, band=0.012, body=None):
        """Skin point at the front (+x) of a segment at the local (y, z): (point, outward normal in the x-z plane).
        For the thorax the skin of the abdomen counts too (with a straight spine): the lower chest's front belongs
        to it."""
        p = self.pts[seg]
        if seg == S['thorax'] and body is not None:
            p = np.vstack([p, self.pts[S['abdomen']] - body.joint[S['thorax']]])

        def xf(zz):
            m = (np.abs(p[:, 2] - zz) < band) & (np.abs(p[:, 1] - y) < band)
            return float(p[m, 0].max()) if m.sum() else None
        x, a, b = xf(z), xf(z - 0.02), xf(z + 0.02)
        if x is None:
            raise ValueError('no skin at y %.3f z %.3f of %s' % (y, z, SEG[seg]))
        slope = (b - a) / 0.04 if a is not None and b is not None else 0.0
        n = np.array([1.0, 0.0, -slope])
        return np.array([x, y, z]), n / np.linalg.norm(n)


def arm_ik(body, a, side, target, x0, normal=None, elbow=None, w_elbow=0.3, w_face=0.15, w_reg=0.01, max_elbow=145.0,
           skin=None, clear=(), allow=(0.008, 0.02), w_clear=4.0, wrist=50.0, straight=None):
    """Angles of one arm (shoulder flex, abd, rot, elbow flex, forearm turn, wrist flex) that put its palm point on
    target(R, o) (world point for the pose's own frames). x0: where to start, degrees (five or six numbers).
    normal(R, o): direction the back of the hand should face (the palm faces the other way, onto the body).
    elbow(R, o): where the elbow should be, weighted by w_elbow.
    clear: names of segments the hand's and forearm's skin must stay out of; allow: how deep (m) the hand and the
    forearm may press into them (muscle gives a little; the upper arm is not tested: its skin overlaps the
    shoulder's in any pose). wrist: how far the wrist may bend either way (deg).
    straight: (deg, weight) keeps the elbow off its stop. A target just out of reach is otherwise met with a locked
    elbow, and a locked elbow leaves its stop at once when the target comes nearer (the bend goes with the square
    root of the distance). With it the hand stays short of such a target by a few millimetres more, and the elbow
    keeps about `deg` of bend and moves smoothly.
    Returns the new a and the remaining distance (m)."""
    a = np.array(a, float).copy()
    iu, ie, ih = S['upperarm_' + side], S['forearm_' + side], S['hand_' + side]
    x0 = np.asarray(list(x0) + [0.0] * (6 - len(x0)), float) * D2R
    own = [(i, skin.pts[i][::max(1, len(skin.pts[i]) // 140)], al) for i, al in ((ih, allow[0]), (ie, allow[1]))] if skin is not None and clear else []

    def put(x):
        b = a.copy()
        b[iu] = x[:3]
        b[ie, 0] = x[3]
        b[ie, 2] = x[4]
        b[ih, 0] = x[5]
        return b

    def res(x):
        R, o = body.fk(np.zeros(3), [1, 0, 0, 0], put(x))
        r = list(body.contact(R, o, 'palm_' + side) - target(R, o))
        if elbow is not None:
            r += list(w_elbow * (o[ie] - elbow(R, o)))
        if normal is not None:
            r += list(w_face * (R[ih][:, 0] + normal(R, o)))          # hand +x is the palm's own normal
        for i, p, al in own:
            w = o[i] + p @ R[i].T
            d = np.zeros(len(w))
            for c in clear:
                d = np.maximum(d, skin.depth(R, o, S[c], w) - al)
            r += list(w_clear * np.sort(d)[-12:])                      # the twelve deepest points of each part
        if straight is not None:
            r.append(straight[1] * np.exp(-x[3] / (straight[0] * D2R)))
        return np.array(r + list(w_reg * (x - x0)))

    lo = np.array([-60, -30, -100, 0, -175, -wrist - 1e-3]) * D2R
    hi = np.array([200, 120, 100, max_elbow, 5, wrist + 1e-3]) * D2R
    s = least_squares(res, np.clip(x0, lo + 1e-3, hi - 1e-3), bounds=(lo, hi), diff_step=1e-3)
    b = put(s.x)
    R, o = body.fk(np.zeros(3), [1, 0, 0, 0], b)
    return b, float(np.linalg.norm(body.contact(R, o, 'palm_' + side) - target(R, o)))


def on_segment(body, skin, seg, y, z, off):
    """Target and facing for a palm laid on the front skin of segment `seg` at its local (y, z), `off` m off the skin."""
    q, n = skin.front(S[seg], y, z, body=body)

    def target(R, o):
        return o[S[seg]] + R[S[seg]] @ (q + off * n)

    def normal(R, o):
        return R[S[seg]] @ n
    return target, normal


def local_point(seg, p):
    def f(R, o):
        return o[S[seg]] + R[S[seg]] @ np.asarray(p, float)
    return f


def base(lumbar=0.0, thoracic=0.0, neck=0.0, hip=0.0, knee=0.0, ankle=48.0, neck_turn=0.0):
    a = np.zeros((16, 3))
    a[S['abdomen'], 0] = lumbar * D2R
    a[S['thorax'], 0] = thoracic * D2R
    a[S['head']] = [neck * D2R, 0, neck_turn * D2R]
    for s in 'lr':
        a[S['thigh_' + s], 0] = hip * D2R
        a[S['shank_' + s], 0] = knee * D2R
        a[S['foot_' + s], 0] = ankle * D2R
    return a


# ------------------------------------------------------------------------------------------------- the two shapes
def mirror_arm(a, src='l', dst='r'):
    """Give one arm the other's angles (the engine's arm angles read the same on both sides)."""
    a = np.array(a, float).copy()
    for sg in ('upperarm_', 'forearm_', 'hand_'):
        a[S[sg + dst]] = a[S[sg + src]]
    return a


def tight_wrap(body, skin, off=0.030, palm=(0.060, 0.100), elbow=(0.055, 0.200, -0.120), w_elbow=0.6, allow=(0.02, 0.02)):
    """Straight body, both forearms folded up onto the chest with the palms on the upper chest side by side and
    the elbows down in front of the ribs. palm: where the left palm lies on the chest, (y, z) in the thorax's own
    frame (m); elbow: where the left elbow is held, in the same frame. The right arm mirrors the left."""
    a = base(lumbar=1.0, thoracic=2.0, neck=-4.0, hip=3.0, knee=0.0)
    t, n = on_segment(body, skin, 'thorax', palm[0], palm[1], off)
    a, miss = arm_ik(body, a, 'l', t, x0=[15, 8, -45, 138, -65, 20], normal=n, elbow=local_point('thorax', elbow), w_elbow=w_elbow, skin=skin,
                     clear=('thorax', 'abdomen', 'head'), allow=allow)
    return mirror_arm(a), dict(palm_l=miss, palm_r=miss)


def tight_pike(body, skin, hip=121.5, lumbar=33.0, thoracic=22.0, neck=4.0, knee=2.0, grip=(0.22, 0.040, -0.060), off=0.022, elbow=None,
               w_elbow=0.3, x0=(60, 25, -40, 80, -60), allow=(0.02, 0.02)):
    """Legs straight and together, trunk folded until the chest meets the thighs (on the figure's skin that is at
    hips 121, lower back 33, upper back 22 deg: chest_gap() below), arms down the outside of the legs with the
    hands on the back of the calves under the knees (grip: fraction from knee to ankle, m to the outside, m to the
    front of the shank's axis). elbow: where the left elbow is held, in the left shank's frame. The right arm
    mirrors the left."""
    a = base(lumbar=lumbar, thoracic=thoracic, neck=neck, hip=hip, knee=knee)
    ik, ia = S['shank_l'], S['foot_l']

    def away(R):
        v = 0.6 * R[ik][:, 1] - R[ik][:, 0]                           # off the back of the calf, a little to the outside
        return v / np.linalg.norm(v)

    def target(R, o):
        return o[ik] + grip[0] * (o[ia] - o[ik]) + grip[1] * R[ik][:, 1] + grip[2] * R[ik][:, 0] + off * away(R)

    def normal(R, o):
        return away(R)
    a, miss = arm_ik(body, a, 'l', target, x0=list(x0), normal=normal, elbow=local_point('shank_l', elbow) if elbow is not None else None,
                     w_elbow=w_elbow, skin=skin, clear=('thigh_l', 'shank_l', 'thorax', 'abdomen', 'pelvis'), allow=allow)
    return mirror_arm(a), dict(palm_l=miss, palm_r=miss)


def chest_gap(body, skin, a):
    """Smallest distance (m) from the skin of the chest and of the head to the skin of the legs."""
    from scipy.spatial import cKDTree
    R, o = body.fk(np.zeros(3), [1, 0, 0, 0], np.asarray(a, float))
    legs = cKDTree(np.vstack([skin.world(R, o, S[n]) for n in ('thigh_l', 'thigh_r', 'shank_l', 'shank_r')]))
    return {n: float(legs.query(skin.world(R, o, S[n]))[0].min()) for n in ('thorax', 'head')}


def film_pike(body, skin):
    """The pike as filmed, at its tightest: the fold of the clip back_pike 0.425 s after its takeoff (hips 98, lower
    back 31, upper back 4 deg, head back 22 deg), with straighter knees than the film's (5 deg, there 14) and the
    hands on the calves just under the knees."""
    return tight_pike(body, skin, hip=98.0, lumbar=31.0, thoracic=4.0, neck=-22.0, knee=5.0, grip=(0.10, 0.040, -0.060))


def double_pike(body, skin):
    """Between the filmed pike and the closed one, as the deepest fold of a double pike: chosen so that the shape
    alone turns like the filmed double back tuck. No piked double is on film."""
    return tight_pike(body, skin, hip=110.0, lumbar=32.0, thoracic=10.0, neck=-12.0, knee=3.0, grip=(0.16, 0.040, -0.060))


def fold(body, a):
    """How far a pike is folded, measured as in a side-on film: the angle at the hips between the line to the
    shoulders and the line to the knees (deg; 180 = straight), and the distance from the middle of the head to the
    knees in m and in thigh lengths (hip to knee)."""
    R, o = body.fk(np.zeros(3), [1, 0, 0, 0], np.asarray(a, float))
    mid = lambda n: 0.5 * (o[S[n + '_l']] + o[S[n + '_r']])
    sho, hip, knee = mid('upperarm'), mid('thigh'), mid('shank')
    head = o[S['head']] + R[S['head']] @ body.comL[S['head']]
    u, v = sho - hip, knee - hip
    return dict(trunk_to_thighs_deg=float(np.degrees(np.arccos(np.clip(u @ v / np.linalg.norm(u) / np.linalg.norm(v), -1, 1)))),
                head_to_knees_m=float(np.linalg.norm(head - knee)), head_to_knees_thighs=float(np.linalg.norm(head - knee) / np.linalg.norm(v)))


PIKE_PAIRS = [('thorax', 'thigh_l'), ('thorax', 'thigh_r'), ('head', 'thigh_l'), ('head', 'shank_l'), ('hand_l', 'thigh_l'), ('hand_l', 'shank_l'),
              ('hand_r', 'thigh_r'), ('hand_r', 'shank_r'), ('forearm_l', 'thigh_l'), ('forearm_l', 'shank_l'), ('forearm_l', 'thorax'),
              ('upperarm_l', 'thigh_l')]
PIKES = ('film_pike', 'double_pike', 'tight_pike')
ARMS_TRUNK = [('hand_l', 'thorax'), ('hand_r', 'thorax'), ('forearm_l', 'thorax'), ('forearm_r', 'thorax'), ('forearm_l', 'abdomen'),
              ('forearm_r', 'abdomen'), ('hand_l', 'head'), ('hand_r', 'head'), ('hand_l', 'hand_r')]
SHAPES = dict(
    tight_wrap=dict(
        build=tight_wrap,
        what='straight body, both forearms folded up onto the chest with the palms side by side on the upper chest and the elbows down by the '
             'ribs: the wrap for three and four twists',
        film="Arms: the Worlds 2026 broadcast (men's tumbling final). The close slow replay from the end of the track at 75.9-76.4 s shows "
             "the twist starting with one arm dropped straight down the side and the other bent on the chest, then both forearms folded on "
             "the chest; the rear replay at 113.4-113.6 s (the straight full-full) shows fists on the upper chest with the elbows down by "
             "the ribs. Body line: Mads's 2/1 twist video at its fastest twist (0.42-0.64 s after takeoff), straight within 2 deg.",
        built='No triple or quadruple twist is in the films, so this is the filmed fold pulled as tight as the figure allows: the elbows held in '
              'by the ribs (9-12 deg out; the full-full wrap of the clips holds them 29 deg out), the palms laid on the skin of the chest '
              '(they may press 2 cm in), the wrists bent to lie flat. The same on both sides.',
        pairs=ARMS_TRUNK),
    film_pike=dict(
        build=film_pike,
        what='the pike as filmed, at its tightest: legs together, trunk 58 deg from the thighs, head up and well clear of the knees, hands on the '
             'legs just under the knees',
        film="Mads's pike video ('Baglaens salto', standing back pike, frames 225-227 at 25 a second). In the video's own side view (2D track) "
             "the trunk is 56 to 65 deg from the thighs and the middle of the head 1.34 to 1.36 thigh lengths from the knees; the clip made "
             "from it (back_pike, 0.425 s after its takeoff) has hips 98, lower back 31, upper back 4 deg and the head 22 deg back.",
        built='Knees 5 deg bent (14 in the film), feet pointed, hands placed on the calves just under the knees by the arm solver.',
        pairs=PIKE_PAIRS),
    double_pike=dict(
        build=double_pike,
        what='the deepest fold proposed for a double pike: between the filmed pike and the closed one, head still clear of the knees',
        film="None: no piked double is on film. The end skills in the Worlds 2026 broadcast's close replays are open tucks (34-36 s and 76-79 s: "
             "knees near 90 deg; in 3D the head stays 1.3 to 1.5 thigh lengths from the knees) or straight.",
        built='Hips 110, lower back 32, upper back 10 deg, head 12 deg back, knees 3 deg: chosen so that the shape alone turns like the filmed '
              'double back tuck (same somersault inertia within 1 percent). A guess, to be judged by eye.',
        pairs=PIKE_PAIRS),
    tight_pike=dict(
        build=tight_pike,
        what='the closed pike: legs straight and together, chest on the thighs, hands holding the back of the calves under the knees. In the '
             'engine since 08431f5 (closedPike); found too deep by Mads on 2026-12-23 (head too close to the knees), kept for comparison',
        film="Mads's pike video ('Baglaens salto', standing back pike, 8.0-10.1 s) for the order of the fold (hips first, a round lower back) "
             "and for the hands on the back of the legs. No piked double was found in the Worlds broadcast.",
        built='Folded on from the filmed standing pike (hips 98, lower back 30 deg, knees bent 14 deg there) to where the chest meets the thighs '
              "on the figure's skin: the hand-made fold of engine 9e8cbcf is already there (6 mm between chest and thighs), so the fold is "
              'that one. New here: knees straight, feet pointed, the hands placed on the calves under the knees by the arm solver (in the '
              'hand-made pose they hang below the legs), elbows close to the legs.',
        pairs=PIKE_PAIRS))


def engine_pike():
    """closedPike() of engine 9e8cbcf (code/src/skills.cpp), on a straight body with the arms' other angles at zero."""
    a = base(lumbar=0.58 / D2R, thoracic=0.38 / D2R, neck=0.05 / D2R, hip=2.12 / D2R, knee=0.08 / D2R, ankle=48.0)
    for s in 'lr':
        a[S['upperarm_' + s]] = [1.05, 0.30, -0.9]
        a[S['forearm_' + s], 0] = 1.35
    return a


def clip_pose(name, t):
    """Joint angles of a clip t seconds after its takeoff (repo clips, else those under TUMBLE_SHARED)."""
    from paths import CLIPS, SHARED
    for d in [CLIPS] + ([SHARED + 'clips/'] if SHARED else []):
        p = os.path.join(d, name + '.json')
        if os.path.exists(p):
            c = json.load(open(p))
            return np.array(c['frames'][int(round((c['events']['takeoff'] + t) / c['dt']))]['a'])
    return None


def describe(body, skin, name, a, miss):
    sh = SHAPES[name]
    Iy, Iz = inertia(body, a)
    thr = skin.through(body, a, sh['pairs'])
    extra = dict(skin_gap_to_legs_m={k: round(v, 4) for k, v in chest_gap(body, skin, a).items()},
                 fold={k: round(v, 3) for k, v in fold(body, a).items()}) if name in PIKES else {}
    return dict(what=sh['what'], film=sh['film'], built=sh['built'], a=[[round(float(v), 5) for v in r] for r in a], **extra,
                joints={JOINT[i]: [round(float(v), 5) for v in a[i]] for i in range(1, 16)},
                inertia=dict(somersault=round(Iy, 4), twist=round(Iz, 4)),
                palm_off_target_m={k: round(v, 4) for k, v in miss.items()},
                through_m={'%s in %s' % k: round(v, 4) for k, v in thr.items()})


def text(doc):
    out = ['Shapes for the salto, made by anim/shapes.py. Angles are tumble::Pose {flex, abd, rot} per joint, degrees first, radians after.', '']
    for name, d in doc['shapes'].items():
        out += [name + ': ' + d['what'], '  From film: ' + d['film'], '  Built: ' + d['built'],
                '  Inertia about the somersault axis %.2f kg m2, about the long axis %.3f kg m2.' % (d['inertia']['somersault'], d['inertia']['twist'])]
        out += ['  %-10s %7.1f %7.1f %7.1f      %8.4f %8.4f %8.4f' % (j, *np.degrees(v), *v) for j, v in d['joints'].items()]
        if 'fold' in d:
            out += ['  Trunk %.0f deg from the thighs, middle of the head %.0f cm (%.2f thigh lengths) from the knees.'
                    % (d['fold']['trunk_to_thighs_deg'], 100 * d['fold']['head_to_knees_m'], d['fold']['head_to_knees_thighs'])]
        if 'skin_gap_to_legs_m' in d:
            out += ['  Skin of the chest %.0f mm and of the head %.0f mm from the skin of the legs.' % tuple(1000 * d['skin_gap_to_legs_m'][k] for k in ('thorax', 'head'))]
        deep = {k: v for k, v in d['through_m'].items() if v > 0.004}
        out += ['  Skin of one part inside another by more than 4 mm (rigid skin per segment; muscle on muscle gives about 2 cm): '
                + (', '.join('%s %.0f mm' % (k, 1000 * v) for k, v in deep.items()) or 'none'),
                '  For the engine (Pose q; the right side takes the same numbers as the left):']
        out += ['    q[%s] = {%.4f, %.4f, %.4f};' % (j, *v) for j, v in d['joints'].items() if not j.endswith('R')] + ['']
    out += ['For comparison (same body, same measure):'] + ['  %-34s somersault %5.2f  long axis %.3f' % (k, *v) for k, v in doc['compare'].items()]
    return '\n'.join(out) + '\n'


def main():
    def opt(k, d=None):
        return sys.argv[sys.argv.index(k) + 1] if k in sys.argv else d
    out = opt('--out', os.path.join(ANIM, 'shapes'))
    body, skin = Body(), Skin(opt('--glb'))
    doc = dict(format='tumble-shapes/1', made_by='anim/shapes.py',
               units='rad; a = tumble::Pose {flex, abd, rot} per segment in Seg order (row 0, the pelvis, is unused); joints = the same by joint name',
               seg=SEG, direction="the wrap is for a twist to the athlete's left (as all clips twist); for the other way swap the arms", shapes={}, compare={})
    for name, sh in SHAPES.items():
        a, miss = sh['build'](body, skin)
        doc['shapes'][name] = describe(body, skin, name, a, miss)
    doc['compare'] = compare(body)
    import hashlib
    doc['figure'] = dict(glb=os.path.basename(surface.GLB), bytes=os.path.getsize(surface.GLB), sha256=hashlib.sha256(open(surface.GLB, 'rb').read()).hexdigest()[:16])
    os.makedirs(out, exist_ok=True)
    json.dump(doc, open(os.path.join(out, 'shapes.json'), 'w'), indent=1)
    open(os.path.join(out, 'shapes.txt'), 'w').write(text(doc))
    print(text(doc))
    if '--sheet' in sys.argv:
        sheet(doc, os.path.join(out, 'shapes.jpg'))
        print(os.path.join(out, 'shapes.jpg'))


def compare(body):
    """Inertia of the shapes the engine uses now, from the clips (where they are at hand) and its hand-made pike."""
    out = {'standing straight, arms down': inertia(body, np.zeros((16, 3)))}
    for label, name, t in (('full-full wrap (clip at 0.40 s)', 'full_full_layout', 0.40), ("Mads's 2/1 wrap (clip at 0.50 s)", 'double_full', 0.50),
                           ('double layout (clip at 0.40 s)', 'double_layout', 0.40), ("Mads's standing pike (clip at 0.42 s)", 'back_pike', 0.42),
                           ('double back tuck (clip at 0.50 s)', 'double_back_tuck', 0.50), ('triple back tuck (clip at 0.60 s)', 'triple_back_tuck', 0.60)):
        a = clip_pose(name, t)
        if a is not None:
            out[label] = inertia(body, a)
    out["engine 9e8cbcf's hand-made pike"] = inertia(body, engine_pike())
    return {k: (round(v[0], 3), round(v[1], 4)) for k, v in out.items()}


def sheet(doc, path, size=440, pxm=330.0):
    """Each shape on the figure from six sides: the wrap over the full-full wrap of the clips, then the three pikes."""
    import subprocess, tempfile
    from PIL import Image, ImageDraw
    from clip import pelvis_quat
    from paths import RENDER
    views = [('left side', 0, 6), ('front', -90, 6), ('right side', 180, 6), ('back', 90, 6), ('from above', -90, 80), ('front, from above', -60, 35)]
    rows = [('tight_wrap', doc['shapes']['tight_wrap']['a']), ('full-full wrap of the clips', clip_pose('full_full_layout', 0.40)),
            ('film_pike (as filmed)', doc['shapes']['film_pike']['a']), ('double_pike (deepest proposed)', doc['shapes']['double_pike']['a']),
            ('tight_pike (engine since 08431f5: too deep)', doc['shapes']['tight_pike']['a'])]
    q = [float(x) for x in pelvis_quat(0.0)]
    out = Image.new('RGB', (size * len(views), size * len(rows)))
    for r, (label, a) in enumerate(rows):
        if a is None:
            continue
        tmp = tempfile.mkdtemp(prefix='shape_')
        fr = [dict(t=i / 120, p=[0, 0, 1.0], q=q, a=np.asarray(a).tolist()) for i in range(2)]
        json.dump(dict(name=label, skill=label, clip=label, format='tumble-skill-clip/1', dt=1 / 120, events=dict(feetDown=0, end=1 / 120), frames=fr),
                  open(tmp + '/c.json', 'w'))
        for k, (view, yaw, pitch) in enumerate(views):
            d = '%s/v%d' % (tmp, k)
            subprocess.run(['node', RENDER, '--clip', tmp + '/c.json', '--out', d, '--times', '0', '--size', '%dx%d' % (size, size),
                            '--pxm', str(pxm), '--yaw', str(yaw), '--pitch', str(pitch), '--cz', '1.15', '--cx', '0'], check=True, capture_output=True)
            im = Image.open(d + '/f_0000.jpg').convert('RGB')
            ImageDraw.Draw(im).text((6, 4), '%s: %s' % (label, view), fill=(255, 255, 0))
            out.paste(im, (k * size, r * size))
    out.save(path, quality=90)


if __name__ == '__main__':
    main()
