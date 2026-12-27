"""Makes clips/trampoline.clip: how he takes off backwards from the flat part of a double mini.
usage: python3 tools/make_bed_clip.py   (from the engine root; then tools/clips2inc.py)

One "feet" phase and nothing else: it stands in for that phase of a salto's own clip
(PassController::clipOf). The angles are read by eye from three passes over a double mini in a
broadcast at 24 frames a second, seen from the side (two of them 1.43 and 1.50 s in the air):
+- 8 degrees, the contact 0.19 to 0.24 s. The first key is the first frame of
double_back_tuck.clip, which is what he comes down for. His centre of mass goes up and down as a
bed that pushes like half a sine moves it; how deep the feet go follows from that (0.3 m; on film
they are seen under the frame of the double mini halfway through)."""
import json, math

T, N = 0.20, 49
IN = -2.6   # m/s he comes down with
# part of the contact: pelvis (+ = leaning back), lumbar, thoracic, neck, shoulder, elbow, hip, knee, ankle (deg)
KEYS = [
    (0.00, -70, 1, -3, 10, 85, 8, 53, 36, -35),
    (0.25, -45, -1, -4, 4, 134, 20, 23, 22, -35),
    (0.50, -22, -5, -5, 0, 164, 16, 1, 13, -33),
    (0.75, -4, -10, -7, -6, 177, 14, -9, 8, -16),
    (1.00, 11, -15, -9, -10, 176, 24, -17, 9, 14),
]


def spline(xs, ys):
    """Natural at the start, at the end as fast as over the last stretch."""
    n = len(xs)
    A = [[0.0] * n for _ in range(n)]
    b = [0.0] * n
    A[0][0], A[0][1] = 2, 1
    b[0] = 3 * (ys[1] - ys[0]) / (xs[1] - xs[0])
    A[-1][-1] = 1
    b[-1] = (ys[-1] - ys[-2]) / (xs[-1] - xs[-2])
    for i in range(1, n - 1):
        h0, h1 = xs[i] - xs[i - 1], xs[i + 1] - xs[i]
        A[i][i - 1], A[i][i], A[i][i + 1] = 1 / h0, 2 / h0 + 2 / h1, 1 / h1
        b[i] = 3 * ((ys[i] - ys[i - 1]) / h0 ** 2 + (ys[i + 1] - ys[i]) / h1 ** 2)
    for i in range(1, n):
        f = A[i][i - 1] / A[i - 1][i - 1]
        A[i] = [a - f * c for a, c in zip(A[i], A[i - 1])]
        b[i] -= f * b[i - 1]
    m = [0.0] * n
    for i in reversed(range(n)):
        m[i] = (b[i] - (A[i][i + 1] * m[i + 1] if i + 1 < n else 0)) / A[i][i]

    def at(x):
        i = max(j for j in range(n - 1) if x >= xs[j])
        h = xs[i + 1] - xs[i]
        u = (x - xs[i]) / h
        return ((2 * u - 3) * u * u + 1) * ys[i] + (3 - 2 * u) * u * u * ys[i + 1] + h * u * (1 - u) * ((1 - u) * m[i] - u * m[i + 1])
    return at


curves = [spline([k[0] for k in KEYS], [k[c] for k in KEYS]) for c in range(1, 10)]
seg = json.load(open('../figure/out/skeleton.json'))['segments']
JOINT = {'abdomen': 1, 'thorax': 2, 'head': 3, 'upperarm': 4, 'forearm': 5, 'thigh': 6, 'shank': 7, 'foot': 8}
FORWARD = {'abdomen': 1, 'thorax': 1, 'head': 1, 'shank': 1, 'foot': 1}   # flexion turns the segment forward (the others backward)


def body(v):
    """Centre of mass and ball of the foot in the plane, from the pelvis: x along the track (he faces -x), z up."""
    where, turn, com, ball = [], [], [0.0, 0.0], None
    for s in seg:
        name = s['name'].split('_')[0]
        if s['parent'] < 0:
            o, a = (0.0, 0.0), v[0]
        else:
            po, pa = where[s['parent']], turn[s['parent']]
            o = place(po, pa, s['jointPos'])
            a = pa - FORWARD.get(name, -1) * (v[JOINT[name]] if name in JOINT else 0)
        where.append(o)
        turn.append(a)
        c = place(o, a, s['com'])
        com = [com[0] + s['mass'] * c[0], com[1] + s['mass'] * c[1]]
        if name == 'foot':
            heel = s['distal'][0] - 0.2581 * 1.68 / 1.741
            ball = place(o, a, [heel + 0.73 * (s['distal'][0] - heel), 0, s['distal'][2]])
    m = sum(s['mass'] for s in seg)
    return (com[0] / m, com[1] / m), ball


def place(o, back, p):
    """A point p of a segment that leans back by that many degrees."""
    a = math.radians(back)
    return (o[0] - p[0] * math.cos(a) + p[2] * math.sin(a), o[1] + p[0] * math.sin(a) + p[2] * math.cos(a))


pose = [[c(i / (N - 1)) for c in curves] for i in range(N)]
flat = [body(v) for v in pose]
rise = (flat[-1][0][1] - flat[-1][1][1]) - (flat[0][0][1] - flat[0][1][1])   # of his centre of mass over his feet, from beginning to end
push = 2 * (rise - IN * T) / T   # speed the bed gives him, less his weight
out = ['tumble-clip/2 trampoline', 'phase feet %.5f %d' % (T, N)]
deepest = 0
for i, v in enumerate(pose):
    u = i / (N - 1)
    com, ball = flat[i]
    z = flat[0][0][1] - flat[0][1][1] + IN * T * u + push * T * 0.5 * (u - math.sin(math.pi * u) / math.pi)
    p = (-ball[0], z - com[1])
    deepest = min(deepest, p[1] + ball[1])
    half = math.radians(v[0]) / 2
    row = [p[0], 0, p[1], 0, math.sin(half), 0, math.cos(half)]
    angles = {'lum': v[1], 'tho': v[2], 'neck': v[3], 'sh': v[4], 'el': v[5], 'wr': 0, 'hip': v[6], 'knee': v[7], 'ank': v[8]}
    row += [0, 0, 0]
    for j in ['lum', 'tho', 'neck', 'sh', 'el', 'wr', 'sh', 'el', 'wr', 'hip', 'knee', 'ank', 'hip', 'knee', 'ank']:
        side = {'sh': 0.12 * u, 'hip': -0.04}.get(j, 0)
        row += [math.radians(angles[j]), side, -1.9 if j == 'el' else 0]
    out.append(' '.join('%.6f' % x for x in row))
open('clips/trampoline.clip', 'w').write('\n'.join(out) + '\n')
print('feet %.2f m deep, he leaves with %.1f m/s' % (-deepest, IN + push))
