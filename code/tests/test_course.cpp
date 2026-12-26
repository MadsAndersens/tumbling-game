// Passes over freestyle setups: up off the trampoline, a front salto with and without the half, and on.
#include <algorithm>
#include <cmath>
#include <cstdio>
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
    if (k + 1 != m) pc.setElement(1, SkillId::Whip, p);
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
                    // off the double mini behind the plateau: 1.31 to 1.52 s on film, a little more here
                    if (std::string(name) == "Plateau") {
                        const SkillReport& last = p.reports[p.reports.size() - 2];
                        CHECK(last.free && last.flightTime > 1.5 && last.flightTime < 2.0);
                        CHECK(p.bed > 0.3);
                    }
                }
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
    std::printf(failures ? "%d checks FAILED\n" : "course: all checks passed\n", failures);
    return failures ? 1 : 0;
}
