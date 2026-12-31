// Passes over freestyle setups: up off the trampoline, a front salto with and without the half, and on.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "tumble/skills.hpp"

using namespace tumble;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED line %d (%s): %s\n", __LINE__, what.c_str(), #c); ++failures; } } while (0)

struct Pass {
    std::vector<SkillReport> reports;
    std::vector<SkillId> skills;
    bool crashed = false;
    double jump = 0, jumpT = 0;      // the most any joint moves in one step beyond 25 m/s (m)
    double end = 0;                  // where he stands at last, from the front of the setup (m)
    double slowest = 1e9, fastest = 0;   // somersaults a second in the first salto, from 0.35 s after the takeoff until he lets go
    double bed = 0;                  // height the last element took off from
    double deep = 0, rim = 9;        // onto a trampoline: how far his feet press it in, and how near they come to its far end (m)
    double sunk = 0, stays = 0;      // how deep he goes into the soft mat, and stands in it at the end (m)
    double bent = 0;                 // how far his knees bend on the track right after the first salto (rad)
    double heave = 0;                // the fastest he is moved up or down onto the pieces' heights (m/s)
};

// off: when he lets go of the tuck (0: he never pulls it in), twist: 1 = a tap on Shift,
// 2 = held until 1.3 s; level: 0 Easy to 2 Hard. After it whips by themselves, and a double tuck off a double mini.
static Pass fly(const Setup& s, double off, int twist, int level, Shape shape = Shape::Tuck) {
    int k = 0;
    while (s.pieces[k].kind != PieceKind::MiniTramp && s.pieces[k].kind != PieceKind::DoubleMini) ++k;
    const double x0 = -bedOf(s, k).x;
    const int m = s.next(PieceKind::Mat);
    const double mat = x0 + s.start(m);
    Body body;
    Simulator sim(body);
    const Params p{{"level", double(level)}, {"punch", 1.0}};
    PassController pc(sim, {SkillId::FrontSalto}, {p});
    pc.adaptive = false;
    pc.surface = Surface::AirTrack;
    pc.setCourse(s, x0);
    pc.setElement(0, SkillId::FrontSalto, p);
    pc.reset(kRoundOffRunSpeed);
    if (k + 1 != m && s.pieces[k + 1].length > 5) pc.setElement(1, SkillId::Whip, p);   // (on a shorter track he is to stand)
    pc.punch(1);
    Pass out;
    Kinematics was = sim.kinematics();
    double lift = 0, up = -1;
    bool pressed = false, tapped = false;
    int cur = 0, given = 1, salto = -1;
    double somAt = 0, somT = -1;
    while (!pc.finished() && sim.time() < 15) {
        const double t = sim.time();
        if (cur == 0) {
            if (off > 0) pc.hold(t >= 0.17 && t < off ? shape : Shape::Open);
            if (twist && !pressed && t >= 0.3) { pc.input(Input::TwistHold); pressed = true; }
            if (pressed && !tapped && t >= (twist == 2 ? 1.3 : 0.4)) { pc.input(Input::TwistRelease); tapped = true; }
        } else if (cur == salto) {
            if (up < 0) { up = t; out.bed = s.zAt(sim.state().com.x + 0.4 - x0); }
            pc.hold(t < up + 0.75 ? Shape::Tuck : Shape::Open);
        }
        pc.step(1e-3);
        if (cur == 0 && off > 0 && sim.time() > 0.52 && sim.time() < off) {
            if (somT > 0 && sim.time() - somT >= 0.1) {
                const double v = (pc.air().som - somAt) / (sim.time() - somT);
                out.slowest = std::min(out.slowest, v); out.fastest = std::max(out.fastest, v);
                somT = -1;
            }
            if (somT < 0) { somT = sim.time(); somAt = pc.air().som; }
        }
        const Kinematics now = sim.kinematics();
        for (int j = 0; j < kNumSeg; ++j) {
            const double d = norm(now.origin[j] - was.origin[j] + Vec3{0, 0, pc.lift() - lift}) - 25 * (sim.time() - t);
            if (d > out.jump) { out.jump = d; out.jumpT = sim.time(); }
        }
        out.heave = std::max(out.heave, std::fabs(pc.lift() - lift) / std::max(1e-6, sim.time() - t));
        if (pc.currentSkill() == 1 && pc.onFeet()) out.bent = std::max({out.bent, sim.jointAngle(KneeL, 0), sim.jointAngle(KneeR, 0)});
        out.sunk = std::max(out.sunk, out.stays = pc.matSunk());
        for (size_t i = 0; sim.inContact() && i < now.cp.size(); ++i) {
            const int seg = body.contacts()[i].seg, on = pc.trampolineAt(now.cp[i].x);
            if ((seg != FootL && seg != FootR) || on < 0) continue;
            out.deep = std::max(out.deep, s.zAt(now.cp[i].x - x0) - now.cp[i].z - pc.lift());
            if (cur > 0) out.rim = std::min(out.rim, x0 + s.start(on + 1) - now.cp[i].x);
        }
        was = now;
        lift = pc.lift();
        if (pc.currentSkill() != cur) cur = pc.currentSkill();
        // a whip follows, unless he comes down on a trampoline or on the mat
        if (cur == 0 || pc.pass()[cur] == SkillId::Landing) continue;
        if (given <= cur) pc.setElement(given = cur + 1, SkillId::Whip, p);
        if (pc.pass()[cur + 1] == SkillId::Whip && !pc.onFeet() && !sim.inContact() && pc.timeToLanding() < 0.3) {
            const double x = sim.state().com.x + sim.state().vcom.x * pc.timeToLanding() + 0.45;
            if (x >= mat) pc.setElement(cur + 1, SkillId::Landing, p);
            else if (pc.trampolineAt(x) >= 0 && pc.setElement(cur + 1, SkillId::Salto, p)) salto = cur + 1;
        }
    }
    out.reports = pc.reports();
    out.skills = pc.pass();
    out.crashed = pc.crashed();
    out.end = sim.state().com.x - x0;
    if (out.crashed) std::printf("   %.2f s: %s\n", sim.time(), pc.crashReason().c_str());
    return out;
}

// Out of a round-off and some whips: a double straight, and off where that lands a quad tuck.
struct Onto { double from, to = -99, jump = 0; bool crashed; int quad = 0; };   // the double's takeoff and where his feet land, from the front of the trampoline (m)
static Onto onto(const Setup& s, int whips, int level) {
    const double x0 = -(s.start(1) + 0.6);
    const double at = x0 + s.start(2);
    const Params p{{"level", double(level)}, {"punch", 1.0}};
    Body body;
    Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff}, {p});
    pc.adaptive = false;
    pc.surface = s.pieces[1].kind == PieceKind::AirTrack ? Surface::AirTrack : Surface::Track;
    pc.setCourse(s, x0);
    pc.reset(kRoundOffRunSpeed);
    Onto out;
    Kinematics was = sim.kinematics();
    double lift = 0, up = -1;
    int cur = -1;
    while (!pc.finished() && sim.time() < 25) {
        const double t = sim.time();
        if (pc.currentSkill() != cur) {
            cur = pc.currentSkill();
            up = -1;
            if (cur == whips + 2) {
                double x = 0;
                int n = 0;
                for (size_t i = 0; i < was.cp.size(); ++i)
                    if (body.contacts()[i].seg == FootL || body.contacts()[i].seg == FootR) { x += was.cp[i].x; ++n; }
                out.to = x / n - at;
            }
            if (cur < whips + 2) pc.setElement(cur + 1, cur < whips ? SkillId::Whip : SkillId::Salto, p);
            else if (cur == whips + 2) pc.setElement(cur + 1, SkillId::Landing, p);
        }
        if (cur > whips && cur < whips + 3 && int(pc.reports().size()) > cur && pc.reports()[cur].tTakeoff > 0) {
            if (up < 0) up = t;
            const bool first = cur == whips + 1;
            pc.hold(t < up + (first ? 0.7 : 1.25) ? first ? Shape::Tight : Shape::Tuck : Shape::Open);
        }
        pc.step(1e-3);
        const Kinematics now = sim.kinematics();
        for (int j = 0; j < kNumSeg; ++j)
            out.jump = std::max(out.jump, norm(now.origin[j] - was.origin[j] + Vec3{0, 0, pc.lift() - lift}) - 25 * (sim.time() - t));
        was = now;
        lift = pc.lift();
    }
    const auto& r = pc.reports();
    out.crashed = pc.crashed();
    out.from = int(r.size()) > whips + 1 ? r[whips + 1].xStart + 0.45 - at : -99;
    if (int(r.size()) > whips + 2) out.quad = int(std::lround(r[whips + 2].somersault));
    return out;
}

static const Setup& ready(const char* name) {
    for (const Setup& s : readySetups()) if (s.name == name) return s;
    std::printf("no setup %s\n", name);
    return readySetups()[0];
}

int main() {
    for (const char* name : {"Stick it", "Over and on", "Plateau", "Steps", "Double mini"})
        for (int level = 0; level < 3; ++level)
            for (const double off : {0.0, 0.6})
                for (const int twist : {0, 1, 2}) {
                    const bool half = twist > 0;   // (as good as a half: he comes down backwards)
                    const Setup& s = ready(name);
                    const std::string what = std::string(name) + ", level " + std::to_string(level) + (off > 0 ? ", tuck" : ", straight") + (twist == 1 ? ", half" : twist ? ", Shift held" : "");
                    const Pass p = fly(s, off, twist, level);
                    const int m = s.next(PieceKind::Mat);
                    const bool mat = s.pieces[s.next(PieceKind::MiniTramp) >= 0 ? s.next(PieceKind::MiniTramp) + 1 : m].kind == PieceKind::Mat;
                    CHECK(!p.crashed);
                    CHECK(p.jump < 0.005);
                    // the mat at the end takes him in, a low one less, never down to the floor, and lets him up again
                    CHECK(p.sunk > 0.09 && p.sunk < s.pieces[m].height - 0.10 && p.stays < 0.5 * p.sunk);
                    CHECK(p.deep < 0.36);
                    if (p.jump >= 0.005) std::printf("   %.3f m at %.3f s\n", p.jump, p.jumpT);
                    CHECK(p.reports[0].flightTime > 1.0 && p.reports[0].flightTime < 1.9);
                    const double tw = p.reports[0].twist;
                    if (twist < 2) CHECK(std::fabs(tw - 0.5 * twist) < 0.1);
                    else CHECK(tw > 1.4 && std::fabs(tw - std::floor(tw) - 0.5) < 0.1);   // (held it goes on, and ends on a half all the same)
                    CHECK(p.reports[0].somersault > (off > 0 ? 1.6 : 0.7) && p.reports[0].somersault < (off > 0 ? 2.3 : 1.3));
                    CHECK(p.skills.back() == SkillId::Landing && p.end > s.start(m));   // (he gets to the mat)
                    // without the half he comes down facing forward, and a round-off follows
                    if (!mat) CHECK((p.skills[1] == SkillId::RoundOff) == !half);
                    // with it he goes on at once, on nearly straight legs: no squat on the track (turned too far he sits back into a handspring)
                    if (!mat && p.skills[1] == SkillId::Whip) CHECK(p.bent > 0.1 && p.bent < 0.7);
                    // off the double mini behind the plateau: 1.31 to 1.52 s on film, a little more here
                    if (std::string(name) == "Plateau") {
                        const SkillReport& last = p.reports[p.reports.size() - 2];
                        CHECK(last.free && last.flightTime > 1.5 && last.flightTime < 2.0);
                        CHECK(p.bed > 0.3);
                    }
                }
    // on a track too short to go on from he means to stand; turned too far or too little he has to go on all the same
    int on = 0;
    for (const double off : {0.3, 0.4, 0.5, 0.6}) {
        const std::string what = "short track, let go at " + std::to_string(off) + " s";
        const Pass p = fly({"", {{PieceKind::Run, 14, 0.3}, makePiece(PieceKind::MiniTramp), {PieceKind::AirTrack, 4, 0.3}, {PieceKind::Mat, 6, 0.3}}}, off, 1, 0);
        CHECK(p.skills.back() == SkillId::Landing);
        CHECK(p.jump < 0.005);
        on += p.skills.size() == 3;
    }
    { const std::string what = "short track"; CHECK(on > 0); }
    // a trampoline in the middle of a pass, met at different places: his feet stay on the bed and don't go through it
    for (const PieceKind kind : {PieceKind::MiniTramp, PieceKind::DoubleMini})
        for (double length = 16; length < 19; length += 0.5)
            for (const int twist : {0, 1}) {
                Setup s{"", {{PieceKind::Run, 14, 0.3}, makePiece(PieceKind::MiniTramp), {PieceKind::AirTrack, length, 0.3}, makePiece(kind), {PieceKind::Mat, 6, 0.6}}};
                const std::string what = std::string(kind == PieceKind::MiniTramp ? "mini-tramp" : "double mini") + " after " + std::to_string(length) + (twist ? " m, half" : " m");
                const Pass p = fly(s, 0.0, twist, 1);
                CHECK(p.deep < 0.36 && p.rim > 0.25);
                CHECK(p.jump < 0.005 && p.heave < 4);
            }
    // a single half twist off a mini-tramp: the quarter turn as he goes through head down, in the last
    // somersault if Shift was tapped in the tuck, in the first if it was tapped before it
    for (const Shape shape : {Shape::Tuck, Shape::Pike, Shape::Tight})
        for (const bool in : {false, true})
            for (double hold = 0.45; hold < 1.2; hold += 0.05) {
                const std::string what = std::string(shape == Shape::Tuck ? "tuck" : shape == Shape::Pike ? "pike" : "straight") + (in ? ", half in, held " : ", half out, held ") + std::to_string(hold);
                const Body body;
                FrontSalto f;
                FrontSalto::Setting s;
                s.press = 2.4;
                FrontSalto::Goals g;
                g.back.q = Quat::fromAxisAngle({0, 0, 1}, kPi);
                f.begin(body, s, g);
                f.press(1);
                double up = 9, round = 0, opened = 0, was = 0, fast = 0;
                const double tapped = in ? 0.18 : shape == Shape::Tight ? 0.6 : 0.25, held = in ? 0.26 : 0.17;
                for (int i = 1; !f.done() && i < 1000; ++i) {
                    const double t = i / 240.0, dt = 1 / 240.0;
                    const auto now = [&](double at) { return t - dt < at && t >= at; };
                    f.step(dt);
                    if (now(tapped)) f.twist(true);
                    if (now(tapped + 0.07)) f.twist(false);
                    if (now(held)) f.hold(shape);
                    if (now(held + hold)) { f.hold(Shape::Open); opened = f.turned(); }
                    const double tw = std::fabs(f.twisted());
                    if (was < 0.25 && tw >= 0.25) { up = f.state().q.toMat().col(2).z; round = f.turned(); }
                    fast = std::max(fast, (tw - was) / dt);
                    was = tw;
                }
                CHECK(f.halves() == 1 && std::fabs(was - 0.5) < 0.03);
                CHECK(fast < 3.2);   // (turns a second; on film about 1.5 to 2)
                if (in) CHECK(up < -0.7 && round < 0.7);
                else if (shape == Shape::Tight || opened < 1.2) CHECK(up < -0.7 && (round > 1 || shape == Shape::Tight));   // (within an eighth of a somersault; opened later he makes it at once)
            }
    // off the mini-tramp held on he goes for one more: a quad tuck, a triple straight
    for (int level = 0; level < 3; ++level)
        for (const Shape shape : {Shape::Tuck, Shape::Tight}) {
            const std::string what = std::string(shape == Shape::Tuck ? "quad tuck" : "triple straight") + ", level " + std::to_string(level);
            const Pass p = fly(ready("Stick it"), 1.45, 0, level, shape);
            CHECK(!p.crashed && p.jump < 0.005);
            CHECK(p.fastest < 1.12 * p.slowest);   // (at an even speed)
            if (p.fastest >= 1.12 * p.slowest) std::printf("   %.2f to %.2f somersaults a second\n", p.slowest, p.fastest);
            CHECK(std::lround(p.reports[0].somersault + 0.1) == (shape == Shape::Tuck ? 4 : 3));
        }
    // a double straight that takes off in front of a double mini or a mini-tramp comes down on its bed,
    // wherever he takes off, and a quad goes on from there
    for (const PieceKind track : {PieceKind::Track, PieceKind::AirTrack})
        for (const PieceKind kind : {PieceKind::DoubleMini, PieceKind::MiniTramp})
            for (double length = 18; length < 22; length += 1)
                for (int level = 0, seen = 0; level < 3; ++level, seen = 0) {
                    const Setup s{"", {{PieceKind::Run, 14, 0.3}, {track, length, 0.3}, makePiece(kind), {PieceKind::Mat, 6, 0.6}}};
                    std::string what;
                    for (int whips = 2; whips < 7; ++whips) {
                        const Onto o = onto(s, whips, level);
                        if (o.from < -4.4 || o.from > -0.3) continue;
                        what = std::string(kind == PieceKind::MiniTramp ? "mini-tramp" : "double mini") + (track == PieceKind::Track ? " after " : " after an air track of ") + std::to_string(length) + " m, " + std::to_string(whips) + " whips, level " + std::to_string(level);
                        const double len = s.pieces[2].length, a = kind == PieceKind::MiniTramp ? 0.25 : 0.4 * len, b = kind == PieceKind::MiniTramp ? len - 0.25 : len - 0.4;
                        ++seen;
                        CHECK(o.to > a && o.to < b);
                        CHECK(!o.crashed && o.quad == 4);
                        CHECK(o.jump < 0.005);
                        if (std::getenv("SHOW")) std::printf("   %s: %.2f to %.2f, %d%s, %.4f\n", what.c_str(), o.from, o.to, o.quad, o.crashed ? " falls" : "", o.jump);
                    }
                    CHECK(seen > 0);
                }
    std::printf(failures ? "%d checks FAILED\n" : "course: all checks passed\n", failures);
    return failures ? 1 : 0;
}
