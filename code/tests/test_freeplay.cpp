// Free-play API: the pass is chosen element by element while it runs
// (chooseNext), and tuck/twist pressed before takeoff are held until the
// flight starts. Each case must give the same pass as declaring it up front.
#include <cstdio>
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
    // tuck pressed from the start of the tuck's contact: same salto (tuck applied at takeoff)
    Out e = runFree({SkillId::BackHandspring, SkillId::BackTuck}, false, true);
    std::printf("early tuck: rot %.3f stuck %d crashed %d\n", e.lastRot, e.stuck, e.crashed);
    // tucking from takeoff (instead of the tuned tuck delay) gives more rotation
    Out n = runFree({SkillId::BackHandspring, SkillId::BackTuck}, false, false);
    check(e.lastRot > n.lastRot + 0.02, "tuck pressed in contact is applied from takeoff");
    std::printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
