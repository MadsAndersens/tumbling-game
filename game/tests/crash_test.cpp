// Falls (the ragdoll of ../code) in whole passes: he goes on from the pose he came down in,
// nothing jumps, he stays in one piece and out of the floor, and lies still in the end.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <future>
#include <string>
#include <thread>
#include <vector>
#include "game.hpp"

using namespace tumble;

namespace {
int bad = 0;
void check(bool ok, const char* what, double v, double limit) {
    if (!ok) ++bad;
    std::printf("  %s %-62s %8.3f (limit %.3f)\n", ok ? "ok  " : "FAIL", what, v, limit);
}

struct Plan { int whips; std::vector<Key> keys; double hold; bool air; double skill; };   // the keys go down at the takeoff and are held for so long
struct Fall { std::string what, script; bool fell = false, over = false; double from = 0, lasts = 0, far = 0, side = 0, top = 0, jump = 0, start = 0, under = 0, last = 0; int hops = 0, part = 0, lastPart = 0; double when = 0; Vec3 end; };

double angle(const Mat3& a, const Mat3& b) {
    const Mat3 d = a.transpose() * b;
    return std::acos(std::clamp((d(0, 0) + d(1, 1) + d(2, 2) - 1) / 2, -1.0, 1.0));
}

Fall fly(const Plan& p) {
    static const Body body;
    Fall f;
    auto run = LiveRun::freePlay(SkillId::Whip, true, Athlete{p.skill, p.skill, p.skill, p.skill, p.skill}, p.air);
    run->goAtOnce();
    std::vector<KeyEvent> ev;
    std::string press;   // the same keys for the game's --script
    auto note = [&](const char* k, int d) { char b[40]; std::snprintf(b, sizeof b, "%s%.3f:%s:%d", press.empty() ? "" : ",", run->time(), k, d); press += b; };
    auto name = [](Key k) { return k == Key::Left ? "left" : k == Key::Up ? "up" : "shift"; };
    bool pressed = false, up = false;
    double off = 0, t0 = -1;
    while (!run->done() && run->time() < 25) {
        const int cur = run->currentElement();
        if (!pressed && run->time() > 0 && cur == p.whips && run->timeToTouchdown() < 0.05) { ev.push_back({Key::Space, true, run->time(), int(chooseFly(false, false, false, false, 1))}); pressed = true; note("space", 1); }
        if (pressed && !up && off == 0 && cur == p.whips + 1) { off = run->time(); for (Key k : p.keys) { ev.push_back({k, true, off}); note(name(k), 1); } }
        if (off > 0 && !up && run->time() > off + p.hold) { up = true; for (Key k : p.keys) { ev.push_back({k, false, run->time()}); note(name(k), 0); } }
        run->advance(run->time() + 0.004, ev, 1e9);
        if (t0 < 0 && run->fell()) t0 = run->time();
    }
    const PassOutcome o = run->outcome();
    f.script = press;
    f.what = std::to_string(p.whips) + " whips, " + std::to_string(p.keys.size()) + " keys " + std::to_string(p.hold).substr(0, 4) + " s" + (p.skill < 1 ? ", weak" : "") + (p.air ? ", air track" : "");
    f.fell = o.crashed; f.over = o.reason == "over-rotated";
    const auto& s = run->timeline().s;
    if (!f.fell || t0 < 0) return f;
    f.lasts = s.back().t - t0;
    size_t n0 = 0;
    while (n0 + 1 < s.size() && s[n0].t < t0 - 0.006) ++n0;
    f.from = s[n0].com.x;
    bool down = true;
    for (size_t n = n0; n + 1 < s.size(); ++n) {
        const Sample &a = s[n], &b = s[n + 1];
        const double dt = std::max(1e-3, b.t - a.t);
        for (int i = 0; i < kNumSeg; ++i) {
            const double turn = angle(a.R[i], b.R[i]) / dt * 180 / kPi;
            if (turn > f.jump) { f.jump = turn; f.part = i; f.when = a.t - t0; }
            if (n > 0 && b.t < t0 + 0.02 && a.t - s[n - 1].t > 1e-3) f.start = std::max(f.start, norm((b.o[i] - a.o[i]) / dt - (a.o[i] - s[n - 1].o[i]) / (a.t - s[n - 1].t)) * dt);
            // the joints and the ends of the limbs: not lower than the hall floor, nor in the track further than it gives
            const Vec3 e = b.o[i] + b.R[i] * body.segments()[i].distal;
            f.under = std::max(f.under, -0.3 - std::min(e.z, b.o[i].z));
        }
        double low = 9;
        for (const auto& c : b.cp) low = std::min(low, c.z);
        if (low > 0.02 && down) ++f.hops;
        down = low <= 0.02;
        if (b.t > t0 + 0.4) f.top = std::max(f.top, b.com.z);   // (thrown up again, not on his way down)
        f.side = std::max(f.side, std::fabs(b.com.y));
    }
    f.end = s.back().com;
    f.far = f.end.x - f.from;
    for (int i = 0; i < kNumSeg; ++i) { const double v = norm(s.back().o[i] - s[s.size() - 13].o[i]) / 0.05; if (v > f.last) { f.last = v; f.lastPart = i; } }
    return f;
}
}  // namespace

int main(int argc, char**) {
    std::vector<Plan> plans;
    LiveRun::level() = 2;
    // on the hardest level: held too long by a good one, and let go early, or too much tried, by a weaker one
    for (int w : {1, 2, 3, 4, 5}) {
        for (double h : {0.62, 1.1}) plans.push_back({w, {Key::Left}, h, false, 1});
        plans.push_back({w, {Key::Left}, 1.1, true, 1});
        for (double h : {0.3, 0.5, 0.75}) {
            plans.push_back({w, {Key::Up}, h, false, 0.3});
            plans.push_back({w, {Key::Up, Key::Shift}, h, false, 0.3});
            plans.push_back({w, {Key::Up}, h, true, 0.1});
        }
    }
    std::vector<Fall> falls(plans.size());
    std::vector<std::future<void>> jobs;
    std::atomic<size_t> next{0};
    for (unsigned j = 0; j < std::max(2u, std::thread::hardware_concurrency()); ++j)
        jobs.push_back(std::async(std::launch::async, [&] { for (size_t i; (i = next++) < plans.size();) falls[i] = fly(plans[i]); }));
    for (auto& j : jobs) j.get();
    Fall w; int n = 0, over = 0, hops = 0;
    double least = 99;
    for (const Fall& f : falls) {
        if (argc > 1 && f.fell) std::printf("%-36s fell %d over %d: %.2f s, %5.2f m on, %.2f m aside, %.2f m high, %d hops, fastest turn %.0f deg/s (%s, %.2f s), start %.3f m, under %.3f m, last %.2f m/s (%s), ends %.2f\n", f.what.c_str(), f.fell, f.over, f.lasts, f.far, f.side, f.top, f.hops, f.jump, segName(f.part), f.when, f.start, f.under, f.last, segName(f.lastPart), f.end.z), std::printf("     %s\n", f.script.c_str());
        if (!f.fell) continue;
        ++n; over += f.over; hops += f.hops > 0; least = std::min(least, f.lasts);
        w.lasts = std::max(w.lasts, f.lasts); w.far = std::max(w.far, std::fabs(f.far)); w.side = std::max(w.side, f.side); w.top = std::max(w.top, f.top);
        w.jump = std::max(w.jump, f.jump); w.start = std::max(w.start, f.start); w.under = std::max(w.under, f.under); w.last = std::max(w.last, f.last); w.end.z = std::max(w.end.z, f.end.z);
    }
    std::printf("%d falls of %zu passes, %d of them over-rotated, %d times he is thrown up again\n", n, falls.size(), over, hops);
    check(n >= 8 && over > 0 && over < n, "falls of both kinds", n, 8);
    check(least > 1.5, "each of them plays out (shortest, s)", least, 1.5);
    check(w.lasts < 6.5, "... and comes to an end (longest, s)", w.lasts, 6.5);
    check(hops * 2 > n, "he is thrown up again, more often than not", double(hops) / std::max(1, n), 0.5);
    check(w.start < 0.035, "at the touch he goes on as he was moving (m off, 1/240 s)", w.start, 0.035);
    check(w.jump < 5000, "no part is whipped round (deg/s)", w.jump, 5000);
    check(w.under < 0.04, "nothing goes through the hall floor (m)", w.under, 0.04);
    check(w.top < 2.6, "no higher than from a mini-tramp (centre of mass, m)", w.top, 2.6);
    check(w.far < 9, "he stays near the place (m along)", w.far, 9);
    check(w.side < 3.2, "... and on the mats (m aside)", w.side, 3.2);
    check(w.last < 0.3 && w.end.z < 0.45, "in the end he lies still (fastest joint, m/s)", w.last, 0.3);
    std::printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad ? 1 : 0;
}
