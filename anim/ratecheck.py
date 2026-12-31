"""Per 0.05 s of flight: the clip's angular momentum, the frozen pose's inertia across the track, the clip's and
the measured trunk (chord) rotation rate. usage: ratecheck.py name [name ...]"""
import sys
from build_all import *


def table(name, **over):
    B = Builder(); body = B.body
    kw = dict(COMMON); kw.update(SET[name]); kw.update(over)
    P, Q, A, ev, info = build(name, verbose=False, **kw)
    N0 = info['N0']; tr = info['tr']
    Iy = []
    for j in range(NC, N0 + 1):
        R, o = body.fk(P[j], Q[j], A[j]); c = body.seg_com(R, o); com = body.com(R, o)
        I = 0.0
        for i in range(16):
            d = c[i] - com; I += body.m[i] * (d[0] ** 2 + d[2] ** 2)
            Iw = R[i] @ np.diag(body.I[i]) @ R[i].T if np.ndim(body.I[i]) == 1 else R[i] @ body.I[i] @ R[i].T
            I += Iw[1, 1]
        Iy.append(I)
    Iy = np.array(Iy)
    cp = np.unwrap([chord_pitch(body, P[j], Q[j], A[j]) for j in range(N0 + 1)])
    rate = np.gradient(cp, DT) / D2R
    mp = info['trunk'](tr[:N0 + 1]); mrate = np.gradient(mp, tr[:N0 + 1]) / D2R
    mp = mp - TAU * np.round((mp[NC] - cp[NC]) / TAU)
    print('== %s  L %.1f' % (name, info['L']))
    print('  t_fl  Iyy   L/Iyy  clip rate  measured rate | clip pitch  measured  diff | hip in-plane  tilt  twist')
    for k in range(0, N0 - NC + 1, 6):
        j = NC + k
        print(' %5.2f %5.2f  %5.0f   %5.0f     %5.0f      |  %6.0f    %6.0f   %4.0f |   %5.0f     %5.1f  %5.0f' % (
            k * DT, Iy[k], info['L'] / Iy[k] / D2R, -rate[j], -mrate[j], cp[j] / D2R, mp[j] / D2R, (cp[j] - mp[j]) / D2R, info['hip'][j] / D2R, info['tilt'][j] / D2R, info['tw'][j] / D2R))
    return info


if __name__ == '__main__':
    for n in sys.argv[1:]:
        table(n)
