#!/usr/bin/env python3
"""The arms' way out to the sides, put into the engine's clip tables.

The clips were traced from films taken from the side. There an arm that points at
the camera only looks short, so they have the direction the arms are seen in and
nothing, or not enough, of how far they are out to the side: from behind he moved
in a corridor as wide as his shoulders. The slow-motion replays of the Worlds 2026
final show him from the end of the track (12.0-15.0, 73.8-75.0 and 111.9-125 s),
and so does the film of the Worlds 2025 team final (last skills at 16, 34, 66, 78,
88, 97, 107, 117, 127 and 138 s). What they show, the same in every athlete:

  whip          arms bent in front of the chest in the middle of the contact, up and
                30 degrees out at the takeoff, 45 to 50 out while he turns over (seen
                from the end that is a level line), along the sides down to the hips,
                and past the thighs to the front again for the landing
  straight      the same at first, then down to his sides
  tuck, pike    arms not over the head: out in a T at the takeoff, elbows bent, and
                from there to the shins; the knees are past 90 degrees 0.1 s after
                the takeoff and the tuck is closed after 0.3 s (some keep the arms
                low all the way)
  coming down   arms out to the sides once more to steady himself

What is seen from the side stays as it was traced, but for the tuck, which is keyed
anew (its arms went up over the head and it closed 0.1 s later than in the films).
The first and the last pose of each clip stay as they are: that is where the clips
are joined.

usage: arms_out.py CLIP_DIR            (all clips there, in place; what is done already stays)
       arms_out.py in.clip out.clip    (one fresh from tools/clip2tab.py; the name says which)
then   clips2inc.py
"""
import glob, math, os, sys

R = math.radians
SH, EL = (4, 7), (5, 8)                 # shoulders and elbows, left and right
LUM, THO, NECK = 1, 2, 3
HIP, KNEE, ANKLE = (10, 13), (11, 14), (12, 15)
FLEX, ABD, ROT = 0, 1, 2


def curve(knots, x):
    """Through the knots (x, y), monotone between them, level before and after."""
    if x <= knots[0][0]: return knots[0][1]
    if x >= knots[-1][0]: return knots[-1][1]
    d = [(b[1] - a[1]) / (b[0] - a[0]) for a, b in zip(knots, knots[1:])]
    m = [d[0]] + [0.0 if p * q <= 0 else 2 * p * q / (p + q) for p, q in zip(d, d[1:])] + [d[-1]]
    for i, (a, b) in enumerate(zip(knots, knots[1:])):
        if x <= b[0]:
            h = b[0] - a[0]; t = (x - a[0]) / h
            return ((2 * t + 1) * (1 - t) ** 2 * a[1] + t * (1 - t) ** 2 * h * m[i]
                    + t * t * (3 - 2 * t) * b[1] + t * t * (t - 1) * h * m[i + 1])


def smooth(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def read(path):
    L = open(path).read().split('\n'); out = [L[0]]; i = 1
    while i < len(L) and L[i].startswith('phase'):
        _, kind, dur, n = L[i].split(); n = int(n)
        out.append([kind, dur, [list(map(float, r.split())) for r in L[i + 1:i + 1 + n]]]); i += 1 + n
    return out


def write(path, c):
    with open(path, 'w') as f:
        f.write(c[0] + '\n')
        for kind, dur, rows in c[1:]:
            f.write('phase %s %s %d\n' % (kind, dur, len(rows)))
            for r in rows: f.write(' '.join('%.6f' % v for v in r) + '\n')


def at(rows, x):
    """The clip's row at x (0 to 1)."""
    y = min(1.0, max(0.0, x)) * (len(rows) - 1); j = min(int(y), len(rows) - 2); f = y - j
    return [a * (1 - f) + b * f for a, b in zip(rows[j], rows[j + 1])]


# --- the ways, in degrees: how far the upper arm is out of the plane of the somersault,
# measured by hand in the replays (sideways distance of the wrist over the length of the
# arm; anim/tools/armspread.py, clips/review/arms_from_the_end.txt). Contacts go over 0
# to 1, a whip's flight too, a salto's over seconds from the takeoff.
SIDE = {   # contact, flight
    'whip': ([(0, 0), (0.4, 5), (0.6, 13), (0.8, 23), (1, 32)],   # (between the second and the third athlete: 13 and 73 to 125 s)
             [(0, 32), (0.05, 37), (0.1, 40), (0.2, 46), (0.3, 47), (0.4, 47), (0.5, 40), (0.6, 31), (0.7, 20), (0.8, 9), (0.9, 2), (1, 0)]),
    'after': ([(0, 0), (0.4, 7), (0.6, 16), (0.8, 25), (1, 35)],  # the whip after a double: 119.0 s
              [(0, 35), (0.05, 40), (0.1, 44), (0.2, 49), (0.3, 50), (0.4, 52), (0.5, 48), (0.6, 36), (0.7, 24), (0.8, 11), (0.9, 3), (1, 0)]),
    'twisted': ([(0, 0), (0.4, 2), (0.6, 12), (0.8, 33), (1, 47)],   # ... and after a full-full: 114.2 s
                [(0, 47), (0.05, 60), (0.1, 63), (0.2, 56), (0.3, 54), (0.4, 44), (0.5, 28), (0.6, 16), (0.7, 8), (0.8, 3), (0.9, 0), (1, 0)]),
    'single': ([(0, 0), (0.4, 6), (0.6, 13), (0.8, 21), (1, 29)],
               [(0, 29), (0.05, 34), (0.1, 38), (0.17, 42), (0.25, 42), (0.35, 38), (0.45, 32), (0.56, 26), (0.65, 0)]),
    'double': ([(0, 0), (0.4, 7), (0.6, 12), (0.8, 18), (1, 24)],   # the double straight: 116.6 s
               [(0, 24), (0.03, 28), (0.06, 32), (0.1, 37), (0.14, 41), (0.18, 39), (0.22, 33), (0.26, 27), (0.3, 20), (0.35, 13), (0.42, 8), (0.5, 8)]),
    'pike': ([(0, 0), (0.4, 7), (0.6, 14), (0.8, 25), (1, 34)],   # a double pike: 88.3 s of the 2025 film
             [(0, 34), (0.05, 40), (0.1, 44), (0.15, 44), (0.2, 39), (0.25, 31), (0.3, 21), (0.36, 10), (0.42, 0)]),
    'twist': ([(0, 0), (0.4, 7), (0.6, 14), (0.8, 23), (1, 30)],   # up, bent, and then wrapped: 112.0 s
              [(0, 30), (0.03, 31), (0.07, 25), (0.11, 13), (0.15, 0)]),
}
BEND = {   # ... and how much further the elbows are bent while the arms come up in front of the chest
    'whip': ([(0, 0), (0.12, 9), (0.3, 27), (0.48, 39), (0.68, 27), (0.88, 9), (1, 5)],
             [(0, 5), (0.3, 6), (0.5, 12), (0.62, 26), (0.76, 20), (0.9, 5), (1, 0)]),
    'salto': [(0, 0), (0.12, 8), (0.3, 20), (0.5, 26), (0.77, 10), (1, 0)],
}
# The side-on track of the whip after a full-full loses the short arm: 0.05 to 0.2 s
# after the takeoff it jumps between 50 and 130 degrees. He goes evenly instead.
LOST = [(0, 85), (0.1, 90), (0.2, 91), (0.3, 82), (0.4, 67), (0.5, 53), (0.6, 47), (0.7, 53), (0.8, 62), (0.9, 74), (1, 94)]
# ... and once more before he comes down, in seconds before the landing
DOWN = [(0, 0), (0.03, 2), (0.08, 12), (0.14, 26), (0.2, 34), (0.27, 33), (0.35, 23), (0.43, 10), (0.5, 0)]

# The tuck from the touchdown (-0.1 s) to 0.15 s after the takeoff, read off the
# triple at 6.5 s (from the side: knees at 90 degrees after 0.11 s, closed after 0.3)
# and the takeoffs from behind. Then the clip's own tuck, earlier than it was. (Until
# 2026-12-24 it was closed after 0.2 s, as in the double at 109.3 s; but that one is
# turned too far.)
TUCK = {
    (HIP, FLEX): [(-0.1, 53), (-0.075, 45), (-0.05, 36), (-0.025, 28), (0, 24), (0.02, 27), (0.04, 34.5), (0.06, 45), (0.08, 55.5), (0.1, 65), (0.12, 72.5), (0.15, 80)],
    (KNEE, FLEX): [(-0.1, 36), (-0.075, 31), (-0.05, 25), (-0.025, 22.5), (0, 28), (0.02, 40), (0.04, 54.5), (0.06, 68.5), (0.08, 80), (0.1, 88.5), (0.12, 95), (0.15, 101)],
    (LUM, FLEX): [(-0.1, 1), (-0.075, -1), (-0.05, -3), (-0.025, -4.5), (0, -5), (0.02, -3.5), (0.04, 0), (0.06, 5), (0.08, 10), (0.1, 14.5), (0.12, 18.5), (0.15, 22.5)],
    (THO, FLEX): [(-0.1, -3), (-0.05, -4), (0, -4), (0.04, -3), (0.08, -1), (0.12, 1.5), (0.15, 3)],
    (SH, FLEX): [(-0.1, 85), (-0.075, 90), (-0.05, 92), (-0.025, 89), (0, 82), (0.03, 72), (0.06, 61), (0.09, 53), (0.12, 50), (0.15, 50)],
    (SH, ABD): [(-0.1, 0), (-0.075, 8), (-0.05, 24), (-0.025, 43), (0, 55), (0.03, 56), (0.06, 49), (0.09, 37), (0.12, 25), (0.15, 14)],
    (SH, ROT): [(-0.1, 0), (0.03, 0), (0.06, -12), (0.09, -34), (0.12, -58), (0.15, -78)],
    (EL, FLEX): [(-0.1, 8), (-0.07, 34), (-0.045, 52), (-0.02, 47), (0, 35), (0.03, 26), (0.06, 21), (0.09, 17), (0.12, 15), (0.15, 20)],
}
TUCKED = [(0.15, 0.27), (0.2, 0.315), (0.3, 0.39), (0.42, 0.48), (0.55, 0.575), (0.68, 0.68)]   # (then as it was at)


# The landing on the mat: feet 25 cm apart, toes and knees turned out a little, arms
# low and out for balance (24.7, 34.6 and 67.9 s of the Worlds 2025 film, from behind).
FEET, TOES = 0.125, R(11)               # half the distance of the ankles, metres; how far the feet point outward
LAND = [(0, 28), (0.06, 35), (0.12, 40), (0.2, 38), (0.35, 30), (0.5, 26), (0.65, 26), (0.88, 27)]
HIP_Y, THIGH, SHANK, BALL = 0.082, 0.4074, 0.4188, (0.1239, -0.0675)   # the body's (Body::segments): hips off the middle, hip to knee, knee to ankle, ankle to the ball of the foot


# From there to the shins his hands keep facing down. (In the clip the forearms turned over
# at once and the upper arms a little later: with the arms nearly straight all that did was
# to flip his palms up and down again, 80 degrees each way in 0.05 s.)
def palms_down(rows, dur, root):
    old = [list(r) for r in rows]
    for k, r in enumerate(rows):
        t = dur * k / (len(rows) - 1)
        for s, e in zip(SH, EL):
            up, low = root + 3 * s + ROT, root + 3 * e + ROT
            both = r[up] + r[low]; both = R(-170) + (both - R(-170)) * smooth((t - 0.1) / 0.4)   # which way the hand faces: from the takeoff's to that of the tight tuck
            if t < 0.27: r[up] = at(old, 0.27 / dur)[up] * smooth((t - 0.03) / 0.24)
            r[low] = both - r[up]


def names(j):
    return j if isinstance(j, tuple) else (j,)


def arms_out(c, name):
    root = len(c[1][2][0]) - 48
    own = name.split('__')[0]
    if [k for k, _, _ in c[1:]] != ['feet', 'air']: return False
    twists = own in ('full_full_layout', 'full_full_tuck', 'full_in_layout', 'full_in_tuck', 'miller')
    if name == 'whip' or name.startswith('whip__to__') or name == 'round_off__whip': way = 'whip'
    elif name.endswith('__whip') and '__to__' not in name: way = 'twisted' if twists or own in ('full_out_layout', 'full_out_tuck') else 'after' if own.startswith('double_') else 'whip'
    else: way = 'tuck' if own in ('double_back_tuck', 'triple_back_tuck') else 'twist' if twists else {'back_layout': 'single', 'back_tuck': 'single', 'back_pike': 'pike', 'double_layout': 'double', 'full_out_layout': 'double'}.get(own)
    if not way: return False
    whip = way in ('whip', 'after', 'twisted')
    i = lambda j, k: root + 3 * j + k
    if way != 'twist' and c[1][2][-1][i(SH[0], ABD)] > R((TUCK[SH, ABD][4] if way == 'tuck' else SIDE[way][0][-1])[1] - 1): return False   # (done already)
    dur = float(c[2][1])
    keyed = {i(p, a) for (j, a) in TUCK for p in names(j)}
    if way == 'tuck':   # (quicker than before: that takes more than 33 poses)
        for ph in c[1:]:
            if len(ph[2]) < 97: ph[2] = [at(ph[2], k / 96) for k in range(97)]
    for kind, _, rows in c[1:]:
        n = len(rows) - 1; old = [list(r) for r in rows]; feet = kind == 'feet'
        for k, r in enumerate(rows):
            x = k / n; t = x * dur if not feet else 0.1 * (x - 1)
            if way == 'tuck':
                if t < 0.15:
                    there = at(old, curve([(0, 0), (0.15, TUCKED[0][1])], t) / dur) if not feet else r
                    end, m = at(old, TUCKED[0][1] / dur), smooth(t / 0.15) if not feet else 0.0
                    for q in range(root, len(r)):   # (what is not keyed goes its old way at first: the feet, the forearms)
                        if q not in keyed: r[q] += (there[q] - r[q]) * smooth((t - 0.03) / 0.1) if not feet else 0.0
                    for (j, a), path in TUCK.items():
                        for q in names(j): r[i(q, a)] = R(curve(path, t)) + (end[i(q, a)] - R(path[-1][1])) * m
                elif t < 0.68: r[root:] = at(old, curve(TUCKED, t) / dur)[root:]
            else:
                side = curve(SIDE[way][0 if feet else 1], x if feet or whip else t)
                bend = curve(BEND['whip'][0 if feet else 1], x) if whip else curve(BEND['salto'], x) if feet and way != 'twist' else 0.0
                for s, e in zip(SH, EL):   # (the line from shoulder to hand stays where it is seen from the side)
                    if way == 'twisted' and not feet: r[i(s, FLEX)] = R(curve(LOST, x))
                    r[i(s, FLEX)] -= R(0.55 * bend); r[i(e, FLEX)] += R(bend)
                    r[i(s, ABD)] = R(side) if way == 'double' and (feet or t < 0.42) else max(r[i(s, ABD)], R(side))   # (that clip had some already, too wide and too late)
                    if way == 'double':   # (a Y, not straight up)
                        r[i(s, FLEX)] = min(r[i(s, FLEX)], R(150 if feet else curve([(0, 150), (0.033, 147), (0.066, 141), (0.11, 131), (0.154, 119), (0.2, 101), (0.25, 90)], t)))
                    if way == 'pike':   # (not over the head, and down as the legs come up, not after them)
                        r[i(s, FLEX)] = min(r[i(s, FLEX)], R(139 if feet else curve([(0, 139), (0.05, 136), (0.1, 128), (0.15, 116), (0.2, 103), (0.25, 93), (0.3, 87), (0.36, 82), (0.42, 90)], t)))
            if not feet and not whip:   # before he comes down
                for s in SH: r[i(s, ABD)] = max(r[i(s, ABD)], R(curve(DOWN, dur - t)))
    if own == 'double_back_tuck': palms_down(c[2][2], dur, root)
    return True


# --- legs: small vectors and matrices (rows)
def dot(a, b): return sum(p * q for p, q in zip(a, b))
def add(a, b, k=1.0): return [p + k * q for p, q in zip(a, b)]
def cross(a, b): return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
def unit(a): n = math.sqrt(dot(a, a)); return [v / n for v in a]
def mul(A, B): return [[sum(A[i][k] * B[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
def turned(A): return [list(c) for c in zip(*A)]
def col(A, k): return [A[i][k] for i in range(3)]
def rx(a): c, s = math.cos(a), math.sin(a); return [[1, 0, 0], [0, c, -s], [0, s, c]]
def ry(a): c, s = math.cos(a), math.sin(a); return [[c, 0, s], [0, 1, 0], [-s, 0, c]]
def rz(a): c, s = math.cos(a), math.sin(a); return [[c, -s, 0], [s, c, 0], [0, 0, 1]]
def of(w, x, y, z): return [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)], [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]


def feet_apart(r, root, wide):
    """Moves both feet out to the side (wide: 0 as they were, 1 = FEET) and turns the
    knees and toes out over them; the hips stay where they are, and the feet as flat."""
    p, B = r[0:3], of(*r[3:7]); front = unit([B[0][0], B[1][0], 0.0]); left = [-front[1], front[0], 0.0]
    for side, h, k, a in ((1, *(root + 3 * j for j in (10, 11, 12))), (-1, *(root + 3 * j for j in (13, 14, 15)))):
        hip = add(p, col(B, 1), side * HIP_Y)
        T = mul(B, mul(mul(ry(-r[h]), rx(side * r[h + 1])), rz(side * r[h + 2]))); S = mul(T, ry(r[k])); F = mul(S, ry(r[a]))
        sole = lambda F: add([BALL[0] * v for v in col(F, 0)], col(F, 2), BALL[1])   # ankle to the ball of the foot
        ball = add(add(add(hip, col(T, 2), -THIGH), col(S, 2), -SHANK), sole(F)); flat, was = F[2][0], r[a]
        heading = side * wide * TOES
        way = add([math.cos(heading) * v for v in front], left, math.sin(heading))   # where the knee and the toes point
        out = side * dot(add(ball, p, -1), left)
        ball = add(add(ball, left, side * wide * (FEET + BALL[0] * math.sin(TOES) - out)), front, -wide * BALL[0] * (1 - math.cos(TOES)))   # (it stays on its spot while the leg moves over it)
        for _ in range(6):
            w = add(add(ball, sole(F), -1), hip, -1); d = min(math.sqrt(dot(w, w)), 0.99999 * (THIGH + SHANK)); u = unit(w)
            n = unit(add(way, u, -dot(way, u)))
            bend = math.acos(max(-1.0, min(1.0, (d * d - THIGH ** 2 - SHANK ** 2) / (2 * THIGH * SHANK)))); al = math.asin(min(1.0, SHANK * math.sin(bend) / d))
            z = [-(math.cos(al) * i + math.sin(al) * j) for i, j in zip(u, n)]; x = unit(add(n, z, -dot(n, z))); T = turned([x, cross(z, x), z]); S = mul(T, ry(bend))
            m = math.hypot(S[2][0], S[2][2]); t0 = math.atan2(S[2][2], S[2][0]); q = math.acos(max(-1.0, min(1.0, flat / m)))
            r[a] = min((e for g in (q - t0, -q - t0) for e in (g, g + 2 * math.pi, g - 2 * math.pi)), key=lambda e: abs(e - was)); F = mul(S, ry(r[a]))
        J = mul(turned(B), T); r[h] = -math.atan2(J[0][2], J[2][2]); r[h + 1] = -side * math.asin(max(-1.0, min(1.0, J[1][2]))); r[h + 2] = side * math.atan2(J[1][0], J[1][1]); r[k] = bend


def landing(c, name):
    if not name.endswith('landing') or name.startswith('exit_'): return False
    root = len(c[1][2][0]) - 48; again = name == 'whip__landing'   # (that one is a jump first, and lands at 0.8 s)
    if c[1][2][-1][root + 3 * HIP[0] + ABD] > 0: return False   # (done already: his feet were closed)
    for kind, dur, rows in c[1:]:
        for k, r in enumerate(rows):
            t = float(dur) * k / (len(rows) - 1)
            feet_apart(r, root, smooth((t - 0.27) / 0.35) if again else 1.0)
            side = curve([(0, 0), (0.06, 6), (0.17, 20), (0.5, 22), (0.8, 28)], t) if again and t < 0.8 else curve(LAND, t - 0.8 if again else t)
            for s in SH: r[root + 3 * s + ABD] = max(r[root + 3 * s + ABD], R(side))
    return True


def main():
    if len(sys.argv) == 3:
        name = os.path.basename(sys.argv[1])[:-5]; c = read(sys.argv[1]); print(name, arms_out(c, name) or landing(c, name)); write(sys.argv[2], c); return
    done = 0
    for f in sorted(glob.glob(os.path.join(sys.argv[1], '*.clip'))):
        c = read(f)
        if arms_out(c, os.path.basename(f)[:-5]) or landing(c, os.path.basename(f)[:-5]): write(f, c); done += 1
    print(done, 'clips')


if __name__ == '__main__':
    main()
