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
#include "runup.hpp"

using namespace tumble;

namespace {
int bad = 0;
void check(bool ok, const char* what, double v, double limit) {
    if (!ok) ++bad;
    std::printf("  %s %-62s %8.3f (limit %.3f)\n", ok ? "ok  " : "FAIL", what, v, limit);
}

struct Plan { int whips; std::vector<Key> keys; double hold; bool air; double skill; int setup = -1; bool half = false; };   // the keys go down at the takeoff and are held for so long.
// setup: over this one (readySetups, then random ones) instead; whips: after how many skills
struct Fall { std::string what, script; bool fell = false, over = false; double from = 0, lasts = 0, far = 0, side = 0, top = 0, jump = 0, start = 0, under = 0, deep = 0, last = 0; int part = 0, lastPart = 0; double when = 0; Vec3 end; };

Setup course(int n) { return n < int(readySetups().size()) ? readySetups()[n] : randomSetup(unsigned(n)); }

double angle(const Mat3& a, const Mat3& b) {
    const Mat3 d = a.transpose() * b;
    return std::acos(std::clamp((d(0, 0) + d(1, 1) + d(2, 2) - 1) / 2, -1.0, 1.0));
}

Fall fly(const Plan& p) {
    static const Body body;
    Fall f;
    const Athlete who{p.skill, p.skill, p.skill, p.skill, p.skill};
    const Setup set = p.setup >= 0 ? course(p.setup) : Setup{};
    auto run = p.setup >= 0 ? LiveRun::freestyle(set, true, who) : LiveRun::freePlay(SkillId::Whip, true, who, p.air);
    run->goAtOnce();
    const auto ground = [&](double x) { return p.setup >= 0 ? set.zAt(x - run->setupX0()) : 0.0; };
    const bool front = p.setup >= 0 && run->frontFirst();
    int tap = 0;
    std::vector<KeyEvent> ev;
    std::string press;   // the same keys for the game's --script
    auto note = [&](const char* k, int d) { char b[40]; std::snprintf(b, sizeof b, "%s%.3f:%s:%d", press.empty() ? "" : ",", run->time(), k, d); press += b; };
    auto name = [](Key k) { return k == Key::Left ? "left" : k == Key::Up ? "up" : "shift"; };
    bool pressed = false, up = false;
    double off = 0, t0 = -1;
    if (front) { ev.push_back({Key::Space, true, 0.0, int(chooseFly(false, false, false, false, 1))}); press = "0.000:space:1"; }
    while (!run->done() && run->time() < 25) {
        const int cur = run->currentElement();
        if (front && p.half && tap < 2 && run->air().valid) {   // (a tap on Shift: the half out)
            const bool down = tap++ == 0;
            ev.push_back({Key::Shift, down, run->time()}); note("shift", down);
        }
        if (front && p.whips == 0 && !up && off == 0 && run->air().valid) { pressed = true; off = run->time(); for (Key k : p.keys) { ev.push_back({k, true, off}); note(name(k), 1); } }
        if (!pressed && run->time() > 0 && cur == p.whips && run->timeToTouchdown() < 0.05) { ev.push_back({Key::Space, true, run->time(), int(chooseFly(false, false, false, false, 1))}); pressed = true; note("space", 1); }
        if (pressed && !up && off == 0 && cur == p.whips + 1) { off = run->time(); for (Key k : p.keys) { ev.push_back({k, true, off}); note(name(k), 1); } }
        if (off > 0 && !up && run->time() > off + p.hold) { up = true; for (Key k : p.keys) { ev.push_back({k, false, run->time()}); note(name(k), 0); } }
        run->advance(run->time() + 0.004, ev, 1e9);
        if (t0 < 0 && run->fell()) t0 = run->time();
    }
    const PassOutcome o = run->outcome();
    f.script = press;
    f.what = (p.setup >= 0 ? setupText(set) + (p.half ? " | half, " : " | ") : "") + std::to_string(p.whips) + " whips, " + std::to_string(p.keys.size()) + " keys " + std::to_string(p.hold).substr(0, 4) + " s" + (p.skill < 1 ? ", weak" : "") + (p.air ? ", air track" : "");
    f.fell = o.crashed; f.over = o.reason == "over-rotated";
    const auto& s = run->timeline().s;
    if (!f.fell || t0 < 0) return f;
    f.lasts = s.back().t - t0;
    size_t n0 = 0;
    while (n0 + 1 < s.size() && s[n0].t < t0 - 0.006) ++n0;
    f.from = s[n0].com.x;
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
        for (const auto& c : b.cp) f.deep = std::max(f.deep, ground(c.x) - c.z);
        if (b.t > t0 + 0.4) f.top = std::max(f.top, b.com.z - ground(b.com.x));   // (not on his way down)
        f.side = std::max(f.side, std::fabs(b.com.y));
    }
    f.end = s.back().com;
    f.end.z -= ground(f.end.x);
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
        for (double h : {1.1, 1.25}) plans.push_back({w, {Key::Left}, h, true, 1});   // (the longer one comes down on his knees out of a triple)
        for (double h : {0.3, 0.5, 0.75}) {
            plans.push_back({w, {Key::Up}, h, false, 0.3});
            plans.push_back({w, {Key::Up, Key::Shift}, h, false, 0.3});
            plans.push_back({w, {Key::Up}, h, true, 0.1});
        }
    }
    const size_t level = plans.size();
    for (int n = 0; n < 10; ++n)
        for (int w : {0, 2, 3, 5}) for (double h : {0.25, 0.5, 1.3}) for (bool half : {false, true})
            plans.push_back({w, {Key::Left}, h, false, h > 1 ? 1.0 : 0.3, n, half});
    std::vector<Fall> falls(plans.size());
    std::vector<std::future<void>> jobs;
    std::atomic<size_t> next{0};
    for (unsigned j = 0; j < std::max(2u, std::thread::hardware_concurrency()); ++j)
        jobs.push_back(std::async(std::launch::async, [&] { for (size_t i; (i = next++) < plans.size();) falls[i] = fly(plans[i]); }));
    for (auto& j : jobs) j.get();
    const auto judge = [&, verbose = argc > 1](size_t from, size_t to) {
        Fall w; int n = 0, over = 0, onAir = 0;
        double airDeep = 0, hardDeep = 0;
        double least = 99;
        for (size_t i = from; i < to; ++i) {
            const Fall& f = falls[i];
            if (verbose && f.fell) std::printf("%-36s fell %d over %d: %.2f s, %5.2f m on, %.2f m aside, %.2f m high, fastest turn %.0f deg/s (%s, %.2f s), start %.3f m, under %.3f m, last %.2f m/s (%s), ends %.2f\n", f.what.c_str(), f.fell, f.over, f.lasts, f.far, f.side, f.top, f.jump, segName(f.part), f.when, f.start, f.under, f.last, segName(f.lastPart), f.end.z), std::printf("     %s\n", f.script.c_str());
            if (!f.fell) continue;
            if (plans[i].air) { ++onAir; airDeep = std::max(airDeep, f.deep); } else hardDeep = std::max(hardDeep, f.deep);
            ++n; over += f.over; least = std::min(least, f.lasts);
            w.lasts = std::max(w.lasts, f.lasts); w.far = std::max(w.far, std::fabs(f.far)); w.side = std::max(w.side, f.side); w.top = std::max(w.top, f.top);
            w.jump = std::max(w.jump, f.jump); w.start = std::max(w.start, f.start); w.under = std::max(w.under, f.under); w.last = std::max(w.last, f.last); w.end.z = std::max(w.end.z, f.end.z);
        }
        std::printf("%d falls of %zu passes, %d of them over-rotated\n", n, to - from, over);
        check(n >= 8 && over > 0 && over < n, "falls of both kinds", n, 8);
        check(least > 1.5, "each of them plays out (shortest, s)", least, 1.5);
        check(w.lasts < 6.5, "... and comes to an end (longest, s)", w.lasts, 6.5);
        check(w.start < 0.035, "at the touch he goes on as he was moving (m off, 1/240 s)", w.start, 0.035);
        check(w.jump < 5000, "no part is whipped round (deg/s)", w.jump, 5000);
        check(w.under < 0.04, "nothing goes through the hall floor (m)", w.under, 0.04);
        if (from == 0) check(onAir > 0 && airDeep > 0.05 && airDeep < 0.14, "a hard pumped air track gives no deeper under him (m)", airDeep, 0.14);
        if (from == 0) check(hardDeep < 0.14, "... nor do the track and the landing mat (m)", hardDeep, 0.14);
        check(w.top < 0.5, "he stays down (centre of mass from 0.4 s on, m)", w.top, 0.5);
        check(w.far < 3, "... near the place (m along)", w.far, 3);
        check(w.side < 1, "... and on the track (m aside)", w.side, 1);
        check(w.last < 0.3 && w.end.z < 0.45, "in the end he lies still (fastest joint, m/s)", w.last, 0.3);
    };
    judge(0, level);
    std::printf("over freestyle setups: ");
    judge(level, plans.size());
    // Dropped (on his feet, 0.2 m) in the middle of every piece he comes to lie on what is drawn there: its top, or
    // the hall floor where he runs up to a mini-tramp without a strip.
    double off = 0, bare = 0;
    for (int c = 0; c < 10; ++c) {
        const Setup set = course(c);
        for (int i = 0; i < int(set.pieces.size()); ++i) {
            const double x = set.start(i) + set.pieces[i].length / 2;
            Body body;
            Kinematics k = Simulator(body).kinematics();
            const Vec3 to{x - k.origin[Pelvis].x, 0, set.zAt(x) + 1.15 - k.origin[Pelvis].z};
            for (auto& o : k.origin) o += to;
            for (auto& v : k.segVel) v = {0, 0, -1};
            for (auto& w : k.segOmega) w = {0, 1.5, 0};
            Ragdoll r(body, k, Ragdoll::course(set, 0));
            while (!r.done() && r.time() < 8) r.step(1e-3);
            const auto v = r.view();
            const Vec3 hips = v.origin[Pelvis];
            const double gap = std::fabs(hips.z - set.zAt(hips.x) - 0.1);   // (lying, the hips are about 0.1 m up)
            if (argc > 1) std::printf("  dropped on %s of %s: hips %.2f m over it, %.2f m from where he was dropped\n", pieceSpec(set.pieces[i].kind).name, set.name.c_str(), hips.z - set.zAt(hips.x), hips.x - x);
            off = std::max(off, gap);
            if (i == 0 && set.runOnFloor()) bare = std::max(bare, gap);
        }
    }
    check(bare < 0.1, "he lies on the hall floor where there is no strip (hips, m off)", bare, 0.1);
    check(off < 0.1, "... and on every other piece (hips, m off)", off, 0.1);
    // Flat on his front at 6 m/s into the soft mat of a setup: in deep, not to the floor, and not thrown back.
    {
        const Setup set = course(1);
        const int m = int(set.pieces.size()) - 1;
        const double x = set.start(m) + 3, top = set.zAt(x);
        Body body;
        Kinematics k = Simulator(body).kinematics();
        const Mat3 lie = Quat::fromAxisAngle({0, 1, 0}, kPi / 2).toMat();
        const Vec3 hips = k.origin[Pelvis];
        for (int i = 0; i < kNumSeg; ++i) { k.origin[i] = lie * (k.origin[i] - hips) + Vec3{x, 0, top + 0.3}; k.R[i] = lie * k.R[i]; k.segVel[i] = {0, 0, -6}; k.segOmega[i] = {}; }
        Ragdoll r(body, k, Ragdoll::course(set, 0));
        double deep = 0, back = 0;
        while (!r.done() && r.time() < 8) {
            r.step(1e-3);
            const auto v = r.view();
            for (const Vec3& c : v.cp) deep = std::max(deep, top - c.z);
            if (r.time() > 0.4) back = std::max(back, v.com.z - top);
        }
        check(deep > 0.18, "a limp fall goes deep into the soft mat (m)", deep, 0.18);
        check(deep < set.pieces[m].height - 0.05, "... but not to the floor (m)", deep, set.pieces[m].height - 0.05);
        check(back < 0.3, "... and it doesn't throw him back (centre of mass, m)", back, 0.3);
    }
    // The run to a trampoline, for every length of run-up: as long as the strip lets him, never from
    // before it, and no part of him turns or moves on suddenly where the steps are put together.
    {
        static const Body body;
        double early = 0, unused = 0, turn = 0, kick = 0, under = 0;
        for (const PieceKind bed : {PieceKind::MiniTramp, PieceKind::DoubleMini})
            for (double len = pieceSpec(PieceKind::Run).minLength; len <= pieceSpec(PieceKind::Run).maxLength; ++len) {
                const Setup set{"", {{PieceKind::Run, len, 0.3}, makePiece(bed), makePiece(PieceKind::Mat)}};
                const auto run = LiveRun::freestyle(set, true);
                const auto& s = run->timeline().s;
                const double from = s.front().com.x - run->setupX0();
                early = std::max(early, -from);
                if (len > 13) unused = std::max(unused, from);
                for (size_t i = 2; i < s.size() && s[i].t < 0; ++i) {
                    for (const auto& c : body.contacts())
                        if (s[i].t > -0.25 && (c.seg == FootL || c.seg == FootR)) {
                            const Vec3 at = s[i].o[c.seg] + s[i].R[c.seg] * c.local;
                            under = std::max(under, set.zAt(at.x - run->setupX0()) - at.z);
                        }
                    for (int j = 0; j < kNumSeg; ++j) turn = std::max(turn, angle(s[i - 1].R[j], s[i].R[j]));
                    kick = std::max(kick, norm(s[i].com - s[i - 1].com * 2.0 + s[i - 2].com) / (s[i].t - s[i - 1].t));
                }
            }
        check(early <= 0, "a run to a trampoline begins on its strip (m before it)", early, 0);
        check(unused < 3.2, "... and uses it (m left behind him)", unused, 3.2);
        check(turn < 0.2, "... no part of him jumps on the way (rad in 1/240 s)", turn, 0.2);
        check(under < 0.03, "... and his feet go over the trampoline, not through it (m)", under, 0.03);
        check(kick < 0.7, "... nor does he (m/s in 1/240 s)", kick, 0.7);   // (the most is where the leg he jumps off comes straight)
    }
    std::printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad ? 1 : 0;
}
