// Free-play API: the pass is chosen element by element while it runs
// (chooseNext), and tuck/twist pressed before takeoff are held until the
// flight starts. Each case must give the same pass as declaring it up front.
#include <array>
#include <cstdio>
#include <chrono>
#include <cmath>
#include "tumble/skills.hpp"
using namespace tumble;

struct Out { bool crashed; std::vector<SkillId> ids; double lastRot, lastTwist; bool stuck; };

static Out runFree(std::vector<SkillId> plan, bool adaptive, bool earlyInputs) {
    Body body; Simulator sim(body);
    // declared pass: round-off only; everything after is chosen on the fly
    PassController pc(sim, {SkillId::RoundOff});
    pc.adaptive = adaptive;
    pc.reset(5.0);
    size_t chosen = 0;
    int lastSkill = -1;
    while (!pc.finished() && sim.state().t < 12) {
        if (pc.currentSkill() != lastSkill) {   // a new element started: choose what follows it
            lastSkill = pc.currentSkill();
            // adaptive look-ahead plans each contact for the element after it: choose two ahead
            const int ahead = adaptive ? 2 : 1;
            while ((int)chosen < lastSkill + ahead && chosen <= plan.size()) {
                pc.setElement((int)chosen + 1, chosen < plan.size() ? plan[chosen] : SkillId::Landing);
                ++chosen;
            }
        }
        if (earlyInputs && pc.pass()[pc.currentSkill()] == SkillId::BackTuck) pc.input(Input::Tuck);
        pc.step(4e-4);
    }
    Out o{pc.crashed(), {}, 0, 0, false};
    for (auto& r : pc.reports()) o.ids.push_back(r.id);
    if (pc.reports().size() >= 2) {
        auto& r = pc.reports()[pc.reports().size() - 2];
        o.lastRot = r.somersault; o.lastTwist = r.twist;
    }
    o.stuck = !pc.crashed() && pc.reports().back().stuck;
    return o;
}

static Out runDeclared(std::vector<SkillId> pass, bool adaptive) {
    Body body; Simulator sim(body);
    PassController pc(sim, pass);
    pc.adaptive = adaptive;
    pc.reset(5.0);
    pc.run(12.0);
    Out o{pc.crashed(), {}, 0, 0, false};
    for (auto& r : pc.reports()) o.ids.push_back(r.id);
    auto& r = pc.reports()[pc.reports().size() - 2];
    o.lastRot = r.somersault; o.lastTwist = r.twist;
    o.stuck = !pc.crashed() && pc.reports().back().stuck;
    return o;
}

// Largest change in speed of any segment within 4 ms, from the first hand to the
// last landing. A limb that is set to another pose, stopped dead or flicked by
// the foot correction shows here as 10 to 50 m/s; muscles and floor give 2 to 5.
static double worstJump(std::vector<SkillId> pass, double& at) {
    Body body; Simulator sim(body);
    PassController pc(sim, pass);
    pc.reset(6.5);
    std::array<Vec3, kNumSeg> o0{}, v0{};
    double worst = 0; at = 0;
    for (int n = 0; !pc.finished() && !pc.crashed() && sim.state().t < 12; ++n) {
        const double t0 = sim.state().t;
        for (int i = 0; i < 10; ++i) pc.step(4e-4);
        const auto k = sim.kinematics();
        const double dt = sim.state().t - t0;
        for (int s = 0; s < kNumSeg; ++s) {
            const Vec3 v = (k.origin[s] - o0[s]) / dt;
            if (n > 1 && norm(v - v0[s]) > worst) { worst = norm(v - v0[s]); at = t0; }
            v0[s] = v; o0[s] = k.origin[s];
        }
    }
    return pc.crashed() ? 1e9 : worst;
}

int main() {
    int fails = 0;
    auto check = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; };
    for (bool adaptive : {false, true}) {
        std::vector<SkillId> plan = {SkillId::BackHandspring, SkillId::BackTuck};
        Out f = runFree(plan, adaptive, false);
        Out d = runDeclared({SkillId::RoundOff, SkillId::BackHandspring, SkillId::BackTuck}, adaptive);
        std::printf("adaptive=%d free: %zu reports rot %.3f stuck %d | declared: rot %.3f stuck %d\n",
                    adaptive, f.ids.size(), f.lastRot, f.stuck, d.lastRot, d.stuck);
        check(f.ids.size() == 4 && f.ids[1] == SkillId::BackHandspring && f.ids[2] == SkillId::BackTuck, "chooseNext builds RO,BHS,tuck,landing");
        check(std::fabs(f.lastRot - d.lastRot) < 1e-6 && f.stuck == d.stuck, "free play identical to declared pass");
    }
    // tuck held from the start of the contact until the landing: the salto that
    // was picked is tucked already, so its flight stays as planned
    Out e = runFree({SkillId::BackHandspring, SkillId::BackTuck}, false, true);
    Out n = runFree({SkillId::BackHandspring, SkillId::BackTuck}, false, false);
    std::printf("tuck held: rot %.3f (without %.3f) stuck %d crashed %d\n", e.lastRot, n.lastRot, e.stuck, e.crashed);
    check(e.stuck && std::fabs(e.lastRot - n.lastRot) < 0.005, "tuck held in a tucked salto: the same salto");
    // clips and physics take over from each other without a jump of the limbs
    {
        double at = 0;
        const double j = worstJump({SkillId::RoundOff, SkillId::Whip, SkillId::Whip, SkillId::Whip, SkillId::DoubleBackTuck, SkillId::Landing}, at);
        std::printf("largest jump in limb speed %.1f m/s at t = %.3f s\n", j, at);
        check(j < 7.0, "round-off, three whips, double back: no limb jumps");
        const double h = worstJump({SkillId::RoundOff, SkillId::BackHandspring, SkillId::BackHandspring, SkillId::Whip, SkillId::BackHandspring, SkillId::DoubleBackTuck, SkillId::Landing}, at);
        std::printf("with handsprings: %.1f m/s at t = %.3f s\n", h, at);
        check(h < 7.0, "handsprings between them: no limb jumps");
    }
    // the game takes the engine's steps between two pictures: none may take long
    {
        Body body; Simulator sim(body);
        PassController pc(sim, {SkillId::RoundOff, SkillId::Whip, SkillId::BackHandspring, SkillId::Whip, SkillId::DoubleBackTuck});
        pc.reset(6.5);
        double worst = 0, at = 0;
        while (!pc.finished() && sim.state().t < 12) {
            const auto a = std::chrono::steady_clock::now();
            pc.step(4e-4);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
            if (ms > worst) { worst = ms; at = sim.state().t; }
        }
        std::printf("longest single step %.0f ms at t = %.3f s\n", worst, at);
        check(worst < 150, "no step makes the game stand still");
    }
    std::printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
