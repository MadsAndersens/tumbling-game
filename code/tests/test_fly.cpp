// Saltos that are decided in the air (SkillId::Salto): nothing but the takeoff
// is picked, the shape held in the air makes him turn faster, letting go is the
// kick-out, and Shift twists. Checks that how long it is held decides how many somersaults it
// becomes, that his speed decides how many he has time for, that nothing
// corrects a kick-out that came too early or too late (a high whip, a forced
// handspring, a step or a fall), and what that costs him in speed.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include "tumble/skills.hpp"
using namespace tumble;

// One element of a pass. Saltos: the shape held, from when (s after the takeoff,
// negative: since before it), and let go either `letGo` s after the takeoff, or
// `off` s after the moment that is best for `som` somersaults.
struct El {
    SkillId id;
    Shape shape = Shape::Open;
    int som = 0;
    double off = 0, press = -1, letGo = -1;
    double shift = 99, shiftUp = 99;   // Shift goes down (negative: before the takeoff) and is let go
};
static const El W{SkillId::Whip}, END{SkillId::Landing};
static El salto(Shape s, int som, double off = 0, double press = -1) { return {SkillId::Salto, s, som, off, press, -1}; }
static El held(Shape s, double letGo, double press = -1) { return {SkillId::Salto, s, 0, 0, press, letGo}; }
static El twist(El e, double from, double to) { e.shift = from; e.shiftUp = to; return e; }
static std::vector<El> pass(int whips, std::initializer_list<El> rest) {
    std::vector<El> p(whips, W);
    p.insert(p.end(), rest);
    return p;
}

struct Flown {
    std::vector<SkillReport> r;   // [0] is the round-off
    bool finished = false, crashed = false;
    std::string why;
    double joint = 0;     // fastest joint in a salto, from the takeoff to the touchdown, over 5 ms (deg/s)
    std::string where;    // ... which and when
    double jump = 0;      // largest step of the body's direction in 0.4 ms in the air (deg)
    double jumpAt = 0;    // ... s after the takeoff
    double slowest = 0;   // longest time a key took to be worked out (ms)
};

// How fast the joints move: how far each limb has turned since the last call, seen
// from the one it hangs on (the shoulder's angles alone run ahead of the arm
// where it is out to the side).
struct Joints {
    Vec3 to[kNumSeg];
    double t = -1, most = 0;   // since when; the fastest one of the last call (deg/s) ...
    int which = 0;             // ... and which it was
    void look(const Simulator& sim) {
        const auto k = sim.kinematics();
        const auto& segs = sim.body().segments();
        const double now = sim.state().t;
        most = 0;
        for (int j = 1; j < kNumSeg; ++j) {
            const Vec3 a = k.R[segs[j].parent].transpose() * (k.R[j] * normalized(segs[j].distal));
            const double v = std::atan2(norm(cross(a, to[j])), dot(a, to[j])) * 57.2958 / std::max(1e-9, now - t);
            if (t >= 0 && v > most) { most = v; which = j; }
            to[j] = a;
        }
        t = now;
    }
};

static Flown fly(const std::vector<El>& p) {
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good; good["punch"] = 1.0;
    Flown f;
    std::vector<char> on(p.size() + 2), off(p.size() + 2), shift(p.size() + 2);
    int planned = 0;
    Joints joints; bool lastAir = false;
    Quat lastQ;
    auto hold = [&](Shape s) {
        const auto t0 = std::chrono::steady_clock::now();
        pc.hold(s);
        f.slowest = std::max(f.slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    };
    while (!pc.finished() && sim.state().t < 25) {
        const int cur = pc.currentSkill();
        if (planned <= cur && planned < (int)p.size()) {
            const El& e = p[planned++];
            pc.setElement(planned, e.id, e.id == SkillId::Landing ? Params{} : good);
        }
        const auto& r = pc.reports();
        const bool air = cur >= 1 && cur <= (int)p.size() && p[cur - 1].id == SkillId::Salto && (int)r.size() > cur && r[cur].tTakeoff > 0;
        if (cur >= 1 && cur <= (int)p.size() && p[cur - 1].id == SkillId::Salto) {
            const El& e = p[cur - 1];
            const double t = air ? sim.state().t - r[cur].tTakeoff : -1;
            if (!shift[cur] && e.shift < 99 && (e.shift < 0 || t >= e.shift)) { pc.input(Input::TwistHold); shift[cur] = 1; }
            if (shift[cur] == 1 && t >= e.shiftUp) { pc.input(Input::TwistRelease); shift[cur] = 2; }
            if (!on[cur] && e.shape != Shape::Open && (e.press < 0 || t >= e.press)) { hold(e.shape); on[cur] = 1; }
            if (on[cur] && !off[cur] && t > 0) {
                const auto a = pc.air();
                if (e.som ? (int)std::lround(skillSomersaults(a.landsAs)) == e.som && a.kickOut <= -e.off : e.letGo >= 0 && t >= e.letGo) { hold(Shape::Open); off[cur] = 1; }
            }
        }
        pc.step(4e-4);
        const double t = sim.state().t;
        if (air && lastAir) {
            const Quat a = sim.xstate().q; const double same = a.w * lastQ.w + a.x * lastQ.x + a.y * lastQ.y + a.z * lastQ.z;
            const double step = 2 * std::acos(std::min(1.0, std::fabs(same))) * 57.2958;
            if (step > f.jump) { f.jump = step; f.jumpAt = t - pc.reports()[cur].tTakeoff; }
        }
        lastQ = sim.xstate().q; lastAir = air;
        if (t - joints.t >= 0.005) {
            joints.look(sim);
            if (air && joints.most > f.joint) { f.joint = joints.most; f.where = std::string(segName(joints.which)) + " " + std::to_string(t - pc.reports()[cur].tTakeoff).substr(0, 5) + " s after the takeoff"; }
        }
        // (everything let go again for the next one, once he is down)
        if (cur >= 2 && cur <= (int)p.size() + 1 && shift[cur - 1] == 1) { pc.input(Input::TwistRelease); shift[cur - 1] = 2; }
        if (cur >= 1 && cur <= (int)p.size() && on[cur] && !off[cur] && !air && (int)r.size() > cur + 1) { hold(Shape::Open); off[cur] = 1; }
    }
    f.r = pc.reports();
    f.finished = pc.finished(); f.crashed = pc.crashed(); f.why = pc.crashReason();
    return f;
}

static std::vector<Flown> flyAll(const std::vector<std::vector<El>>& jobs) {
    std::vector<Flown> out(jobs.size());
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (int i = 0; i < 4; ++i) pool.emplace_back([&] { for (size_t j; (j = next++) < jobs.size();) out[j] = fly(jobs[j]); });
    for (auto& t : pool) t.join();
    return out;
}

// A pass with the keys pressed at random: whips and saltos, shapes and Shift going
// down and up at any time.
struct Wild {
    unsigned seed = 0;
    bool finished = false, crashed = false;
    std::string why, skills, where;
    double joint = 0, jump = 0, under = 0;
    int saltos = 0, whole = 0;   // ... and those that end on a half or whole twist
};
static void play(Wild& w) {
    unsigned x = w.seed * 2654435761u + 12345u;
    auto rnd = [&] { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (x >> 8) / double(1u << 24); };
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good; good["punch"] = 1.0;
    int planned = 0; bool shift = false, lastAir = false;
    double nextShape = 0.3 * rnd(), nextShift = 0.8 * rnd();
    Joints joints; Quat lastQ;
    while (!pc.finished() && sim.state().t < 25) {
        const int cur = pc.currentSkill();
        const double t = sim.state().t;
        if (planned <= cur && planned < 11) {
            ++planned;
            const double r = rnd();
            Params p = good;
            if (rnd() < 0.2) { p["punch"] = 0.2 + 0.6 * rnd(); p["punchDir"] = rnd() < 0.5 ? -1 : 1; }
            pc.setElement(planned, planned == 11 ? SkillId::Landing : r < 0.45 ? SkillId::Salto : r < 0.52 ? SkillId::BackHandspring : SkillId::Whip, p);
        }
        if (t >= nextShape) {
            const double r = rnd();
            pc.hold(r < 0.35 ? Shape::Open : r < 0.6 ? Shape::Tuck : r < 0.85 ? Shape::Tight : Shape::Pike);
            nextShape = t + 0.03 + 0.9 * rnd() * rnd();
        }
        if (t >= nextShift) { shift = !shift; pc.input(shift ? Input::TwistHold : Input::TwistRelease); nextShift = t + 0.03 + (shift ? 0.6 : 1.5) * rnd(); }
        pc.step(4e-4);
        const auto& r = pc.reports();
        const bool air = r.back().id != SkillId::Landing && r.back().free && r.back().tTakeoff > 0;
        const Quat a = sim.xstate().q;
        if (air && lastAir) w.jump = std::max(w.jump, 2 * std::acos(std::min(1.0, std::fabs(a.w * lastQ.w + a.x * lastQ.x + a.y * lastQ.y + a.z * lastQ.z))) * 57.2958);
        lastQ = a; lastAir = air;
        if (sim.state().t - joints.t >= 0.005) {
            const auto k = sim.kinematics();
            joints.look(sim);
            if (air && joints.most > w.joint) { w.joint = joints.most; w.where = std::string(segName(joints.which)) + " in " + skillName(r.back().id) + ", " + std::to_string(sim.state().t - r.back().tTakeoff).substr(0, 5) + " s after the takeoff"; }
            if (!pc.crashed()) for (int s : {(int)Head, (int)HandL, (int)HandR, (int)KneeL, (int)KneeR, (int)HipL}) w.under = std::max(w.under, -k.origin[s].z);
        }
    }
    w.finished = pc.finished(); w.crashed = pc.crashed(); w.why = pc.crashReason();
    for (const auto& r : pc.reports()) {
        w.skills += std::string(skillName(r.id)) + " ";
        if (!r.free || r.flightTime <= 0) continue;
        ++w.saltos;
        const double tw = std::fabs(r.twist) * 2;
        w.whole += std::fabs(tw - std::round(tw)) < 0.12;
    }
}

static constexpr double kJoint = 2700, kJump = 0.8;   // (deg/s, deg)
static int fails = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++fails;
}
static void tell(const char* what, const Flown& f, int i) {
    if (i >= (int)f.r.size()) { std::printf("     %s: ended before\n", what); return; }
    const auto& r = f.r[i];
    std::printf("     %-28s %-17s %.2f m high, %.2f s, %.2f somersaults, let go %+.2f s, came %+d%s%s\n", what, skillName(r.id), r.peakCom, r.flightTime, r.somersault, r.kickOut, r.came, f.crashed ? ", " : "", f.why.c_str());
}

int main() {
    double joint = 0, jump = 0, slowest = 0;
    auto note = [&](const std::vector<Flown>& all) {
        for (const auto& f : all) {
            joint = std::max(joint, f.joint); jump = std::max(jump, f.jump); slowest = std::max(slowest, f.slowest);
            if (f.joint > kJoint || f.jump > kJump) {
                std::printf("     too fast:");
                for (const auto& r : f.r) std::printf(" %s", skillName(r.id));
                std::printf(": %.0f deg/s in %s, a step of %.2f deg %.3f s after the takeoff\n", f.joint, f.where.c_str(), f.jump, f.jumpAt);
            }
        }
    };
    auto round = [](const Flown& f, int i, SkillId id, int som) {   // it became `id`, with that many somersaults (he takes off and lands leaning back)
        return (int)f.r.size() > i && f.r[i].id == id && f.r[i].free && f.r[i].somersault > som - 0.22 && f.r[i].somersault < som + 0.03;
    };
    // nothing held: he lays out and kills the rotation
    {
        std::vector<std::vector<El>> jobs;
        for (int w : {0, 1, 3, 5, 7}) for (const El& after : {END, W}) jobs.push_back(pass(w, {salto(Shape::Open, 0), after, W}));
        for (size_t i = 0; i < jobs.size(); i += 2) jobs[i].pop_back();
        const auto f = flyAll(jobs);
        note(f);
        int single = 0, stuck = 0, on = 0;
        for (size_t i = 0; i < f.size(); ++i) {
            const int at = std::vector<int>{0, 1, 3, 5, 7}[i / 2] + 1;
            single += round(f[i], at, SkillId::BackLayout, 1) && !f[i].crashed;
            if (i % 2 == 0) stuck += f[i].r.back().stuck; else on += f[i].r.size() > (size_t)at + 1 && f[i].r[at].leanLand > -0.35 && f[i].r[at].leanLand < -0.1;
        }
        check(single == 10, "nothing held: a layout, at any speed");
        check(stuck == 5 && on == 5, "... square on the mat, and a little over-rotated into a whip");
    }
    // let go at the right moment: one, two, three
    {
        const auto f = flyAll({pass(3, {salto(Shape::Tuck, 1), W, W}), pass(3, {salto(Shape::Tuck, 2), W, W}), pass(5, {salto(Shape::Tuck, 3), W, W}), pass(3, {salto(Shape::Tight, 2), W, W}), pass(3, {salto(Shape::Pike, 1), W, W}),
                               pass(3, {salto(Shape::Tuck, 1), END}), pass(3, {salto(Shape::Tuck, 2), END}), pass(5, {salto(Shape::Tuck, 3), END}), pass(3, {salto(Shape::Tight, 2), END}), pass(3, {salto(Shape::Pike, 1), END})});
        note(f);
        const SkillId ids[] = {SkillId::BackTuck, SkillId::DoubleBackTuck, SkillId::TripleBackTuck, SkillId::DoubleLayout, SkillId::BackPike};
        const int som[] = {1, 2, 3, 2, 1}, at[] = {4, 4, 6, 4, 4};
        for (int i = 0; i < 5; ++i) {
            tell("into a whip", f[i], at[i]); tell("on the mat", f[5 + i], at[i]);
            const bool on = round(f[i], at[i], ids[i], som[i]) && !f[i].crashed && f[i].r[at[i]].came == 0 && f[i].r.size() > (size_t)at[i] + 1 && f[i].r[at[i] + 1].id == SkillId::Whip;
            const bool mat = round(f[5 + i], at[i], ids[i], som[i]) && !f[5 + i].crashed && f[5 + i].r.back().stuck;
            check(on && mat, std::string("let go at the right moment: a ") + skillName(ids[i]) + ", straight into a whip or stuck on the mat");
        }
    }
    // the longer it is held the more it becomes, and speed gives him the time for it
    {
        std::vector<std::vector<El>> jobs;
        for (int w : {1, 5}) for (int i = 1; i <= 21; ++i) jobs.push_back(pass(w, {held(Shape::Tuck, 0.05 * i), W}));
        const auto f = flyAll(jobs);
        note(f);
        bool rising = true; int most[2] = {}, clean3[2] = {};
        for (int k = 0; k < 2; ++k)
            for (int i = 0, was = 0; i < 21; ++i) {
                const auto& r = f[21 * k + i].r[(k ? 5 : 1) + 1];
                const int n = (int)std::lround(skillSomersaults(r.id));
                rising &= n >= was; was = n; most[k] = std::max(most[k], n);
                clean3[k] += n == 3 && r.came == 0;
            }
        std::printf("     held for up to 1.05 s: at most %d somersaults out of one whip, %d out of five (%d of them clean triples)\n", most[0], most[1], clean3[1]);
        check(rising, "the longer the tuck is held, the more somersaults it becomes");
        check(most[0] == 2 && most[1] == 3 && clean3[1] >= 1, "... a triple takes the height of more whips");
        const auto g = flyAll({pass(0, {held(Shape::Tight, 9), W}), pass(3, {held(Shape::Tuck, 0.1), W}), pass(3, {salto(Shape::Tuck, 2, 0, 0.2), W})});
        note(g);
        check(g[0].r[1].id == SkillId::DoubleLayout && g[0].r[1].came < 0, "a double straight without the speed for it: he tries and comes down short");
        check(round(g[1], 4, SkillId::BackLayout, 1), "a tap: he lays out");
        check(round(g[2], 4, SkillId::DoubleBackTuck, 2) && g[2].r[4].came == 0, "the key pressed only in the air: a double all the same");
    }
    // nothing corrects a kick-out that comes too early or too late
    {
        const double off[] = {0, 0.05, -0.12, 0.14, 0, 0.25};   // clean, clean, short, over, and two falls
        std::vector<std::vector<El>> jobs;
        for (double o : off) jobs.push_back(pass(3, {salto(Shape::Tuck, 2, o), W, W, W, W, W}));
        for (double o : off) jobs.push_back(pass(3, {salto(Shape::Tuck, 2, o), END}));
        jobs[4] = jobs[10] = pass(2, {held(Shape::Tuck, 9), END});   // (never let go, and not enough for the triple)
        jobs[11] = pass(1, {held(Shape::Tuck, 9), END});   // (... nor anywhere near it)
        const auto f = flyAll(jobs);
        note(f);
        for (int i = 0; i < 12; ++i) tell(i < 6 && i != 4 ? "into a whip" : "on the mat", f[i], i == 11 ? 2 : i % 6 == 4 ? 3 : 4);
        const auto next = [&](int i) { return f[i].r.size() > 5 ? f[i].r[5].id : SkillId::Landing; };
        const auto speed = [&](int i, int k) { return (int)f[i].r.size() > 5 + k ? f[i].r[5 + k].vLandHoriz : 0.0; };
        check(f[0].r[4].came == 0 && f[1].r[4].came == 0 && next(0) == SkillId::Whip && next(1) == SkillId::Whip, "let go in time: he goes straight on");
        check(f[2].r[4].came == -1 && next(2) == SkillId::Whip && !f[2].crashed, "too early: he comes up short, into a high whip");
        check(f[3].r[4].came == 1 && next(3) == SkillId::BackHandspring && !f[3].crashed, "too late: he over-rotates, into a handspring");
        check(f[4].crashed && f[4].why == "came down short" && f[5].crashed && f[5].why == "over-rotated", "much too early or too late: a fall");
        std::printf("     speed after it, whip by whip: clean %.1f %.1f %.1f, short %.1f %.1f %.1f, over %.1f %.1f %.1f m/s\n", speed(0, 0), speed(0, 1), speed(0, 2), speed(2, 0), speed(2, 1), speed(2, 2), speed(3, 0), speed(3, 1), speed(3, 2));
        check(speed(0, 0) > speed(2, 2) + 0.2 && speed(0, 0) > speed(3, 2) + 0.2 && speed(0, 0) > speed(1, 0) + 0.05, "a bad landing costs him more than two whips of speed, a clean one keeps it");
        bool gain = true;
        for (int i : {0, 1, 2, 3}) for (int k = 1; k < 4; ++k) gain &= speed(i, k) > speed(i, k - 1) - 0.02;
        check(gain, "... and every whip gives him some back");
        check(f[6].r.back().stuck && !f[8].crashed && !f[8].r.back().stuck && !f[9].crashed && !f[9].r.back().stuck, "on the mat: stuck, or a step when it was too early or too late");
        check(f[10].crashed && f[10].why == "came down short" && f[11].crashed && f[11].why == "over-rotated", "... or a fall");
        // (in between two of them he is short of the one or over the other, a fall only right in the middle)
        std::vector<std::vector<El>> any;
        for (Shape sh : {Shape::Tuck, Shape::Tight}) for (int i = 1; i <= 24; ++i) any.push_back(pass(3, {held(sh, 0.04 * i), W, W}));
        const auto g = flyAll(any);
        note(g);
        int falls = 0;
        for (const auto& x : g) falls += x.crashed;
        std::printf("     let go every 0.04 s up to 0.96 s: %d falls of %zu\n", falls, g.size());
        check(falls <= 8, "let go at any moment: mostly he lands");
    }
    // never let go: never clean
    {
        std::vector<std::vector<El>> jobs;
        for (int w : {0, 1, 2, 3, 4, 5, 6, 7}) for (Shape s : {Shape::Tuck, Shape::Tight, Shape::Pike}) for (const El& after : {W, END}) jobs.push_back(pass(w, {held(s, 9), after}));
        const auto f = flyAll(jobs);
        note(f);
        int clean = 0, open = 0;
        for (size_t i = 0; i < f.size(); ++i) { const auto& r = f[i].r[i / 6 + 1]; clean += r.came == 0; open += f[i].finished; }
        check(clean == 0 && open == (int)f.size(), "never let go: never a clean landing");
    }
    // one salto straight into the next
    {
        const auto f = flyAll({pass(3, {salto(Shape::Tight, 2), salto(Shape::Tuck, 3), W, W}), pass(3, {salto(Shape::Tight, 2), salto(Shape::Tuck, 3), END}), pass(3, {salto(Shape::Tuck, 2), salto(Shape::Open, 0), W}), pass(0, {salto(Shape::Tuck, 2), W}), pass(2, {{SkillId::BackHandspring}, salto(Shape::Tuck, 2), W})});
        note(f);
        tell("double straight,", f[0], 4); tell("... then", f[0], 5);
        check(round(f[0], 4, SkillId::DoubleLayout, 2) && round(f[0], 5, SkillId::TripleBackTuck, 3) && f[0].r[5].came == 0 && !f[0].crashed, "a double straight straight into a triple, and on");
        check(round(f[1], 5, SkillId::TripleBackTuck, 3) && f[1].r.back().stuck, "... or onto the mat");
        check(round(f[2], 5, SkillId::BackLayout, 1) && !f[2].crashed, "a double back into a layout");
        check(round(f[3], 1, SkillId::DoubleBackTuck, 2) && round(f[4], 4, SkillId::DoubleBackTuck, 2), "a double back out of the round-off, and out of a handspring");
    }
    // Shift in a tuck or a tight shape: he twists along, whole turns, and how
    // long and when it is held makes it a full-in, a full-out, a full-full or a Miller
    {
        struct Want { El e; SkillId id; int twists; const char* what; };
        const El tight = salto(Shape::Tight, 2), tuck = salto(Shape::Tuck, 2);
        const std::vector<Want> want = {
            {twist(tight, -1, 99), SkillId::Miller, 3, "double straight, Shift held all the way: a Miller"},
            {twist(tight, 0, 0.45), SkillId::FullFullLayout, 2, "... held for 0.45 s: a full-full"},
            {twist(tight, 0, 0.1), SkillId::FullInLayout, 1, "... tapped at the takeoff: a full-in"},
            {twist(tight, 0.45, 0.55), SkillId::FullOutLayout, 1, "... tapped half-way: a full-out"},
            {twist(tuck, -1, 99), SkillId::FullFullTuck, 2, "double back, Shift held all the way: a full-full"},
            {twist(tuck, 0, 0.1), SkillId::FullInTuck, 1, "... tapped at the takeoff: a full-in"},
            {twist(tuck, 0.55, 0.65), SkillId::FullOutTuck, 1, "... tapped half-way: a full-out"},
            {twist(salto(Shape::Tuck, 1), 0, 0.1), SkillId::FullTwist, 1, "a single with a tap of Shift: a full twist"},
            {twist(tuck, 1.0, 99), SkillId::DoubleBackTuck, 0, "Shift pressed much too late: he doesn't begin"},
        };
        std::vector<std::vector<El>> jobs;
        for (const auto& w : want) { jobs.push_back(pass(5, {w.e, W, W})); jobs.push_back(pass(5, {w.e, END})); }
        const auto f = flyAll(jobs);
        note(f);
        for (size_t i = 0; i < want.size(); ++i) {
            const auto &a = f[2 * i], &b = f[2 * i + 1];
            const auto &ra = a.r[6], &rb = b.r[6];
            const bool ok = ra.id == want[i].id && rb.id == want[i].id && std::fabs(ra.twist - want[i].twists) < 0.03 && std::fabs(rb.twist - want[i].twists) < 0.03 && !a.crashed && ra.came == 0 && b.r.back().stuck;
            if (!ok) std::printf("     %s %.2f twists %+.2f (%+d), on the mat %s %.2f twists %+.2f (%+d) %s\n", skillName(ra.id), ra.twist, ra.kickOut, ra.came, skillName(rb.id), rb.twist, rb.kickOut, rb.came, b.why.c_str());
            check(ok, want[i].what);
        }
        const auto g = flyAll({pass(5, {twist(salto(Shape::Tight, 2, 0, 0.1), -1, 0.4), W}), pass(0, {twist(tight, -1, 99), W}), pass(3, {twist(held(Shape::Tuck, 0.15), 0.25, 99), W})});
        note(g);
        std::printf("     Shift first, the shape 0.1 s later: %s, %.2f twists; held all the way out of the round-off: %s; pressed after a single is opened: %s, %.2f twists\n", skillName(g[0].r[6].id), g[0].r[6].twist, skillName(g[1].r[1].id), skillName(g[2].r[4].id), g[2].r[4].twist);
        check(std::fabs(g[0].r[6].twist - std::round(g[0].r[6].twist)) < 0.03 && g[0].r[6].twist > 0.9 && g[0].r[6].came == 0, "Shift first and then the shape: the twist goes on into the double");
        check(g[1].r[1].twist > 1.95, "... two of them at least out of the round-off");
        check(std::fabs(g[2].r[4].twist - std::round(g[2].r[4].twist)) < 0.03 && !g[2].crashed, "Shift after the kick-out twists too");
    }
    // whatever is pressed, and whenever: he comes down on his feet, or falls as he should
    {
        std::vector<Wild> wild(240);
        for (size_t i = 0; i < wild.size(); ++i) wild[i].seed = 1000 + (unsigned)i;
        std::atomic<size_t> next{0};
        std::vector<std::thread> pool;
        for (int i = 0; i < 4; ++i) pool.emplace_back([&] { for (size_t j; (j = next++) < wild.size();) play(wild[j]); });
        for (auto& t : pool) t.join();
        int ended = 0, falls = 0, odd = 0, saltos = 0, whole = 0;
        double fast = 0, step = 0;
        for (const auto& w : wild) {
            ended += w.finished; falls += w.crashed; saltos += w.saltos; whole += w.whole;
            const bool strange = !w.finished || (w.crashed && w.why != "came down short" && w.why != "over-rotated") || w.joint > 3000 || w.jump > kJump || w.under > 0.05;
            odd += strange;
            if (strange) std::printf("     seed %u: finished %d, %s, joint %.0f deg/s (%s), step %.2f deg, %.3f m under the floor: %s\n", w.seed, w.finished, w.why.c_str(), w.joint, w.where.c_str(), w.jump, w.under, w.skills.c_str());
            fast = std::max(fast, w.joint); step = std::max(step, w.jump);
        }
        std::printf("     %zu passes with keys at random, %d saltos, %d falls; fastest joint %.0f deg/s, largest step %.2f deg\n", wild.size(), saltos, falls, fast, step);
        check(ended == (int)wild.size() && odd == 0, "keys pressed at random: every pass ends on the feet or in a fall that belongs to it");
        check(whole == saltos, "... and every twist ends on a half or a whole turn");
    }
    std::printf("     fastest joint in the air %.0f deg/s, largest step of the body %.2f deg in 0.4 ms, slowest key %.1f ms\n", joint, jump, slowest);
    check(joint < kJoint && jump < kJump, "no joint jerks and the body never jumps");
    check(slowest < 60, "a key is worked out within a few pictures");
    std::printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
