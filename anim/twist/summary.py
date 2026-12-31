"""Summary of the four twisting layouts and the plain layout: flight, somersault rate, twist onset and rate, arms."""
import sys, json, numpy as np
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from paths import DATA as W
from measure import series
from traj import world
# takeoff / landing instants (s of video) read from the frames (feet leave the track / reach the mat), +-0.02 s
EV = dict(layout=(3.54, 4.655, 0), half=(2.58, 3.695, 180), full=(9.90, 11.01, 360), one_half=(16.62, 17.74, 540), double=(23.18, 24.26, 720))
FIT = dict(layout=(90, 115), half=(66, 91), full=(249, 274), one_half=(417, 442), double=(581, 605))
RNG = dict(layout=(72, 124), half=(56, 100), full=(238, 285), one_half=(406, 455), double=(568, 618))


def cross(t, y, level):
    """first time y (increasing overall) passes level, linear interpolation"""
    for i in range(1, len(t)):
        if y[i - 1] < level <= y[i]:
            return t[i - 1] + (level - y[i - 1]) / (y[i] - y[i - 1]) * (t[i] - t[i - 1])
    return np.nan


def analyse(name, verbose=True):
    t0, t1, target = EV[name]
    R = series(name)
    t = np.array([r['t'] for r in R])
    som = np.array([0.5 * (-r['som'] + r['som2']) if not np.isnan(r.get('som2', np.nan)) else -r['som'] for r in R])   # backward rotation positive
    som = som - np.interp(t0, t, som)
    tw = np.array([0.5 * (r['tw_h'] + r['tw_s']) for r in R])
    pre = (t < t0 - 0.12) & (t > t0 - 0.36)                     # flic: hands phase and snap-down, untwisted
    y0 = np.median(tw[pre]); post = t > t1 + 0.04
    y1 = np.median(tw[post]) - target if target else y0
    yaw = np.interp(t, [t0 - 0.12, t1], [y0, y1])
    psi = tw - yaw
    # free fall
    Wd = world(name, *RNG[name]); f0, f1 = FIT[name]
    m = [r for r in Wd if f0 <= r['n'] <= f1]
    tt = np.array([r['t'] for r in m]); yy = np.array([r['com'][1] for r in m]); xx = np.array([r['com'][0] for r in m])
    c = np.polyfit(tt, yy, 2); gpx = 2 * c[0]; pxm = gpx / 9.81; tap = -c[1] / (2 * c[0])
    vz0 = 9.81 * (tap - t0); rise = 0.5 * 9.81 * (tap - t0) ** 2; drop = 0.5 * 9.81 * (t1 - tap) ** 2
    vx = abs(np.polyfit(tt, xx, 1)[0]) / pxm
    out = dict(name=name, flight=t1 - t0, vz0=vz0, rise=rise, drop=drop, vx_img=vx, y0=y0, y1=y1,
               som_total=float(np.interp(t1, t, som)), rate_mean=float(np.interp(t1, t, som)) / (t1 - t0))
    win = [(0, 0.2), (0.2, 0.5), (0.5, 0.8), (0.8, t1 - t0)]
    out['rates'] = [float((np.interp(t0 + b, t, som) - np.interp(t0 + a, t, som)) / (b - a)) for a, b in win]
    out['psi_to'] = float(np.interp(t0, t, psi))
    fl = (t >= t0 - 0.05)
    levels = [15, 45, 90, 180, 270, 360, 450, 540, 630, 720]
    out['tw_times'] = {L: float(cross(t[fl], psi[fl], out['psi_to'] + L if L == 15 else L) - t0) for L in levels if L <= target}
    out['tw_done'] = float(cross(t[fl], psi[fl], target - 20) - t0) if target else np.nan
    # peak twist rate over 0.12 s windows
    if target:
        g = np.arange(t0, t1 - 0.12, 0.02); rt = [(np.interp(x + 0.12, t, psi) - np.interp(x, t, psi)) / 0.12 for x in g]
        out['tw_rate_peak'] = float(max(rt)); out['tw_rate_peak_t'] = float(g[int(np.argmax(rt))] + 0.06 - t0)
        a, b = cross(t[fl], psi[fl], 90), cross(t[fl], psi[fl], target - 45)
        out['tw_rate_mid'] = float((target - 45 - 90) / (b - a)) if target > 180 else float((target - 20 - 45) / (out['tw_done'] - out['tw_times'][45]))
    # arms: first / second arm leaves the overhead line by 45 deg, both below 90
    al = np.array([r['arm_l'] for r in R]); ar = np.array([r['arm_r'] for r in R]); hi = np.maximum(al, ar); lo = np.minimum(al, ar)
    out['arm_first45'] = float(cross(t[fl], hi[fl], 45) - t0); out['arm_both90'] = float(cross(t[fl], lo[fl], 90) - t0)
    out['som_at'] = {k: float(np.interp(t0 + v, t, som)) for k, v in dict(arm=out['arm_first45'], tw15=out['tw_times'].get(15, np.nan), done=out['tw_done']).items() if not np.isnan(v)}
    out['series'] = dict(t=(t - t0).tolist(), som=som.tolist(), psi=psi.tolist(), arm_hi=hi.tolist(), arm_lo=lo.tolist())
    if verbose:
        print('%-9s flight %.2f s | vz0 %.2f m/s, rise %.2f m, drop %.2f m, vx(image) %.2f | somersault %3.0f deg, mean %3.0f deg/s; by window 0-0.2 %3.0f, 0.2-0.5 %3.0f, 0.5-0.8 %3.0f, 0.8-end %3.0f' % (
            name, out['flight'], vz0, rise, drop, vx, out['som_total'], out['rate_mean'], *out['rates']))
        if target:
            print('          twist at takeoff %3.0f deg (view yaw %.0f -> %.0f); +15 deg at %.2f s; ' % (out['psi_to'], y0, y1, out['tw_times'][15]) +
                  ', '.join('%d at %.2f' % (L, v) for L, v in out['tw_times'].items() if L > 15) + '; done (target-20) at %.2f s = %.2f s before landing; peak rate %4.0f deg/s at %.2f s, mid rate %4.0f' % (
                      out['tw_done'], out['flight'] - out['tw_done'], out['tw_rate_peak'], out['tw_rate_peak_t'], out['tw_rate_mid']))
        print('          arms: first leaves overhead (45 deg) at %.2f s, both below shoulder line at %.2f s; somersault angle then: %s' % (out['arm_first45'], out['arm_both90'], {k: round(v) for k, v in out['som_at'].items()}))
    return out


if __name__ == '__main__':
    res = {n: analyse(n) for n in (sys.argv[1:] or ['layout', 'half', 'full', 'one_half', 'double'])}
    json.dump(res, open(W + 'twist/summary.json', 'w'))
