// Validation harness: runs each skill from a published touchdown state and
// compares simulated takeoff/flight/landing values with published measurements.
// Also runs full passes. Prints Markdown (used for VALIDATION.md).
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "tumble/skills.hpp"
using namespace tumble;

struct Row {
    std::string skill, quantity, source;
    double sim, ref, tolAbs;   // pass if |sim-ref| <= tolAbs
    bool tuned;                // value was a tuning target (agreement expected, not independent)
};
static std::vector<Row> rows;
static void add(const std::string& sk, const std::string& q, double sim, double ref, double tol, const std::string& src, bool tuned) {
    rows.push_back({sk, q, src, sim, ref, tol, tuned});
}

static SkillReport runSingle(SkillId id, double speed, std::vector<Params> prm = {}, PassController** keep = nullptr) {
    static Body body;
    Simulator sim(body);
    PassController pc(sim, {id}, prm);
    pc.adaptive = false;  // single skills: the tuned technique itself
    pc.reset(speed);
    pc.run(6.0);
    (void)keep;
    SkillReport r = pc.reports().front();
    if (pc.crashed()) r.landedOnFeet = false;
    return r;
}

int main() {
    // --- Yeadon & King (2002) layout from the measured touchdown (4.46, -0.67 m/s)
    {
        auto r = runSingle(SkillId::BackLayout, 4.46);
        const char* s = "Yeadon & King 2002";
        add("back_layout", "takeoff vertical velocity (m/s)", r.vTakeoff.z, 5.06, 0.30, s, true);
        add("back_layout", "takeoff vertical velocity vs Y&K's own torque-driven model (m/s)", r.vTakeoff.z, 4.69, 0.15,
            "Yeadon & King 2002, matching simulation", false);
        add("back_layout", "takeoff horizontal velocity (m/s)", r.vTakeoff.x, 2.75, 0.40, s, true);
        add("back_layout", "takeoff angular momentum (kg m^2/s)", r.LTakeoff.y, 56, 6, s, true);
        add("back_layout", "contact time (s)", r.contactTime, 0.12, 0.02, s, true);
        add("back_layout", "peak vertical GRF (N), range 6874-8423", r.peakGrf, 7648, 775, "Mkaouer 2013", false);
        add("back_layout", "somersault in flight (rev), lands upright", r.somersault, 1.0, 0.1, "definition", false);
        add("back_layout", "lands on the mat (autopilot spotting), 1 = yes", r.landedOnFeet ? 1 : 0, 1, 0.5, "simulation outcome", false);
        add("back_layout", "joint strength ratio", r.strengthRatio, 0.7, 0.7, "limits (guess); <= 1.4 allows eccentric", false);
    }
    // --- Double back tuck from the Yeadon & King double-layout touchdown (4.83, -0.27)
    {
        auto r = runSingle(SkillId::DoubleBackTuck, 4.83);
        const char* g = "Geiblinger et al. 1995 (Worlds, men)";
        add("double_back_tuck", "takeoff vertical velocity (m/s)", r.vTakeoff.z, 4.2, 0.25, g, true);
        add("double_back_tuck", "takeoff horizontal velocity (m/s)", r.vTakeoff.x, 3.21, 0.4, g, true);
        add("double_back_tuck", "contact time (s)", r.contactTime, 0.13, 0.02, g, true);
        add("double_back_tuck", "peak vertical GRF (N), range 6874-8423", r.peakGrf, 7648, 775, "Mkaouer 2013", true);
        add("double_back_tuck", "peak COM height (m)", r.peakCom, 2.16, 0.15, g, false);
        add("double_back_tuck", "vertical landing speed (m/s)", -r.vLandVert, 4.97, 0.32, g, false);
        add("double_back_tuck", "somersault in flight (rev)", r.somersault, 2.0, 0.15, "definition", false);
        add("double_back_tuck", "lands on the mat (autopilot spotting), 1 = yes", r.landedOnFeet ? 1 : 0, 1, 0.5, "simulation outcome", false);
        add("double_back_tuck", "joint strength ratio", r.strengthRatio, 0.7, 0.7, "limits (guess); <= 1.4 allows eccentric", false);
    }
    // --- Twisting: twist achieved and the tilt it needed (Yeadon 1993 theory:
    // twist rate ~ L sin(tilt) / I_long; the research reference estimated the
    // tilt needed for 1 and 2 twists in a layout from flight time and inertia).
    {
        auto r1 = runSingle(SkillId::FullTwist, 4.46);
        add("full_twist", "twists in flight (rev)", r1.twist, 1.0, 0.08, "definition", true);
        add("full_twist", "peak tilt angle (deg)", r1.maxTilt, 6.2, 4.0, "research ref. estimate", false);
        add("full_twist", "lands on the mat (autopilot spotting), 1 = yes", r1.landedOnFeet ? 1 : 0, 1, 0.5, "simulation outcome", false);
        add("full_twist", "joint strength ratio", r1.strengthRatio, 0.7, 0.7, "limits (guess); <= 1.4 allows eccentric", false);
        auto r2 = runSingle(SkillId::DoubleFull, 4.46);
        add("double_full", "twists in flight (rev)", r2.twist, 2.0, 0.1, "definition", true);
        add("double_full", "peak tilt angle (deg)", r2.maxTilt, 12.4, 5.0, "research ref. estimate", false);
        add("double_full", "lands on the mat (autopilot spotting), 1 = yes", r2.landedOnFeet ? 1 : 0, 1, 0.5, "simulation outcome", false);
        add("double_full", "joint strength ratio", r2.strengthRatio, 0.7, 0.7, "limits (guess); <= 1.4 allows eccentric", false);
    }
    {
        auto r = runSingle(SkillId::BackTuck, 4.46);
        add("back_tuck", "takeoff vertical velocity (m/s)", r.vTakeoff.z, 3.6, 0.5, "research ref. estimate (guess)", true);
        add("back_tuck", "lands on the mat (autopilot spotting), 1 = yes", r.landedOnFeet ? 1 : 0, 1, 0.5, "simulation outcome", false);
        add("back_tuck", "somersault in flight (rev)", r.somersault, 1.0, 0.12, "definition", false);
        add("back_tuck", "joint strength ratio", r.strengthRatio, 0.7, 0.7, "limits (guess); <= 1.4 allows eccentric", false);
    }

    printf("## Skill-level comparison with published data\n\n");
    printf("Each skill starts from a measured touchdown state (Yeadon & King 2002) and runs with its default (tuned) technique.\n");
    printf("'Tuned' rows were optimisation targets, so agreement there shows the model *can* reproduce the data; the other rows are independent checks.\n\n");
    printf("| skill | quantity | simulated | published | tolerance | result | tuned? | source |\n|---|---|---|---|---|---|---|---|\n");
    int pass = 0, indep = 0, indepPass = 0;
    for (auto& r : rows) {
        const bool ok = std::fabs(r.sim - r.ref) <= r.tolAbs;
        pass += ok;
        if (!r.tuned) { ++indep; indepPass += ok; }
        printf("| %s | %s | %.3g | %.3g | ±%.3g | %s | %s | %s |\n", r.skill.c_str(), r.quantity.c_str(), r.sim, r.ref, r.tolAbs,
               ok ? "pass" : "**FAIL**", r.tuned ? "yes" : "no", r.source.c_str());
    }
    printf("\n%d/%d within tolerance; independent checks: %d/%d.\n\n", pass, (int)rows.size(), indepPass, indep);

    // --- Passes
    printf("## Passes (autopilot)\n\n| pass | result | landing |\n|---|---|---|\n");
    std::vector<std::vector<SkillId>> passes = {
        {SkillId::RoundOff, SkillId::BackHandspring, SkillId::BackLayout},
        {SkillId::RoundOff, SkillId::BackHandspring, SkillId::BackTuck},
        {SkillId::RoundOff, SkillId::BackHandspring, SkillId::FullTwist},
        {SkillId::RoundOff, SkillId::BackHandspring, SkillId::DoubleFull},
        {SkillId::RoundOff, SkillId::BackHandspring, SkillId::DoubleBackTuck},
        {SkillId::RoundOff, SkillId::BackHandspring, SkillId::Whip, SkillId::BackLayout},
        {SkillId::RoundOff, SkillId::BackHandspring, SkillId::BackHandspring, SkillId::BackHandspring,
         SkillId::Whip, SkillId::BackHandspring, SkillId::BackHandspring, SkillId::DoubleBackTuck},
        {SkillId::RoundOff, SkillId::BackHandspring, SkillId::Whip, SkillId::Whip, SkillId::Whip,
         SkillId::BackHandspring, SkillId::BackHandspring, SkillId::BackLayout},
    };
    Body body;
    for (auto& ps : passes) {
        Simulator sim(body);
        PassController pc(sim, ps);
        pc.reset(5.0);
        pc.run(12.0);
        std::string name;
        for (auto id : ps) name += std::string(name.empty() ? "" : ", ") + skillName(id);
        std::string res;
        const auto& R = pc.reports();
        int done = 0;
        for (auto& r : R) if (r.id != SkillId::Landing && r.flightTime > 0) ++done;
        if (pc.crashed()) {
            res = "failed in element " + std::to_string(R.size()) + " (" + skillName(R.back().id) + "): " + pc.crashReason();
        } else {
            res = "completed (" + std::to_string(done) + "/" + std::to_string(ps.size()) + " elements)";
        }
        std::string land = "-";
        if (!pc.crashed() && R.back().id == SkillId::Landing) {
            char buf[96];
            snprintf(buf, sizeof buf, "%s (COM %.2f m from feet centre)", R.back().stuck ? "stuck" : "not stuck", R.back().comOverFeet);
            land = buf;
        }
        printf("| %s | %s | %s |\n", name.c_str(), res.c_str(), land.c_str());
    }
    return 0;
}
