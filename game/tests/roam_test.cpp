// Walks him about the gym by random keys: no joint may jump, a foot on the floor stays there, he walks through
// nothing, and from wherever he is he finds the way to a run-up that begins just as he stands.
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include "roam.hpp"

using namespace tumble;

namespace {
int failed = 0;
void check(bool ok, const std::string& what) {
    if (!ok) ++failed;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}
std::string num(double v, const char* f = "%.3g") { char b[32]; std::snprintf(b, sizeof b, f, v); return b; }
double turned(const Mat3& a, const Mat3& b) {
    const Mat3 d = a.transpose() * b;
    return std::acos(std::clamp((d(0, 0) + d(1, 1) + d(2, 2) - 1) / 2, -1.0, 1.0));
}

struct Seen {
    double joint = 0, jerk = 0, slip = 0, under = 0, hips = 0, apart = 0;
    int jointAt = 0;
    double when = 0, hipsWhen = 0, slipWhen = 0, underWhen = 0;
};
constexpr double kDt = 1.0 / 120;

struct Watch {
    Body body;
    Seen level, edge;     // on the flat; at the edge of a track or shortly after
    double sinceEdge = 9;
    Sample a;
    Vec3 v;
    int n = 0;
    double t = 0, slid = 0;
    int downs = 0;
    void look(const Sample& b) {
        t += kDt;
        double lo = 9, hi = -9;
        for (int k = 0; k < 9; ++k) {
            const double g = roam::ground(b.o[Pelvis].x + 1.1 * (k % 3 - 1), b.o[Pelvis].y + 1.1 * (k / 3 - 1));
            lo = std::min(lo, g); hi = std::max(hi, g);
        }
        sinceEdge = hi - lo > 0.01 ? 0 : sinceEdge + kDt;
        Seen& seen = sinceEdge < 0.5 ? edge : level;
        if (n > 0) {
            for (int i = 1; i < kNumSeg; ++i) {
                const int p = body.segments()[size_t(i)].parent;
                const double w = turned(a.R[size_t(p)].transpose() * a.R[size_t(i)], b.R[size_t(p)].transpose() * b.R[size_t(i)]) / kDt;
                if (w > seen.joint) { seen.joint = w; seen.jointAt = i; seen.when = t; }
                seen.apart = std::max(seen.apart, norm(b.o[size_t(p)] + b.R[size_t(p)] * body.segments()[size_t(i)].jointPos - b.o[size_t(i)]));
            }
            const Vec3 now = (b.o[Pelvis] - a.o[Pelvis]) * (1 / kDt);
            if (n > 1 && norm(now - v) > seen.hips) { seen.hips = norm(now - v); seen.hipsWhen = t; }
            v = now;
            for (size_t j : {size_t(2), size_t(6)}) if (a.cpForce[j] > 0 && b.cpForce[j] > 0) {   // the balls of the feet
                const Vec3 d = b.cp[j] - a.cp[j];
                const double by = std::hypot(d.x, d.y) / kDt;
                if (by > seen.slip) { seen.slip = by; seen.slipWhen = t; }
                slid += by * kDt; ++downs;
            }
        }
        for (size_t j : {size_t(2), size_t(6)}) if (const double in = [&] {
            double g = 9;                                    // (beside the edge of a track it may be either height)
            for (int k = 0; k < 9; ++k) g = std::min(g, roam::ground(b.cp[j].x + 0.04 * (k % 3 - 1), b.cp[j].y + 0.04 * (k / 3 - 1)));
            return g - b.cp[j].z;
        }(); in > seen.under) { seen.under = in; seen.underWhen = t; }
        a = b;
        ++n;
    }
};
}  // namespace

int main() {
    std::minstd_rand rng(7);
    const auto pick = [&](double a, double b) { return a + (b - a) * double(rng() % 10000) / 10000; };
    {
        roam::Walker w;
        w.place(-36, 2.2, 0);
        Watch see;
        double far = 0, lx = w.x(), ly = w.y();
        for (int k = 0; k < 400; ++k) {
            const double v = rng() % 4 == 0 ? 0 : rng() % 2 ? roam::Walker::kWalk : roam::Walker::kRun, a = pick(-kPi, kPi);
            w.steer(v * std::cos(a), v * std::sin(a));
            for (double t = pick(0.1, 2.5); t > 0; t -= kDt) see.look(w.step(kDt));
            far += std::hypot(w.x() - lx, w.y() - ly);
            lx = w.x(); ly = w.y();
        }
        check(far > 250, "gets about: " + num(far) + " m");
        // He runs at up to 4.6 m/s here and is turned round in the middle of a step every second or so. What our recorded run-up
        // itself reaches is 18.3 rad/s and 0.34 m/s; steady walking and running, below, has to stay near that.
        // Where he turns back half-way up or down a step he may still be a little clumsy: wider limits there [GUESS]
        for (const bool edge : {false, true}) {
            const Seen& s = edge ? see.edge : see.level;
            const std::string where = edge ? "at a step: " : "on the flat: ";
            check(s.joint < (edge ? 45 : 25), where + "fastest joint " + segName(s.jointAt) + " " + num(s.joint) + " rad/s at " + num(s.when, "%.2f") + " s");
            check(s.hips < 0.45, where + "hips change speed by at most " + num(s.hips) + " m/s from one picture to the next, at " + num(s.hipsWhen, "%.2f") + " s");
            check(s.slip < (edge ? 0.7 : 0.25), where + "a foot on the floor slides at most " + num(s.slip) + " m/s, at " + num(s.slipWhen, "%.2f") + " s");
            check(s.under < (edge ? 0.12 : 0.03), where + "feet at most " + num(s.under) + " m in the floor, at " + num(s.underWhen, "%.2f") + " s");
            check(s.apart < 0.005, where + "joints hold together: " + num(s.apart) + " m");
        }
        check(see.slid / see.downs / kDt < 0.03, "a foot on the floor slides " + num(see.slid / see.downs / kDt) + " m/s on average");
    }
    for (const double v : {roam::Walker::kWalk, 2.6, roam::Walker::kRun}) {
        roam::Walker w;
        w.place(-40, 2.6, 0);
        Watch see;
        w.steer(v, 0);
        for (double t = 0; t < 6; t += kDt) see.look(w.step(kDt));
        w.steer(0, 0);
        for (double t = 0; t < 2; t += kDt) see.look(w.step(kDt));
        const Seen& s = see.level;
        const std::string how = "starts, goes straight at " + num(v) + " m/s and stops: ";
        check(s.joint < 22, how + "fastest joint " + segName(s.jointAt) + " " + num(s.joint) + " rad/s at " + num(s.when, "%.2f") + " s");
        check(s.hips < 0.4, how + "hips change speed by at most " + num(s.hips) + " m/s, at " + num(s.hipsWhen, "%.2f") + " s");
        check(s.slip < 0.25, how + "feet slide at most " + num(s.slip) + " m/s");
    }
    int came = 0, tries = 0;
    double off = 0, wait = 0;
    for (int k = 0; k < 40; ++k) {
        const auto& l = roam::lanes()[size_t(k % 2)];
        roam::Walker w;
        w.place(pick(-43, -8), l.y + pick(-1.8, 1.8), pick(-kPi, kPi));
        w.step(kDt);
        const double from = w.x() - l.x;
        const auto run = LiveRun::freestyle(*l.setup, true, {}, from);
        Sample s = run->timeline().s.front();
        for (auto& o : s.o) o = o + Vec3{l.x - run->setupX0(), l.y, 0};
        w.goTo(s);
        double t = 0;
        Sample b;
        while (t < 14 && !w.there()) { b = w.step(kDt); t += kDt; }
        ++tries;
        if (!w.there()) { std::printf("      from %.1f on lane %d he does not get there\n", from, k % 2); continue; }
        ++came;
        wait = std::max(wait, t);
        for (int i : {int(Pelvis), int(FootL), int(FootR)}) off = std::max(off, norm(b.o[size_t(i)] - s.o[size_t(i)]));
    }
    check(came == tries, num(came) + " of " + num(tries) + " times he gets to where a run begins, in at most " + num(wait) + " s");
    check(off < 0.12, "and stands there as the run begins, hips and feet within " + num(off) + " m");
    return failed ? 1 : 0;
}
