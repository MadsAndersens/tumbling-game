#include "leadin.hpp"
#include <algorithm>
#include <cmath>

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
    const double arms = 0.6 + 2.4 * smooth(0, 0.8, u);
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
    const double tHurdle = -0.62, tLunge = -0.40, tReach = -0.25;
    const double tRun = -D + 0.7;            // standing before this
    const double vmax = std::max(3.0, st.v0.x);
    std::vector<Sample> out;
    std::vector<RootPose> rps;
    std::vector<double> ts;
    double x = 0, phi = 0;
    RootPose lungeEnd;
    double lungeEndX = 0;
    for (double t = -D; t < tReach - 1e-9; t += dt) {
        // speed profile: stand, accelerate over the run, hold through the hurdle
        const double v = vmax * smooth(tRun, tHurdle - 0.3, t) * (0.25 + 0.75 * smooth(tRun, tRun + 0.4, t));
        x += v * dt;
        const double f = 1.15 + 0.13 * v;    // stride frequency (Hz, full cycle)
        phi += 2 * kPi * f * dt * (v > 0.05 ? 1 : 0);
        RootPose rp;
        double lift = 0, pitch = 0;
        if (t < tRun + 0.05) {
            rp.pose = lerpPose(standingPose(), runPose(phi, v), smooth(tRun - 0.15, tRun + 0.05, t));
            pitch = 0.05 * smooth(tRun - 0.15, tRun + 0.05, t);
        } else if (t < tHurdle) {
            rp.pose = runPose(phi, v);
            pitch = 0.06 + 0.035 * v;
            lift = 0.035 * (v / 5) * (1 - std::cos(2 * phi)) / 2;
            // blend into the hurdle over its last 0.08 s
            const double b = smooth(tHurdle - 0.08, tHurdle, t);
            if (b > 0) rp.pose = lerpPose(rp.pose, hurdlePose(0), b);
        } else if (t < tLunge) {
            const double u = (t - tHurdle) / (tLunge - tHurdle);
            rp.pose = hurdlePose(u);
            pitch = 0.12 - 0.12 * u;
            lift = 0.16 * 4 * u * (1 - u);
        } else {
            const double u = (t - tLunge) / (tReach - tLunge);
            rp.pose = lerpPose(hurdlePose(1), lungePose(u), smooth(0, 0.35, u));
            pitch = 0.05 + 0.55 * smooth(0, 1, u);
        }
        rp.q = Quat::fromAxisAngle({0, 0, 1}, 0) * Quat::fromAxisAngle({0, 1, 0}, pitch);
        rp.p = {x, 0, 0};
        rp.p.z = -footMinZ(body, rp) + lift;
        rps.push_back(rp);
        ts.push_back(t);
        lungeEnd = rp;
        lungeEndX = x;
    }
    // Place the run so the reach covers the gap to the sim's start at the approach speed.
    const double shift = st.pelvis0.x - st.v0.x * (-tReach) - lungeEndX;
    for (auto& rp : rps) rp.p.x += shift;
    lungeEnd.p.x += shift;
    for (size_t i = 0; i < rps.size(); ++i) out.push_back(sampleFromPose(body, rps[i], ts[i]));
    // Reach: joint-space blend into the engine's entry pose, root along a
    // Hermite curve that arrives with the engine's start velocity.
    const double T = -tReach;
    const Vec3 p0 = lungeEnd.p, p1 = st.pelvis0;
    const Vec3 m0 = Vec3{vmax, 0, 0} * T, m1 = st.v0 * T;
    for (double t = tReach; t < -1e-9; t += dt) {
        const double s = (t - tReach) / T;
        const double h00 = 2 * s * s * s - 3 * s * s + 1, h10 = s * s * s - 2 * s * s + s, h01 = -2 * s * s * s + 3 * s * s, h11 = s * s * s - s * s;
        RootPose rp;
        const double b = smooth(0, 1, s);
        rp.pose = lerpPose(lungePose(1), st.entryPose, b);
        rp.q = slerpQ(lungeEnd.q, st.q0, b);
        rp.p = p0 * h00 + m0 * h10 + p1 * h01 + m1 * h11;
        out.push_back(sampleFromPose(body, rp, t));
    }
    // velocities by finite differences
    for (size_t i = 0; i < out.size(); ++i) {
        const size_t a = i ? i - 1 : i, c = i + 1 < out.size() ? i + 1 : i;
        if (c > a) out[i].vcom = (out[c].com - out[a].com) * (1.0 / (out[c].t - out[a].t));
    }
    return out;
}
