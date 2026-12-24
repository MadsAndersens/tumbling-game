#include "runup.hpp"
#include <algorithm>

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
    // loose fists while running, open again before the reach for the floor
    const double start = r.samples.front().t;
    for (auto& s : r.samples)
        s.fist = float(smooth(start + 1.1, start + 1.5, s.t) * (1 - smooth(-0.60, -0.40, s.t)));
    if (pace < 1) for (auto& s : r.samples) { s.t /= pace; s.vcom = s.vcom * pace; }   // the same steps, slower
    return r;
}
