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

constexpr double kFrom = -1.344, kPairFrom = -1.820, kStrideTo = 0.483;   // left toe-offs, he looks the same in all three

// The run-up with more running in it, for a run onto a trampoline: his third left toe-off (kFrom) comes round
// again in the traced pieces, so whole steps can be put in there. `fours`: times four steps (the last two of the
// run-up and two of the extra pair, 6.2 m), and `pairs` times the two steps before (2.6 m, played
// faster so that they fit his speed by then). From kFrom on it ends as runUpMotion() does, at the same times.
RefMotion longRunUp(int fours, int pairs) {
    constexpr double kDt = 1.0 / 240, kFade = 0.20;
    const RefMotion &run = runUpMotion(), &stride = runStrideMotion();
    const double leave = runUpLeaveTime();
    std::vector<MotionFrame> f;
    MotionState at = run.at(run.t0());                               // where the piece before left him
    Vec3 dp, dv, da[kNumSeg], dad[kNumSeg], dr, drd;                 // what the next piece starts off from it, faded out
    double x = 0, over = 0;                                          // over: time into the next piece the last sample is short of
    const auto turned = [](const Quat& a, const Quat& b) {           // from b to a, as a small turn
        const Quat d = a * Quat{b.w, -b.x, -b.y, -b.z};
        return Vec3{d.x, d.y, d.z} * (d.w < 0 ? -2.0 : 2.0);
    };
    const auto play = [&](const RefMotion& m, double t0, double t1, double r0, double r1, bool joins) {   // r0, r1: how fast, at its ends
        const double T = 2 * (t1 - t0) / (r0 + r1);
        const auto state = [&](double u) {
            MotionState k = m.at(t0 + r0 * u + (r1 - r0) * u * u / (2 * T));
            const double r = r0 + (r1 - r0) * u / T;
            k.v = k.v * r; k.w = k.w * r;
            for (int j = 0; j < kNumSeg; ++j) k.ad[j] = k.ad[j] * r;
            return k;
        };
        const MotionState b = state(0);
        if (joins) {
            x = at.p.x - b.p.x;
            dp = {0, at.p.y - b.p.y, at.p.z - b.p.z}; dv = at.v - b.v;
            dr = turned(at.q, b.q); drd = at.w - b.w;
            for (int j = 0; j < kNumSeg; ++j) { da[j] = at.a[j] - b.a[j]; dad[j] = at.ad[j] - b.ad[j]; }
        }
        const auto shown = [&](double u) {
            MotionState k = state(u);
            k.p.x += x;
            if (joins) {
                const double s = std::min(u / kFade, 1.0), p = (1 + 2 * s) * (1 - s) * (1 - s), v = kFade * s * (1 - s) * (1 - s);
                k.p = k.p + dp * p + dv * v;
                const Vec3 w = dr * p + drd * v;
                k.q = (Quat{1, w.x / 2, w.y / 2, w.z / 2}.normalized() * k.q).normalized();
                for (int j = 0; j < kNumSeg; ++j) k.a[j] = k.a[j] + da[j] * p + dad[j] * v;
            }
            return k;
        };
        double u = over;
        for (; u < T - 1e-9; u += kDt) { const MotionState k = shown(u); f.push_back({k.p, k.q, k.a}); }
        over = u - T;
        at = state(T);
        at.p.x += x;
    };
    play(run, run.t0(), kFrom, 1, 1, false);
    const size_t toSpeed = f.size();                                 // the run-up as traced ends here
    for (int i = 0; i < pairs; ++i) play(run, kPairFrom, kFrom, 1.18, 1, true);
    for (int i = 0; i < fours; ++i) {
        play(run, kFrom, leave, 1, 1, true);
        play(stride, 0, kStrideTo, 1, 1, true);
    }
    play(run, kFrom, run.t1(), 1, 1, true);
    const double t0 = run.t1() + over - double(f.size()) * kDt;   // (the last sample is kDt - over short of the end)
    const double up = t0 + double(toSpeed) * kDt - 0.5;
    return RefMotion("run_up_long", t0, kDt, std::move(f), {{"leave", leave}, {"up", up}});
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
// The run-up to a trampoline as filmed from the side (Face Off League final 2025, at 24 pictures a second): once
// he is up to speed his trunk leans about 10 degrees forward, not the 33 of the run into a round-off, and in the
// last step both arms swing up over his head. Where his hips and legs are does not change.
RefMotion runTall(const Body& body, const RefMotion& m) {
    constexpr double kDeg = kPi / 180, kPelvis = 13 * kDeg, kSpine = 5 * kDeg;   // by how much he straightens up (the spine twice)
    const double leave = runUpLeaveTime(), up = m.event("up");
    std::vector<MotionFrame> f = m.frames();
    const double dt = (m.t1() - m.t0()) / double(f.size() - 1);
    for (size_t i = 0; i < f.size(); ++i) {
        const double t = m.t0() + double(i) * dt, w = smooth(up, up + 0.9, t), arms = smooth(leave - 0.32, leave - 0.04, t);
        MotionFrame& k = f[i];
        const auto o = body.fk(k.a).o;
        const Vec3 hips = (o[ThighL] + o[ThighR]) * 0.5;
        const Mat3 before = k.q.toMat();
        k.q = (k.q * Quat::fromAxisAngle({0, 1, 0}, -kPelvis * w)).normalized();
        k.p = k.p + before * hips - k.q.toMat() * hips;
        k.a[HipL].x -= kPelvis * w; k.a[HipR].x -= kPelvis * w;
        k.a[Lumbar].x -= kSpine * w; k.a[Thoracic].x -= kSpine * w;
        for (int j : {ShoulderL, ShoulderR}) k.a[j] = k.a[j] + (Vec3{165, 12, 0} * kDeg - k.a[j]) * arms;
        for (int j : {ElbowL, ElbowR}) k.a[j].x += (20 * kDeg - k.a[j].x) * arms;
    }
    return RefMotion("run_tall", m.t0(), dt, std::move(f), {{"leave", leave}});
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

std::vector<Sample> makeRunToBed(const Body& body, const FrontSalto::Setting& s, double floor, double room, double pace) {
    // as many steps as there is room for, half a metre from where the strip starts
    const double shortest = -runOntoBed(body, runTall(body, longRunUp(0, 0)), runUpLeaveTime(), s, floor, pace).frames().front().p.x;
    const double four = runUpMotion().at(runUpLeaveTime()).p.x - runUpMotion().at(kFrom).p.x + runStrideMotion().at(kStrideTo).p.x, two = runUpMotion().at(kFrom).p.x - runUpMotion().at(kPairFrom).p.x;
    const double left = std::max(0.0, room - 0.5 - shortest);
    const int fours = int(left / four), pairs = int((left - fours * four) / two);
    const RefMotion m = runOntoBed(body, runTall(body, longRunUp(fours, pairs)), runUpLeaveTime(), s, floor, pace);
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
