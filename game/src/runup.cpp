#include "runup.hpp"
#include <algorithm>
#include <cmath>

using namespace tumble;

namespace {
#include "run_up_motion.inc"
#include "run_stride_motion.inc"

// Standing start to the left toe-off before the last two steps; time and
// place as in roundOffMotion().
const RefMotion& runUpMotion() {
    static const RefMotion m = motionFromTable("run_up", kRunUpT0, kRunUpDt, kRunUpFrames, kRunUpDofs, kRunUpEvents);
    return m;
}
// Two extra steps and the step back into roundOffMotion(); time and x count
// from the left toe-off it starts at.
const RefMotion& runStrideMotion() {
    static const RefMotion m =
        motionFromTable("run_stride", kRunStrideT0, kRunStrideDt, kRunStrideFrames, kRunStrideDofs, kRunStrideEvents);
    return m;
}

double smooth(double a, double b, double x) {
    const double u = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return u * u * (3 - 2 * u);
}

Vec3 unit(const Vec3& v) { const double n = norm(v); return n > 1e-9 ? v * (1 / n) : Vec3{0, 0, 1}; }
Mat3 about(const Vec3& w, double a) {   // turn by a about the unit axis w
    const double c = std::cos(a), s = std::sin(a), k = 1 - c, v[3] = {w.x, w.y, w.z};
    Mat3 r;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r(i, j) = v[i] * v[j] * k + (i == j ? c : 0);
    r(0, 1) -= w.z * s; r(1, 0) += w.z * s; r(0, 2) += w.y * s; r(2, 0) -= w.y * s; r(1, 2) -= w.x * s; r(2, 1) += w.x * s;
    return r;
}
Mat3 swing(const Vec3& a, const Vec3& b) {   // the smallest turn that brings direction a to b
    const Vec3 x = cross(unit(a), unit(b));
    const double s = norm(x);
    return s < 1e-9 ? Mat3::identity() : about(x * (1 / s), std::atan2(s, dot(unit(a), unit(b))));
}

// The traced film is too coarse to see how a foot is turned: in the clips the planted foot swivelled up to
// 30 degrees on the floor and rolled on its edge, and one step came down 18 cm out to the side. A planted
// foot now keeps its place and its direction, sole level from side to side, and only rolls from heel to toe.
// Hips and everything above stay as they are; the leg follows. Fades out over the last 0.1 s before `end`.
void plantFeet(const Body& body, std::vector<Sample>& v, double end) {
    constexpr double kDeg = kPi / 180;
    const double toeOut = 7 * kDeg;                                  // [GUESS] a runner's feet, nearly straight ahead
    const double nearest = 0.0, widest = 0.08;                       // where the ball may land beside the middle, m [GUESS]
    for (int side = 0; side < 2; ++side) {
        const size_t foot = side ? FootR : FootL, shank = foot - 1, thigh = foot - 2;
        const double out = side ? -1 : 1;
        const Vec3 ball{0.1239, 0.0139 * out, -0.0655};              // as kToes in figure/include/tumble_figure/bone_pose.hpp
        const auto at = [&](const Sample& s) { return s.o[foot] + s.R[foot] * ball; };
        struct Step { size_t a, b; Vec3 p; };                        // first and last picture on the floor, where the ball is
        std::vector<Step> steps;
        for (size_t i = 0; i < v.size(); ++i) {
            if (at(v[i]).z > 0.008) continue;
            if (steps.empty() || i > steps.back().b + 1) steps.push_back({i, i, {}});
            steps.back().b = i;
        }
        if (steps.empty()) continue;
        for (Step& k : steps) {
            for (size_t i = k.a; i <= k.b; ++i) k.p = k.p + at(v[i]) * (1.0 / double(k.b - k.a + 1));
            if (k.a > 0) k.p.y = out * std::clamp(out * k.p.y, nearest, widest);
        }
        Vec3 left;                                                   // the ball in the clip as it left the floor
        for (size_t i = 0, n = 0; i < v.size(); ++i) {
            Sample& s = v[i];
            while (n + 1 < steps.size() && i >= steps[n + 1].a) ++n;   // the step he is in or has just left
            const Step& k = steps[n];
            const bool before = i < k.a, down = !before && i <= k.b, last = n + 1 == steps.size();
            const double since = before ? 1 : s.t - v[std::min(i, k.b)].t, until = before ? v[k.a].t - s.t : last ? 1 : v[steps[n + 1].a].t - s.t;
            const double hold = down ? 1 : std::max(1 - smooth(0, 0.09, since), 1 - smooth(0, 0.09, until));
            const double all = 1 - smooth(end - 0.10, end, s.t);
            if (all <= 0) break;
            // the ball of the foot: still on the floor; in the air what it is moved by goes over from step to step
            Vec3 by;
            if (down) by = k.p - at(s);
            else if (before) by = k.p - at(v[k.a]);
            else {
                by = k.p - left;
                if (!last) by = by + (steps[n + 1].p - at(v[steps[n + 1].a]) - by) * smooth(0, std::min(since + until, 0.16), since);   // (before he passes the other leg)
                const double u = std::sin(kPi * std::clamp(since / (since + until), 0.0, 1.0));
                if (!last) by.y += out * 0.04 * u * u;               // in the clips the shins went through each other as they passed
            }
            if (i == k.b) left = at(s);
            by.z = 0;
            const Vec3 to = at(s) + by * all;
            // across the foot: level, and square to where it points
            const Vec3 across = s.R[foot].col(1), want{-std::sin(out * toeOut), std::cos(out * toeOut), 0};
            const Mat3 whole = swing(across, across + (want - across) * (all * (0.6 + 0.4 * hold)));
            const Mat3 R = whole * s.R[foot];
            const Vec3 ankle = to - R * ball;
            // the leg: knee first, then the whole of it from the hip
            const Vec3 hip = s.o[thigh], tk = s.o[shank] - hip, ka = s.o[foot] - s.o[shank];
            const double a = norm(tk), b = norm(ka), reach = std::min(norm(ankle - hip), a + b - 0.001);
            const double now = std::acos(std::clamp(dot(unit(tk), unit(ka)), -1.0, 1.0));
            const double then = std::acos(std::clamp((reach * reach - a * a - b * b) / (2 * a * b), -1.0, 1.0));
            const Mat3 bend = about(s.R[thigh].col(1), then - now);
            const Mat3 turn = swing(tk + bend * ka, ankle - hip);
            s.R[shank] = turn * bend * s.R[shank];
            s.R[thigh] = turn * s.R[thigh];
            s.o[shank] = hip + turn * tk;
            s.o[foot] = s.o[shank] + turn * (bend * ka);
            s.R[foot] = R;
            for (size_t c = 0; c < s.cp.size() && c < body.contacts().size(); ++c) {
                const ContactPoint& q = body.contacts()[c];
                if (size_t(q.seg) == foot) s.cp[c] = s.o[foot] + R * q.local;
            }
        }
    }
}
}  // namespace

double runUpLeaveTime() { return runUpMotion().event("leave"); }

void shiftSample(Sample& s, double dt, double dx) {
    s.t += dt;
    s.com.x += dx;
    for (auto& o : s.o) o.x += dx;
    for (auto& c : s.cp) c.x += dx;
}

RunUp makeRunUp(const Body& body, bool extraSteps, double pace) {
    const RefMotion &run = runUpMotion(), &stride = runStrideMotion(), &ro = roundOffMotion();
    RunUp r;
    // each part without its last sample: the next part (or the simulation) starts there
    auto add = [&](const RefMotion& m, double t0, double t1, double dt, double dx) {
        std::vector<Sample> v = motionSamples(body, m, t0, t1);
        v.pop_back();
        for (auto& s : v) {
            shiftSample(s, dt, dx);
            r.samples.push_back(std::move(s));
        }
    };
    const double leave = runUpLeaveTime();
    if (extraSteps) {
        // the stride replaces the traced step from here to the right toe-off
        const double join = ro.event("rightFootOff"), T = stride.event("join");
        const double longer = T - (join - leave), x0 = run.at(leave).p.x;
        r.handX = x0 + stride.at(T).p.x - ro.at(join).p.x;
        add(run, run.t0(), leave, -longer, 0);
        add(stride, 0, T, leave - longer, x0);
        add(ro, join, 0, 0, r.handX);
    } else {
        add(run, run.t0(), leave, 0, 0);
        add(ro, leave, 0, 0, 0);
    }
    plantFeet(body, r.samples, ro.event("rightFootOff") + 0.06);   // the round-off itself starts with the hurdle after that step
    // loose fists while running, open again before the reach for the floor
    const double start = r.samples.front().t;
    for (auto& s : r.samples)
        s.fist = float(smooth(start + 1.1, start + 1.5, s.t) * (1 - smooth(-0.60, -0.40, s.t)));
    if (pace < 1) for (auto& s : r.samples) { s.t /= pace; s.vcom = s.vcom * pace; }   // the same steps, slower
    return r;
}

std::vector<Sample> makeRunToBed(const Body& body, const FrontSalto::Setting& s, double floor, double pace) {
    const RefMotion m = runOntoBed(body, runUpMotion(), runUpLeaveTime(), s, floor, pace);
    std::vector<Sample> v = motionSamples(body, m, m.t0(), m.t1());
    v.pop_back();
    const double leave = m.event("leave"), start = v.front().t;
    const auto raise = [&](double by) {
        for (auto& k : v) {
            k.com.z += by;
            for (auto& o : k.o) o.z += by;
            for (auto& c : k.cp) c.z += by;
        }
    };
    raise(-floor);   // (the feet are planted on z = 0)
    plantFeet(body, v, leave + 0.10);
    raise(floor);
    for (auto& k : v) k.fist = float(smooth(start + 1.1, start + 1.5, k.t) * (1 - smooth(leave - 0.1, leave + 0.15, k.t)));
    return v;
}
