#include "leadin.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "sprint_cycle.inc"

using namespace tumble;

namespace {
double smooth(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
Pose lerpPose(const Pose& a, const Pose& b, double t) {
    Pose r = a;
    for (int i = 0; i < kNumSeg; ++i) r[i] = a[i] + (b[i] - a[i]) * t;
    return r;
}
static const double kArmRot = std::getenv("TUMBLE_ARMROT") ? std::atof(std::getenv("TUMBLE_ARMROT")) : -0.25;   // hands swing close to the midline (QA v11)
static const double kForeRot = std::getenv("TUMBLE_FOREROT") ? std::atof(std::getenv("TUMBLE_FOREROT")) : 0.0;

// Cyclic lookup in a mocap table (u in strides, wraps).
double cyc(const double* tab, double u) {
    u -= std::floor(u);
    const double x = u * kSprintN;
    const int i = int(x) % kSprintN, j = (i + 1) % kSprintN;
    const double f = x - std::floor(x);
    return tab[i] * (1 - f) + tab[j] * f;
}

Quat slerpQ(Quat a, Quat b, double t) {
    double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0) { b = b * -1.0; d = -d; }
    if (d > 0.9995) return (a * (1 - t) + b * t).normalized();
    const double th = std::acos(d), s = std::sin(th);
    return a * (std::sin((1 - t) * th) / s) + b * (std::sin(t * th) / s);
}

// Sprint cycle at phase phi and speed v (m/s). Left leg is forward at
// phi = pi/2; arms swing opposite to the legs, elbows bent ~90 deg.
Pose runPose(double phi, double v) {
    Pose p;
    const double A = std::clamp(0.15 + 0.16 * v, 0.0, 0.95);
    const double s = std::sin(phi), c = std::cos(phi);
    p[HipL] = {0.25 + A * s, 0.02, 0};
    p[HipR] = {0.25 - A * s, 0.02, 0};
    const double K = 0.5 + 0.28 * v;
    p[KneeL] = {0.15 + K * std::pow(std::max(0.0, c), 1.2), 0, 0};
    p[KneeR] = {0.15 + K * std::pow(std::max(0.0, -c), 1.2), 0, 0};
    p[AnkleL] = {0.05 + 0.35 * std::max(0.0, -s) * std::max(0.0, -c + 0.3), 0, 0};
    p[AnkleR] = {0.05 + 0.35 * std::max(0.0, s) * std::max(0.0, c + 0.3), 0, 0};
    const double sh = A * 1.25;
    p[ShoulderL] = {-sh * s, 0.12, 0};
    p[ShoulderR] = {sh * s, 0.12, 0};
    p[ElbowL] = {1.5 + 0.3 * s, 0, 0};
    p[ElbowR] = {1.5 - 0.3 * s, 0, 0};
    p[WristL] = {0.2, 0, 0};
    p[WristR] = {0.2, 0, 0};
    p[Lumbar] = {0.06, 0, 0.08 * s};
    p[Neck] = {-0.08, 0, -0.06 * s};
    return p;
}

Pose hurdlePose(double u) {          // u: 0 -> 1 through the hurdle flight
    Pose p;
    const double arms = -0.8 + 3.8 * smooth(0, 0.9, u);   // from behind, up overhead in one swing
    p[ShoulderL] = {arms, 0.08, 0};
    p[ShoulderR] = {arms, 0.08, 0};
    p[ElbowL] = {0.6 * (1 - u), 0, 0};
    p[ElbowR] = {0.6 * (1 - u), 0, 0};
    // left (lunge) leg swings forward to reach for the floor, right leg trails
    p[HipL] = {0.2 + 0.7 * u, 0, 0};
    p[KneeL] = {0.9 - 0.6 * u, 0, 0};
    p[HipR] = {0.5 - 0.7 * u, 0, 0};
    p[KneeR] = {0.5 - 0.3 * u, 0, 0};
    p[AnkleL] = {0.5 - 0.4 * u, 0, 0};
    p[AnkleR] = {0.6, 0, 0};
    p[Neck] = {-0.1, 0, 0};
    return p;
}

Pose lungePose(double u) {           // u: 0 -> 1 from foot plant to the reach
    Pose p;
    p[ShoulderL] = {3.0, 0.05, 0};
    p[ShoulderR] = {3.0, 0.05, 0};
    p[HipL] = {0.9 + 0.4 * u, 0, 0};
    p[KneeL] = {0.5 + 0.3 * u, 0, 0};
    p[AnkleL] = {-0.15, 0, 0};
    p[HipR] = {-0.25 - 0.35 * u, 0, 0};
    p[KneeR] = {0.15, 0, 0};
    p[AnkleR] = {0.6, 0, 0};
    p[Lumbar] = {0.1 * u, 0, 0};
    p[Neck] = {-0.15, 0, 0};
    return p;
}

struct RootPose { Pose pose; Quat q; Vec3 p; };

Sample sampleFromPose(const Body& body, const RootPose& rp, double t) {
    const auto f = body.fk(rp.pose);
    const Mat3 R = rp.q.toMat();
    Sample s;
    s.t = t;
    for (int i = 0; i < kNumSeg; ++i) {
        s.R[i] = R * f.R[i];
        s.o[i] = rp.p + R * f.o[i];
    }
    s.com = rp.p + R * body.aggregate(f).com;
    for (const auto& c : body.contacts()) s.cp.push_back(s.o[c.seg] + s.R[c.seg] * c.local);
    s.cpForce.assign(s.cp.size(), 0.f);
    return s;
}

// Lowest foot contact point (world z) for root pose rp.
double footMinZ(const Body& body, const RootPose& rp) {
    const Sample s = sampleFromPose(body, rp, 0);
    double z = 1e9;
    const auto& cps = body.contacts();
    for (size_t j = 0; j < cps.size(); ++j)
        if (cps[j].seg == FootL || cps[j].seg == FootR) z = std::min(z, s.cp[j].z);
    return z;
}

// ---- gait with planted feet
// The legs follow foot targets, not a joint-angle cycle: each foot is either
// planted (stance: the ball stays where it touched down, the heel rolls up
// for toe-off) or swinging along a curve from where it lifted to where it
// will land. A small solver turns the targets into hip, knee and ankle
// flexion, warm-started from the previous frame so the motion stays smooth.
// Footfalls are planned backwards from the hurdle so the last running step
// is the hurdle takeoff.
constexpr double kBallToHeel = 0.182;   // heel is this far behind the ball (flat foot)
constexpr double kLegLen = 0.826;       // hip joint to ankle, straight
constexpr double kHipW = 0.082;

struct FootTarget { bool on = false; Vec3 ball; double theta = 0; };   // theta: heel up (+) / toe up (-)
struct Stance { int foot; double t0, t1; Vec3 ball; double thetaTd; };

// heel and ball target points for ball position and pitch
void footTargets(const FootTarget& ft, Vec3& heel, Vec3& ball) {
    ball = ft.ball;
    heel = ball + Vec3{-kBallToHeel * std::cos(ft.theta), 0, kBallToHeel * std::sin(ft.theta)};
    // rigid foot: at toe-off it pivots on the toe tip, which must not go under
    const double toeZ = ball.z - 0.067 * std::sin(ft.theta);
    const double lift = -std::min(0.0, std::min(std::min(heel.z, ball.z), toeZ));
    heel.z += lift; ball.z += lift;
}

int pointIndex(const Body& body, int foot, const char* name) {
    const auto& cps = body.contacts();
    for (size_t j = 0; j < cps.size(); ++j)
        if (cps[j].seg == foot && cps[j].name.rfind(name, 0) == 0) return int(j);
    return -1;
}

Vec3 pointWorld(const Body& body, const RootPose& rp, int j) {
    const auto f = body.fk(rp.pose);
    const auto& c = body.contacts()[j];
    return rp.p + rp.q.toMat() * (f.o[c.seg] + f.R[c.seg] * c.local);
}

// Hip, knee, ankle flexion so the foot's heel and ball reach their targets
// (sagittal: y is ignored). Starts from rp.pose; stays near ref where free.
bool solveLegTo(const Body& body, RootPose& rp, int foot, const Vec3& heelT, const Vec3& ballT, const Pose& ref) {
    const int hip = foot == FootL ? HipL : HipR, knee = foot == FootL ? KneeL : KneeR, ankle = foot == FootL ? AnkleL : AnkleR;
    const int jh = pointIndex(body, foot, "heel"), jb = pointIndex(body, foot, "ball");
    auto err = [&]() {
        const auto f = body.fk(rp.pose);
        const Mat3 R = rp.q.toMat();
        const auto& cps = body.contacts();
        const Vec3 h = rp.p + R * (f.o[foot] + f.R[foot] * cps[jh].local);
        const Vec3 b = rp.p + R * (f.o[foot] + f.R[foot] * cps[jb].local);
        const double dhx = h.x - heelT.x, dhz = h.z - heelT.z, dbx = b.x - ballT.x, dbz = b.z - ballT.z;
        const double dhy = h.y - heelT.y, dby = b.y - ballT.y;   // lateral: the pelvis yaws in the run
        double e = dhx * dhx + dhz * dhz + 2 * (dbx * dbx + dbz * dbz) + dhy * dhy + 2 * dby * dby;
        { const double d = rp.pose[hip].y - ref[hip].y; e += 1e-4 * d * d; }
        for (int j : {hip, knee, ankle}) { const double d = rp.pose[j].x - ref[j].x; e += 1e-5 * d * d; }
        if (rp.pose[knee].x < 0) e += 10 * rp.pose[knee].x * rp.pose[knee].x;
        return e;
    };
    bool reach = true;
    {
        // analytic two-link solution in the pelvis sagittal plane, then refine
        const Mat3 R = rp.q.toMat(), Rt = R.transpose();
        Vec3 u = ballT - heelT;
        u = u * (1.0 / std::max(1e-6, norm(u)));
        const Vec3 n{-u.z, 0, u.x};
        const Vec3 A = heelT + u * 0.058 + n * 0.068;                       // ankle joint
        const Vec3 hipW = rp.p + R * Vec3{0, foot == FootL ? kHipW : -kHipW, 0};
        const Vec3 d = Rt * (A - hipW);
        const double l1 = 0.407, l2 = 0.419;
        const double Lw = std::sqrt(d.x * d.x + d.z * d.z);
        reach = Lw <= (l1 + l2) * 0.9995;
        const double L = std::clamp(Lw, std::fabs(l1 - l2) + 1e-3, (l1 + l2) * 0.9995);
        const double kap = kPi - std::acos(std::clamp((l1 * l1 + l2 * l2 - L * L) / (2 * l1 * l2), -1.0, 1.0));
        const double alpha = std::atan2(d.x, -d.z);
        const double beta = std::acos(std::clamp((l1 * l1 + L * L - l2 * l2) / (2 * l1 * L), -1.0, 1.0));
        const Vec3 up = Rt * u;
        const double gam = std::atan2(up.z, up.x);
        rp.pose[hip].x = alpha + beta;
        rp.pose[knee].x = kap;
        rp.pose[ankle].x = (alpha + beta) - kap - gam;
    }
    const int js[3] = {hip, knee, ankle};
    for (int it = 0; it < 4; ++it) {
        const double h = 0.02 / (1 + 0.5 * it);
        for (int j : js) {
            const double e0 = err(), a0 = rp.pose[j].x;
            rp.pose[j].x = a0 + h; const double ep = err();
            rp.pose[j].x = a0 - h; const double em = err();
            const double g = (ep - em) / (2 * h), c = (ep + em - 2 * e0) / (h * h);
            double a = c > 1e-9 ? a0 - g / c : (ep < em ? a0 + h : a0 - h);
            rp.pose[j].x = std::clamp(a, a0 - 0.25, a0 + 0.25);
            if (err() > e0) rp.pose[j].x = a0;
        }
        // hip abduction and rotation keep the planted foot on its line and
        // pointing down the track while the pelvis yaws
        for (int c : {1, 2}) {
            const double e0 = err(), a0 = rp.pose[hip][c];
            rp.pose[hip][c] = a0 + h; const double ep = err();
            rp.pose[hip][c] = a0 - h; const double em = err();
            const double g = (ep - em) / (2 * h), cc = (ep + em - 2 * e0) / (h * h);
            double a = cc > 1e-9 ? a0 - g / cc : (ep < em ? a0 + h : a0 - h);
            rp.pose[hip][c] = std::clamp(a, a0 - 0.15, a0 + 0.15);
            if (err() > e0) rp.pose[hip][c] = a0;
        }
    }
    return reach;
}
}  // namespace

RunUpStart runUpStartFrom(const Simulator& sim) {
    RunUpStart r;
    r.entryPose = sim.motor().pose(sim.time());
    r.q0 = sim.xstate().q;
    r.pelvis0 = sim.xstate().p0;
    r.v0 = sim.state().vcom;
    return r;
}


std::vector<Sample> makeRunUp(const RunUpStart& st, double D) {
    static Body body;
    const double dt = 1.0 / 240;
    // hurdle: skip off the right foot, land on it again (back leg takes the
    // weight), step the left foot forward and roll over onto it, push off it
    // while the right leg sweeps up (Mads, 2026-12-22)
    const double tHurdle = -0.68, tBackTd = -0.48, tLunge = -0.41, tBackOff = -0.30, tReach = -0.25, tRelease = -0.06;
    const double tSet = -D;                  // pre-run routine: shake-out, arms up, rock forward
    const double tRun = -D + 1.25;           // first step
    const double vmax = std::max(3.0, st.v0.x);   // speed into the round-off (engine)
    const double vpk = 1.2 * vmax;           // sprint peak; the hurdle and lunge bleed it off
    const double zStand = 0.894;             // pelvis height standing (standingPose)
    auto vAt = [&](double t) {
        if (t <= tRun) return 0.0;
        // explosive start: ~75 % of top speed after 1 s, then hold
        const double run = vpk * (1 - std::exp(-(t - tRun) / 0.75)) * smooth(tRun, tRun + 0.15, t);
        const double d = smooth(tHurdle - 0.3, tLunge, t);
        return run * (1 - d) + vmax * d;
    };
    // cadence and contact time after the CMU sprint (5.5 steps/s, ~0.09 s contact at 6.5 m/s)
    auto fsAt = [](double v) { return 2.4 + 0.27 * v; };   // tumblers: ~4 steps/s at 6 m/s (Worlds side video)                       // steps per second
    auto tsAt = [](double v) {   // ~0.14-0.16 s contact, but never longer than the leg can follow the hips
        const double ahead = 0.03 + 0.25 * std::min(1.0, v / 5.0);
        return std::min(std::max(0.13, 0.31 - 0.028 * v), (0.50 + ahead) / std::max(v, 0.5));
    };     // stance time

    // ---- root x on a uniform grid (unshifted), extrapolated at vmax
    std::vector<double> ts, xs;
    {
        double x = 0;
        for (double t = -D; t < -1e-9; t += dt) { ts.push_back(t); xs.push_back(x); x += vAt(t) * dt; }
    }
    auto xAt = [&](double t) {
        const double u = (t + D) / dt;
        if (u <= 0) return xs.front();
        const size_t i = size_t(u);
        if (i + 1 >= xs.size()) return xs.back() + (t - ts.back()) * vmax;
        return xs[i] + (xs[i + 1] - xs[i]) * (u - i);
    };

    // ---- footfalls, planned backwards from the lunge
    std::vector<Stance> stances;
    {
        // lunge foot lands where the lunge pose puts it
        RootPose lp;
        lp.pose = lungePose(0);
        lp.q = Quat::fromAxisAngle({0, 1, 0}, 0.05);
        lp.p = {0, 0, 0.8};
        const int jb = pointIndex(body, FootL, "ball");
        const double off = pointWorld(body, lp, jb).x;
        stances.push_back({FootL, tLunge, tRelease, {xAt(tLunge) + off, kHipW, 0}, 0.0});
        stances.push_back({FootR, tBackTd, tBackOff, {xAt(tBackTd) + 0.12, -kHipW, 0}, 0.10});   // hurdle landing, back leg
        // hurdle takeoff (right), then running steps alternating backwards
        int foot = FootR;
        double t1 = tHurdle, t0 = tHurdle - tsAt(vmax);
        while (true) {
            const double v = vAt(t0);
            const double tmid = 0.5 * (t0 + t1);
            const double yb = foot == FootL ? kHipW : -kHipW;
            // forefoot strike 0.2-0.3 m ahead of the hips at speed, nearly under them
            // in the first steps; heel 2-4 cm up (mocap / QA v8)
            (void)tmid;
            stances.push_back({foot, t0, t1, {xAt(t0) + 0.03 + 0.25 * std::min(1.0, v / 5.0), yb, 0}, 0.17 * std::min(1.0, v / 3.0)});
            if (t0 < tRun + 0.35) break;
            const double tdNext = t0;
            foot = foot == FootL ? FootR : FootL;
            t0 = tdNext - 1.0 / fsAt(vAt(tdNext));
            t1 = t0 + tsAt(vAt(t0));
        }
        // the earliest stance becomes the standing foot; the other foot stands until tRun
        Stance& first = stances.back();
        const int other = first.foot == FootL ? FootR : FootL;
        first.t0 = -D;
        first.t1 = std::clamp(first.t1, tRun + 0.05, tRun + 0.22);   // push-off: the back foot leaves early (never before the run starts)
        first.ball = {xAt(-D) + 0.124, first.foot == FootL ? kHipW : -kHipW, 0};
        first.thetaTd = 0;
        stances.push_back({other, -D, tRun, {xAt(-D) + 0.124, other == FootL ? kHipW : -kHipW, 0}, 0.0});
        std::sort(stances.begin(), stances.end(), [](const Stance& a, const Stance& b) { return a.t0 < b.t0; });
    }
    auto stanceOf = [&](int foot, double t, const Stance** next, const Stance** prev) -> const Stance* {
        *next = nullptr; *prev = nullptr;
        for (const auto& s : stances) {
            if (s.foot != foot) continue;
            if (t >= s.t0 && t <= s.t1) return &s;
            if (s.t1 < t) *prev = &s;
            if (s.t0 > t && !*next) *next = &s;
        }
        return nullptr;
    };
    const double rollEnd = 1.1;   // toe-off: foot pointed 40-60 deg past neutral
    auto targetOf = [&](int foot, double t) {
        FootTarget ft;
        const Stance *nx, *pv;
        const Stance* s = stanceOf(foot, t, &nx, &pv);
        if (s) {
            const double len = s->t1 - s->t0;
            const double land = std::min(0.25 * len, 0.06), roll = std::min(0.6 * len, 0.18);
            const double thOff = s->t1 >= tRelease - 1e-6 ? 0.3 : rollEnd;
            ft.on = true;
            ft.ball = s->ball;
            // running stance stays on the ball (heel just off the floor), with
            // the heel settling a little as the weight comes on
            const double heelUp = s->t0 > -D + 1e-6 && s->t1 < tHurdle - 1e-6 ? 0.6 * s->thetaTd : 0.0;
            ft.theta = std::max(heelUp, s->thetaTd * (1 - smooth(s->t0, s->t0 + land, t))) * (1 - smooth(s->t1 - roll, s->t1, t)) + thOff * smooth(s->t1 - roll, s->t1, t);
            return ft;
        }
        if (pv && nx) {
            const double sw = (t - pv->t1) / (nx->t0 - pv->t1);
            const double vmid = vAt(0.5 * (pv->t1 + nx->t0));
            const bool hurdle = nx->t0 >= tBackTd - 1e-6;
            const double H = hurdle ? (foot == FootR ? 0.14 : 0.32) : std::min(0.62, 0.03 + 0.10 * vmid);
            const double k = std::min(1.0, vmid / 5);
            ft.on = true;
            if (hurdle) {
                const double ex = smooth(0.22, 0.88, sw);
                ft.ball.x = pv->ball.x + (nx->ball.x - pv->ball.x) * ex;
                ft.ball.y = nx->ball.y;
                ft.ball.z = H * std::pow(std::sin(kPi * std::clamp(sw, 0.0, 1.0)), 0.7);
                ft.theta = rollEnd * (1 - smooth(0, 0.6, sw)) + nx->thetaTd * smooth(0.6, 1, sw);
                return ft;
            }
            // swing path from the CMU sprint: toe offset from the straight line
            // between toe-off and touchdown (relative to the hips), heel snapping
            // up behind, knee through, foot down onto the next spot; ankle
            // flexed with the toes up mid-swing (QA v8)
            const bool L = foot == FootL;
            const double* tx = L ? kSprint_toexL : kSprint_toexR;
            const double* tz = L ? kSprint_toezL : kSprint_toezR;
            const double u0 = L ? 16.0 / kSprintN : 45.0 / kSprintN, u1 = L ? 1.0 : 1.0 + 31.0 / kSprintN;
            const double uu = u0 + (u1 - u0) * sw;
            const double off = cyc(tx, uu) - (cyc(tx, u0) + (cyc(tx, u1) - cyc(tx, u0)) * sw);
            const double sx = std::clamp(vmid / 6.5, 0.35, 1.1), sz = 1.2 * std::pow(std::clamp(vmid / 6.5, 0.3, 1.0), 0.6);   // elite tumblers fold the heel higher than this capture
            // the foot lifts before it travels and is down before it stops:
            // ends eased, mocap offset faded in/out over them
            const double ends = smooth(0.0, 0.14, sw) * (1 - smooth(0.88, 1.0, sw));
            ft.ball.x = pv->ball.x + (nx->ball.x - pv->ball.x) * (0.5 * sw + 0.5 * smooth(0.0, 1.0, sw)) + sx * (off > 0 ? off : 0.3 * off) * ends + 0.18 * k * std::sin(kPi * smooth(0.0, 0.7, sw)) * (1 - smooth(0.5, 0.9, sw));   // foot comes through with the hips, not trailing
            ft.ball.y = nx->ball.y;
            ft.ball.z = std::max(0.0, sz * (cyc(tz, uu) - (cyc(tz, u0) * (1 - sw) + cyc(tz, u1) * sw)))
                      + 0.03 * std::pow(std::sin(kPi * sw), 0.5)
                      + 0.30 * k * std::sin(kPi * smooth(0.0, 0.62, sw))     // heel folds up under the hips
                      + 0.28 * k * std::sin(kPi * smooth(0.35, 0.95, sw));   // knee drive: foot rises in front before it paws down
            ft.theta = rollEnd * (1 - smooth(0, 0.25, sw)) - 0.30 * k * std::sin(kPi * smooth(0.2, 0.85, sw)) + nx->thetaTd * smooth(0.8, 1, sw);
            (void)H;
            return ft;
        }
        if (foot == FootR && pv && std::fabs(pv->t1 - tBackOff) < 1e-6 && t < tReach) {
            // back leg leaves after the weight has rolled onto the front foot and
            // starts its sweep up behind as the body pitches into the lunge
            const double u = smooth(tBackOff, tReach, t);
            ft.on = true;
            ft.ball = pv->ball + Vec3{0.45 * (xAt(t) - xAt(tBackOff)), 0, 0.02 + 0.45 * u};
            ft.theta = rollEnd + 0.3 * u;
            return ft;
        }
        return ft;   // no target: procedural leg
    };
    // gait phase for arms and trunk: 0 at a left touchdown, pi at a right touchdown
    auto gaitPhase = [&](double t) {
        const Stance* last = nullptr; const Stance* next = nullptr;
        for (const auto& s : stances) {
            if (s.t0 <= t && s.t0 > -D + 1e-6) last = &s;
            if (s.t0 > t && !next) next = &s;
        }
        if (!last || !next) return 0.0;
        const double base = last->foot == FootL ? 0 : kPi;
        return base + kPi * (t - last->t0) / std::max(1e-3, next->t0 - last->t0);
    };

    // ---- procedural pose and root per frame
    std::vector<RootPose> rps;
    std::vector<double> tt;
    RootPose lungeEnd;
    for (size_t i = 0; i < ts.size(); ++i) {
        const double t = ts[i];
        const double v = vAt(t);
        RootPose rp;
        double pitch = 0, z = zStand, yaw = 0;
        if (t < tReach) {
            if (t < tHurdle) {
                // running upper body: arms opposite the legs, elbows bend with speed
                const double w = smooth(tRun - 0.1, tRun + 0.5, t);
                const double psi = gaitPhase(t);
                Pose p = standingPose();
                // piston arm drive from the shoulder: hand to chin height in
                // front, past the hip behind; elbow ~90 deg, a bit more in front
                const double asw = std::min(0.95, 0.2 + 0.14 * v), mean = -0.06 - 0.01 * v;
                const double e0 = std::clamp(0.5 + 0.2 * v, 0.5, 1.3);
                const double sl = mean - asw * std::cos(psi), sr = mean + asw * std::cos(psi);
                Pose r = p;
                // arms from the CMU sprint (phase-locked to the steps), scaled
                // down at low speed; elbow ~90-110 deg, hand cheek to hip
                {
                    const double u = psi / (2 * kPi), a = std::clamp(0.35 + 0.65 * v / 6.5, 0.35, 1.0);
                    const double mL = -0.58, mR = -0.69;
                    // full swing: hand from cheek height in front to behind
                    // the hip; elbow ~90 deg, a little more closed in front;
                    // forearm turned thumb-up (no palm-up "tray")
                    const double swL = 1.45 * a * (cyc(kSprint_shL, u) - mL), swR = 1.45 * a * (cyc(kSprint_shR, u) - mR);
                    r[ShoulderL] = {0.34 * a + swL, 0.10, kArmRot};   // swing centred a bit forward: hand to the cheek, back to just behind the hip
                    r[ShoulderR] = {0.34 * a + swR, 0.10, kArmRot};
                    r[ElbowL] = {std::clamp(1.45 + 0.55 * swL, 0.9, 1.85) * (0.6 + 0.4 * a), 0, kForeRot};   // opens to ~125 deg behind
                    r[ElbowR] = {std::clamp(1.45 + 0.55 * swR, 0.9, 1.85) * (0.6 + 0.4 * a), 0, kForeRot};
                    (void)sl; (void)sr; (void)e0;
                }
                r[WristL] = {0.25, 0, 0};   // loose fist: wrist a little flexed
                r[WristR] = {0.25, 0, 0};
                // pelvis turns with the swing leg (~10 deg), shoulders counter-rotate
                // (~12 deg in the world), head stays on the line of running
                yaw = -0.17 * std::cos(psi) * std::min(1.0, v / 4) * w;
                r[Lumbar] = {0.04, 0, 0.38 * std::cos(psi) * std::min(1.0, v / 4)};
                // legs keep pointing down the track: the hips rotate against the
                // pelvis yaw, so planted feet don't swivel
                r[HipL][2] = -yaw; r[HipR][2] = -yaw;   // start value; the leg IK refines it
                // drive phase lean: strong while accelerating, ~10 deg at speed
                pitch = (0.24 + 0.36 * std::clamp(1 - v / vpk, 0.0, 1.0) * smooth(tRun, tRun + 0.3, t)) * w;   // drive phase
                r[Neck] = {-0.5 * pitch, 0, -0.21 * std::cos(psi) * std::min(1.0, v / 4)};
                // Before the first step: shake the hands loose with a little
                // bounce, snap the arms up overhead, then drop them down and
                // back as the body rocks forward into the first step.
                Pose pre = p;
                double prePitch = 0, preZ = 0;
                if (t < tRun + 0.1) {
                    // loose, irregular shake-out (~2.5 Hz, varying) with toe
                    // bounces; arms snap up; weight shifts back, then he leans
                    // into the first step
                    const double u = (t - tSet) / (tRun - tSet), tl = t - tSet;
                    const double shake = 1 - smooth(0.30, 0.40, u);
                    const double up = smooth(0.34, 0.50, u) * (1 - smooth(0.60, 0.76, u));
                    const double backW = smooth(0.58, 0.72, u) * (1 - smooth(0.72, 0.86, u));   // weight back
                    const double fwd = smooth(0.74, 0.95, u);                                  // lean into step
                    const double ph = 2 * kPi * (2.3 * tl + 0.25 * std::sin(2 * kPi * 0.9 * tl));
                    const double fl = std::sin(ph) * (0.7 + 0.3 * std::sin(2 * kPi * 0.6 * tl + 1.0));
                    const double fr = std::sin(ph + 1.9 + 0.6 * std::sin(2 * kPi * 0.7 * tl)) * (0.7 + 0.3 * std::cos(2 * kPi * 0.5 * tl));
                    pre[ShoulderL] = {2.85 * up - 0.7 * fwd + 0.10 * shake * fl, 0.15 + 0.10 * shake * std::fabs(fl), 0};
                    pre[ShoulderR] = {2.85 * up - 0.7 * fwd + 0.10 * shake * fr, 0.15 + 0.10 * shake * std::fabs(fr), 0};
                    pre[ElbowL] = {0.3 * shake + 0.25 * shake * std::fabs(fl) + 0.15 * up + 0.5 * fwd, 0, 0};
                    pre[ElbowR] = {0.3 * shake + 0.25 * shake * std::fabs(fr) + 0.15 * up + 0.5 * fwd, 0, 0};
                    pre[WristL] = {0.6 * shake * fl, 0, 0};
                    pre[WristR] = {0.6 * shake * fr, 0, 0};
                    pre[Lumbar] = {-0.08 * up + 0.05 * fwd, 0, 0};
                    pre[Neck] = {-0.05 * up, 0, 0.05 * shake * std::sin(2 * kPi * 0.8 * tl)};
                    prePitch = -0.10 * backW + 0.32 * fwd;
                    // toe bounces: hips rise and drop twice per shake cycle
                    preZ = shake * 0.03 * std::max(0.0, std::sin(ph)) + 0.012 * up - 0.04 * backW - 0.03 * fwd;
                }
                rp.pose = lerpPose(pre, r, w);
                // blend into the hurdle over its last 0.08 s
                const double b = smooth(tHurdle - 0.16, tHurdle, t);
                if (b > 0) rp.pose = lerpPose(rp.pose, hurdlePose(0), b);
                // height: a little lower when running, lowest at mid-stance
                const double A = 0.005 * v;   // give at mid-stance (sprinters run tall)
                double bob = 0;
                for (const auto& s : stances) if (s.t0 > -D + 1e-6) {
                    const double tm = 0.5 * (s.t0 + s.t1), T = 1.0 / fsAt(v);
                    if (std::fabs(t - tm) <= 0.5 * T) bob = -A * std::cos(2 * kPi * (t - tm) / T);
                }
                z = zStand - (0.01 + 0.004 * v) * smooth(tRun, tRun + 0.6, t) + bob + preZ * (1 - w);
                pitch += prePitch * (1 - w);
            } else if (t < tLunge) {
                const double u = (t - tHurdle) / (tLunge - tHurdle);
                rp.pose = hurdlePose(u);
                pitch = 0.2 - 0.15 * u;
                z = zStand - 0.05 + 0.10 * 4 * u * (1 - u);   // long, low skip
            } else {
                const double u = (t - tLunge) / (tReach - tLunge);
                rp.pose = lerpPose(hurdlePose(1), lungePose(u), smooth(0, 0.35, u));
                // step into a deep lunge: the front knee gives (~70-80 deg) as
                // the chest drops over it; it pushes straight again in the reach
                pitch = 0.05 + 0.50 * smooth(0, 1, u);
                z = zStand - 0.05 - 0.19 * smooth(0, 0.8, u);
            }
            rp.q = Quat::fromAxisAngle({0, 0, 1}, yaw) * Quat::fromAxisAngle({0, 1, 0}, pitch);
            rp.p = {xAt(t), 0, z};
            lungeEnd = rp;
        } else {
            // reach: joint-space blend into the engine's entry pose; root path set below
            const double T = -tReach, s = (t - tReach) / T;
            rp.pose = lerpPose(lungePose(1), st.entryPose, smooth(0, 1, s));
            // the back leg swings up hard as the chest goes down, so hands,
            // hips and back foot form one lever over the bent front leg
            rp.pose[HipR][0] -= 0.75 * std::sin(kPi * smooth(0.0, 1.0, s));
            rp.pose[KneeR][0] = std::max(0.0, rp.pose[KneeR][0] - 0.2 * std::sin(kPi * s));
            rp.q = lungeEnd.q;
            rp.p = lungeEnd.p;
        }
        rps.push_back(rp);
        tt.push_back(t);
    }
    // place the run so the reach covers the gap to the sim's start at its speed
    double xLE = 0;
    for (size_t i = 0; i < tt.size(); ++i) if (tt[i] < tReach) xLE = rps[i].p.x;
    const double shift = st.pelvis0.x - st.v0.x * (-tReach) - xLE;
    for (auto& rp : rps) rp.p.x += shift;
    for (auto& s : stances) s.ball.x += shift;
    {
        const Vec3 p0 = Vec3{xLE + shift, 0, lungeEnd.p.z}, p1 = st.pelvis0;
        const double T = -tReach;
        const Vec3 m0 = Vec3{vmax, 0, 0} * T, m1 = st.v0 * T;
        for (size_t i = 0; i < tt.size(); ++i) {
            if (tt[i] < tReach) continue;
            const double s = (tt[i] - tReach) / T;
            const double h00 = 2 * s * s * s - 3 * s * s + 1, h10 = s * s * s - 2 * s * s + s, h01 = -2 * s * s * s + 3 * s * s, h11 = s * s * s - s * s;
            rps[i].p = p0 * h00 + m0 * h10 + p1 * h01 + m1 * h11;
            // hips rise over the hands as the back leg swings up; no dip
            // (the sim's upward entry speed made the Hermite sag into a flat dive)
            rps[i].p.z = std::max(rps[i].p.z, p0.z + (p1.z - p0.z) * std::sin(0.5 * kPi * s));   // front leg pushes straight early
            rps[i].q = slerpQ(lungeEnd.q, st.q0, smooth(0, 1, s));
        }
    }
    // ---- reach: each palm follows a path that settles sideways early and
    // comes down onto its spot from above (a joint-space blend under the
    // round-off quarter turn swept the right palm ~0.5 m along the floor)
    {
        size_t iR = 0;
        while (iR < tt.size() && tt[iR] < tReach) ++iR;
        if (iR < tt.size()) {
            for (int hand : {HandL, HandR}) {
                const int jp = pointIndex(body, hand, "palm");
                const int sh = hand == HandL ? ShoulderL : ShoulderR, el = hand == HandL ? ElbowL : ElbowR;
                const Vec3 A = pointWorld(body, rps[iR], jp), B = pointWorld(body, rps.back(), jp);
                for (size_t i = iR + 1; i + 1 < rps.size(); ++i) {
                    // first hand (the lunge side) is down ~0.1 s before the
                    // second, as the trunk passes horizontal; then it stays
                    const double tHand = hand == HandL ? -0.10 : 0.0;
                    const double u = std::min(1.0, (tt[i] - tReach) / (tHand - tReach));
                    const double eh = smooth(0.0, 0.85, u), ey = smooth(0.0, 0.55, u);
                    Vec3 T{A.x + (B.x - A.x) * eh, A.y + (B.y - A.y) * ey, A.z + (B.z - A.z) * smooth(0.0, 1.0, u)};
                    T.z = std::max(T.z, B.z + 0.10 * (1 - smooth(0.80, 1.0, u)));
                    RootPose& rp = rps[i];
                    const Pose ref = rp.pose;
                    auto cost = [&](const RootPose& r) {
                        const Vec3 d = pointWorld(body, r, jp) - T;
                        double c = dot(d, d);
                        for (int dof = 0; dof < 3; ++dof) { const double e = r.pose[sh][dof] - ref[sh][dof]; c += 0.002 * e * e; }
                        const double e2 = r.pose[el][0] - ref[el][0]; c += 0.002 * e2 * e2;
                        return c;
                    };
                    double best = cost(rp), step = 0.2;
                    for (int it = 0; it < 30 && step > 0.002; ++it) {
                        bool imp = false;
                        for (int k = 0; k < 4; ++k)
                            for (double sg : {1.0, -1.0}) {
                                RootPose tr = rp;
                                double& q = k < 3 ? tr.pose[sh][k] : tr.pose[el][0];
                                q += sg * step;
                                if (k == 3) q = std::clamp(q, 0.0, 2.4);
                                const double c = cost(tr);
                                if (c < best) { best = c; rp = tr; imp = true; }
                            }
                        if (!imp) step *= 0.5;
                    }
                }
            }
        }
    }
    // ---- keep planted legs within reach: lower the hips where needed, smoothly
    {
        std::vector<double> drop(rps.size(), 0.0);
        for (size_t i = 0; i < rps.size(); ++i) {
            for (int foot : {FootL, FootR}) {
                const FootTarget ft = targetOf(foot, tt[i]);
                if (!ft.on || ft.ball.z > 0.02) continue;
                if (tt[i] > tReach) continue;   // in the reach the front foot lets go instead of pulling the hips down
                if (foot == FootR && tt[i] > tLunge) continue;   // the back foot rises onto its toes / lets go rather than sinking the hips
                const Mat3 R = rps[i].q.toMat();
                const Vec3 hipP = rps[i].p + R * Vec3{0, foot == FootL ? kHipW : -kHipW, 0};
                const Vec3 ank = ft.ball + Vec3{-0.124 * std::cos(ft.theta) + 0.068 * std::sin(ft.theta), 0, 0.068 * std::cos(ft.theta) + 0.124 * std::sin(ft.theta)};
                const double dx = hipP.x - ank.x, lmax = 0.99 * kLegLen;
                if (std::fabs(dx) >= lmax) continue;
                const double zmax = ank.z + std::sqrt(lmax * lmax - dx * dx);
                // running: never sink the hips more than a few cm to keep a trailing
                // foot down - it toes off instead (a 20 cm dip per step read as sitting)
                const double lim = tt[i] > tRun + 0.4 && tt[i] < tHurdle ? 0.03 : 1e9;
                drop[i] = std::max(drop[i], std::min(lim, hipP.z - zmax));
            }
        }
        std::vector<double> sm = drop;
        const int w = 8;   // +-33 ms
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<double> src = sm;
            for (size_t i = 0; i < sm.size(); ++i) {
                double a = 0; int n = 0;
                for (int k = -w; k <= w; ++k) { const long j = long(i) + k; if (j >= 0 && j < long(src.size())) { a += std::max(src[j], drop[j]); ++n; } }
                sm[i] = a / n;
            }
        }
        for (size_t i = 0; i < rps.size(); ++i) rps[i].p.z -= std::max(sm[i], drop[i]);
    }
    // ---- hands must not go through the floor as they reach for it
    {
        const int pl = pointIndex(body, HandL, "palm"), pr = pointIndex(body, HandR, "palm");
        for (size_t i = 0; i < rps.size(); ++i) {
            if (tt[i] < tReach) continue;
            const double zl = pointWorld(body, rps[i], pl).z, zr = pointWorld(body, rps[i], pr).z;
            // clearance shrinks to 0 only in the last 50 ms before each hand's
            // plant, so it comes down onto its spot instead of sweeping (QA v6)
            const double cl = 0.002 + 0.07 * (1 - smooth(-0.15, -0.10, tt[i]));
            const double cr = 0.002 + 0.07 * (1 - smooth(-0.05, 0.0, tt[i]));
            const double lift = std::max({0.0, cl - zl, cr - zr});
            rps[i].p.z += lift;
        }
    }
    // ---- legs to their targets
    for (int foot : {FootL, FootR}) {
        const int hip = foot == FootL ? HipL : HipR, knee = foot == FootL ? KneeL : KneeR, ankle = foot == FootL ? AnkleL : AnkleR;
        bool have = false;
        Vec3 last{0, 0, 0}, resid{0, 0, 0};
        double tOff = -1e9, releasedUntil = -1e9;
        for (size_t i = 0; i < rps.size(); ++i) {
            RootPose& rp = rps[i];
            const Pose ref = rp.pose;
            const FootTarget ft = targetOf(foot, tt[i]);
            bool on = ft.on && tt[i] < -0.02 && tt[i] > releasedUntil;
            Vec3 h, b;
            if (on) {
                footTargets(ft, h, b);
                RootPose trial = rp;
                if (have) { trial.pose[hip].x = last.x; trial.pose[knee].x = last.y; trial.pose[ankle].x = last.z; }
                // a planted foot the hips have run away from lets go (no dragging)
                if (!solveLegTo(body, trial, foot, h, b, ref) && b.z < 0.01) {
                    const Stance *nx, *pv;
                    const Stance* st = stanceOf(foot, tt[i], &nx, &pv);
                    releasedUntil = st ? st->t1 : tt[i];
                    on = false;
                }
            }
            if (on) {
                if (have) { rp.pose[hip].x = last.x; rp.pose[knee].x = last.y; rp.pose[ankle].x = last.z; }
                solveLegTo(body, rp, foot, h, b, ref);
                last = {rp.pose[hip].x, rp.pose[knee].x, rp.pose[ankle].x};
                resid = {last.x - ref[hip].x, last.y - ref[knee].x, last.z - ref[ankle].x};
                have = true;
                tOff = tt[i];
            } else {
                const double wb = 1 - smooth(0, 0.12, tt[i] - tOff);
                rp.pose[hip].x += resid.x * wb;
                rp.pose[knee].x = std::max(0.0, rp.pose[knee].x + resid.y * wb);
                rp.pose[ankle].x += resid.z * wb;
                have = false;
            }
        }
    }
    // ---- last guard: no foot point under the floor
    for (int foot : {FootL, FootR}) {
        const int jh = pointIndex(body, foot, "heel"), jb = pointIndex(body, foot, "ball"), jt = pointIndex(body, foot, "toe");
        for (size_t i = 0; i < rps.size(); ++i) {
            if (tt[i] > -0.02) continue;
            Vec3 h = pointWorld(body, rps[i], jh), b = pointWorld(body, rps[i], jb);
            const double zt = pointWorld(body, rps[i], jt).z;
            const double under = -std::min({h.z, b.z, zt});
            if (under <= 0.001) continue;
            h.z += under; b.z += under;
            solveLegTo(body, rps[i], foot, h, b, rps[i].pose);
        }
    }
    std::vector<Sample> out;
    for (size_t i = 0; i < rps.size(); ++i) out.push_back(sampleFromPose(body, rps[i], tt[i]));
    // velocities by finite differences
    for (size_t i = 0; i < out.size(); ++i) {
        const size_t a = i ? i - 1 : i, c = i + 1 < out.size() ? i + 1 : i;
        if (c > a) out[i].vcom = (out[c].com - out[a].com) * (1.0 / (out[c].t - out[a].t));
    }
    return out;
}
