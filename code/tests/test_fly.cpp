// Saltos that are decided in the air (SkillId::Salto): nothing but the takeoff
// is picked, the shape held in the air makes him turn faster, and letting go is
// the kick-out. Checks that how long it is held decides how many somersaults it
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
};
static const El W{SkillId::Whip}, END{SkillId::Landing};
static El salto(Shape s, int som, double off = 0, double press = -1) { return {SkillId::Salto, s, som, off, press, -1}; }
static El held(Shape s, double letGo, double press = -1) { return {SkillId::Salto, s, 0, 0, press, letGo}; }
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

static Flown fly(const std::vector<El>& p) {
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good; good["punch"] = 1.0;
    Flown f;
    std::vector<char> on(p.size() + 2), off(p.size() + 2);
    int planned = 0;
    Pose last; double lastT = -1; bool lastAir = false;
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
        if (t - lastT >= 0.005) {
            Pose q;
            for (int j = 1; j < kNumSeg; ++j) q[j] = {sim.jointAngle(j, 0), 0, 0};
            if (air && lastT >= 0) for (int j = 1; j < kNumSeg; ++j) {
                const double v = std::fabs(q[j].x - last[j].x) / (t - lastT) * 57.2958;
                if (v > f.joint) { f.joint = v; f.where = std::string(segName(j)) + " " + std::to_string(t - pc.reports()[cur].tTakeoff).substr(0, 5) + " s after the takeoff"; }
            }
            last = q; lastT = t;
        }
        // (let go again for the next one, once he is down)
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

static constexpr double kJoint = 2700, kJump = 0.7;   // (deg/s, deg)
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
        const auto g = flyAll({pass(1, {held(Shape::Tight, 9), W}), pass(3, {held(Shape::Tuck, 0.1), W}), pass(3, {salto(Shape::Tuck, 2, 0, 0.2), W})});
        note(g);
        check(g[0].r[2].id == SkillId::DoubleLayout && g[0].r[2].came < 0, "a double straight without the speed for it: he tries and comes down short");
        check(round(g[1], 4, SkillId::BackLayout, 1), "a tap: he lays out");
        check(round(g[2], 4, SkillId::DoubleBackTuck, 2) && g[2].r[4].came == 0, "the key pressed only in the air: a double all the same");
    }
    // nothing corrects a kick-out that comes too early or too late
    {
        const double off[] = {0, 0.05, -0.12, 0.14, -0.2, 0.25};   // clean, clean, short, over, and two falls
        std::vector<std::vector<El>> jobs;
        for (double o : off) jobs.push_back(pass(3, {salto(Shape::Tuck, 2, o), W, W, W, W, W}));
        for (double o : off) jobs.push_back(pass(3, {salto(Shape::Tuck, 2, o), END}));
        jobs[4][3] = held(Shape::Tuck, 0.435); jobs[10][3] = held(Shape::Tuck, 0.415);   // (nearer to the double than to the single, but hardly)
        const auto f = flyAll(jobs);
        note(f);
        for (int i = 0; i < 12; ++i) tell(i < 6 ? "into a whip" : "on the mat", f[i], 4);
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
    std::printf("     fastest joint in the air %.0f deg/s, largest step of the body %.2f deg in 0.4 ms, slowest key %.1f ms\n", joint, jump, slowest);
    check(joint < kJoint && jump < kJump, "no joint jerks and the body never jumps");
    check(slowest < 60, "a key is worked out within a few pictures");
    std::printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
