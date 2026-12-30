#include "tumble/skills.hpp"
#include "tumble/motion.hpp"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace tumble {

Params defaultTechnique(SkillId id);

namespace {
const std::vector<int> kArms{ShoulderL, ElbowL, WristL, ShoulderR, ElbowR, WristR};
const std::vector<int> kLegs{HipL, KneeL, AnkleL, HipR, KneeR, AnkleR};
const std::vector<int> kSpine{Lumbar, Thoracic, Neck};

bool isHand(int seg) { return seg == HandL || seg == HandR; }
bool isFoot(int seg) { return seg == FootL || seg == FootR; }

void setBoth(Pose& p, int jl, int jr, const Vec3& v) { p[jl] = v; p[jr] = v; }

// Helper building poses from a few numbers (radians).
// Hip adduction that brings the feet together (hip joint centres are ~0.17 m
// apart, so zero adduction leaves the feet a hip-width apart). Tumblers keep
// the legs squeezed together in flight and through the snap-downs
// (measured on the figure: ~0.08-0.10 rad per side). Applied from each feet
// takeoff until the feet are back on the floor (legsTogether()); in foot
// contact the feet stay about hip-width apart (stance).
constexpr double kLegsTogether = 0.0;

// Hold-to-twist: no faster than this (rad/s) with a twist started in the air (a
// double full in a flight of 0.9 s) and along with a clip (a Miller in 1 s),
// and the time the arms take to come in (s; less when there is not much left).
constexpr double kTwistMost = 23.0, kClipTwistMost = 27.5, kArmsIn = 0.28;
double armsIn(double left) { return std::clamp(0.4 * left, 0.16, kArmsIn); }

Pose makePose(double spine, double shoulder, double hip, double knee, double ankle, double elbow = 0,
              double shoulderAbd = 0) {
    Pose p;
    p[Lumbar] = {spine * 0.6, 0, 0};
    p[Thoracic] = {spine * 0.4, 0, 0};
    p[Neck] = {0, 0, 0};
    setBoth(p, ShoulderL, ShoulderR, {shoulder, shoulderAbd, 0});
    setBoth(p, ElbowL, ElbowR, {elbow, 0, kForearmNeutral});
    setBoth(p, HipL, HipR, {hip, 0, 0});
    setBoth(p, KneeL, KneeR, {knee, 0, 0});
    setBoth(p, AnkleL, AnkleR, {ankle, 0, 0});
    return p;
}

// Posture at touchdown that every element's technique is tuned from: arms up,
// hips and knees slightly bent, toes pointed. Linking elements (round-off,
// handspring, whip) move into it before the next touchdown.
Pose entryPose() { return makePose(0.2, 2.6, 0.5, 0.2, 0.3); }
}  // namespace

const char* skillName(SkillId id) {
    switch (id) {
        case SkillId::RoundOff: return "round_off";
        case SkillId::BackHandspring: return "back_handspring";
        case SkillId::Whip: return "whip";
        case SkillId::BackTuck: return "back_tuck";
        case SkillId::BackLayout: return "back_layout";
        case SkillId::FullTwist: return "full_twist";
        case SkillId::DoubleFull: return "double_full";
        case SkillId::DoubleBackTuck: return "double_back_tuck";
        case SkillId::Landing: return "landing";
        case SkillId::DoubleLayout: return "double_layout";
        case SkillId::FullFullLayout: return "full_full_layout";
        case SkillId::FullFullTuck: return "full_full_tuck";
        case SkillId::TripleBackTuck: return "triple_back_tuck";
        case SkillId::Miller: return "miller";
        case SkillId::HalfTwist: return "half_twist";
        case SkillId::OneHalfTwist: return "one_half_twist";
        case SkillId::FullInTuck: return "full_in_tuck";
        case SkillId::FullOutTuck: return "full_out_tuck";
        case SkillId::BackPike: return "back_pike";
        case SkillId::ExitShort: return "exit_short";
        case SkillId::ExitOver: return "exit_over";
        case SkillId::FullInLayout: return "full_in_layout";
        case SkillId::FullOutLayout: return "full_out_layout";
        case SkillId::Salto: return "salto";
        case SkillId::FrontSalto: return "front_salto";
        case SkillId::TripleLayout: return "triple_layout";
        case SkillId::QuadBackTuck: return "quad_back_tuck";
    }
    return "?";
}

SkillId skillFromName(const std::string& n) {
    for (auto id : allSkills()) if (n == skillName(id)) return id;
    for (auto id : bigSkills()) if (n == skillName(id)) return id;
    if (n == "exit_short") return SkillId::ExitShort;
    if (n == "exit_over") return SkillId::ExitOver;
    if (n == "landing") return SkillId::Landing;
    if (n == "salto") return SkillId::Salto;
    if (n == "front_salto") return SkillId::FrontSalto;
    if (n == "triple_layout") return SkillId::TripleLayout;
    if (n == "quad_back_tuck") return SkillId::QuadBackTuck;
    throw std::runtime_error("unknown skill: " + n);
}

std::vector<SkillId> bigSkills() {
    return {SkillId::DoubleLayout, SkillId::FullFullLayout, SkillId::FullFullTuck, SkillId::TripleBackTuck, SkillId::Miller,
            SkillId::HalfTwist, SkillId::OneHalfTwist, SkillId::FullInTuck, SkillId::FullOutTuck, SkillId::BackPike,
            SkillId::FullInLayout, SkillId::FullOutLayout};
}
SkillId baseSkill(SkillId id) {
    switch (id) {
        case SkillId::DoubleLayout: case SkillId::FullFullLayout: case SkillId::FullFullTuck:
        case SkillId::TripleBackTuck: case SkillId::Miller:
        case SkillId::FullInTuck: case SkillId::FullOutTuck:
        case SkillId::FullInLayout: case SkillId::FullOutLayout: case SkillId::FrontSalto:
        case SkillId::TripleLayout: case SkillId::QuadBackTuck: return SkillId::DoubleBackTuck;
        case SkillId::HalfTwist: case SkillId::OneHalfTwist: return SkillId::FullTwist;
        case SkillId::BackPike: return SkillId::BackTuck;
        case SkillId::Salto: return SkillId::BackLayout;
        default: return id;
    }
}
double skillSomersaults(SkillId id) {
    switch (id) {
        case SkillId::BackTuck: case SkillId::BackLayout: case SkillId::FullTwist: case SkillId::DoubleFull:
        case SkillId::HalfTwist: case SkillId::OneHalfTwist: case SkillId::BackPike: case SkillId::Salto: case SkillId::FrontSalto: return 1;
        case SkillId::DoubleBackTuck: case SkillId::DoubleLayout: case SkillId::FullFullLayout: case SkillId::FullFullTuck: case SkillId::Miller:
        case SkillId::FullInTuck: case SkillId::FullOutTuck:
        case SkillId::FullInLayout: case SkillId::FullOutLayout: return 2;
        case SkillId::TripleBackTuck: case SkillId::TripleLayout: return 3;
        case SkillId::QuadBackTuck: return 4;
        default: return 0;
    }
}
double skillTwists(SkillId id) {
    switch (id) {
        case SkillId::HalfTwist: return 0.5;
        case SkillId::FullTwist: case SkillId::FullInTuck: case SkillId::FullOutTuck:
        case SkillId::FullInLayout: case SkillId::FullOutLayout: return 1;
        case SkillId::OneHalfTwist: return 1.5;
        case SkillId::DoubleFull: case SkillId::FullFullLayout: case SkillId::FullFullTuck: return 2;
        case SkillId::Miller: return 3;
        default: return 0;
    }
}

// Saltos that take off the same and differ in their twists only. A double has a
// single twist in the first somersault (a full-in) or in the second (a
// full-out). Half twists in the single alone: they end the pass, and there is
// no landing for a double that comes down facing forward.
struct TwistFamily {
    std::vector<std::pair<double, SkillId>> by;   // number of twists, element
    SkillId late;                                 // the one twist, made late
    double lateFrom;                              // it is that one when he starts it after this part of the flight
    SkillId with(double n, bool isLate) const {
        SkillId s = by.front().second;
        for (const auto& b : by) if (b.first < n + 0.25) s = b.second;
        return isLate && skillTwists(s) == 1 ? late : s;
    }
};
static const TwistFamily* twistFamily(SkillId s) {
    static const TwistFamily all[] = {
        {{{0, SkillId::BackLayout}, {0.5, SkillId::HalfTwist}, {1, SkillId::FullTwist}, {1.5, SkillId::OneHalfTwist}, {2, SkillId::DoubleFull}}, SkillId::FullTwist, 1},
        {{{0, SkillId::DoubleLayout}, {1, SkillId::FullInLayout}, {2, SkillId::FullFullLayout}, {3, SkillId::Miller}}, SkillId::FullOutLayout, 0.25},
        {{{0, SkillId::DoubleBackTuck}, {1, SkillId::FullInTuck}, {2, SkillId::FullFullTuck}}, SkillId::FullOutTuck, 0.15},
    };
    for (const auto& f : all) {
        if (f.late == s) return &f;
        for (const auto& b : f.by) if (b.second == s) return &f;
    }
    return nullptr;
}

std::vector<SkillId> allSkills() {
    return {SkillId::RoundOff, SkillId::BackHandspring, SkillId::Whip, SkillId::BackTuck,
            SkillId::BackLayout, SkillId::FullTwist, SkillId::DoubleFull, SkillId::DoubleBackTuck};
}

// Technique parameters. Times in s, angles in rad. All are technique choices of
// the (simulated) athlete, hand-set then tuned so the simulated pass reproduces
// published takeoff data (see tools/tune and VALIDATION.md).
// Tuned technique values (generated by tools/apply_tuned.py from tools/tune
// output; see VALIDATION.md for the targets each was tuned to).
static const std::map<std::string, Params> kTuned = {
#include "tuned_params.inc"
};
// Technique overrides of this thread (tools/tune --tech): merged over kTuned,
// and the guide references are then recorded per thread with them, so a trial
// is guided exactly as the deployed technique would be.
thread_local std::map<std::string, Params> tlTech;
thread_local bool tlTechOn = false;
static const Params* tech(const std::string& k) {
    if (tlTechOn) { auto i = tlTech.find(k); if (i != tlTech.end()) return &i->second; }
    auto i = kTuned.find(k);
    return i == kTuned.end() ? nullptr : &i->second;
}
static bool techCount(const std::string& k) { return tech(k) != nullptr; }
// Decided in the air only, with no clip of their own: the triple straight goes by the
// double's, the quadruple by the triple's.
static SkillId playedAs(SkillId s) { return s == SkillId::TripleLayout ? SkillId::DoubleLayout : s == SkillId::QuadBackTuck ? SkillId::TripleBackTuck : s; }
// a straight full-in or full-out is taken off, and left again, like a double straight
static std::string rowName(SkillId s) { s = playedAs(s); return skillName(s == SkillId::FullInLayout || s == SkillId::FullOutLayout ? SkillId::DoubleLayout : s); }

Params defaultParams(SkillId id) {
    Params p = defaultTechnique(id);
    auto it = tech(skillName(id));
    if (it) for (auto& kv : (*it)) p[kv.first] = kv.second;
    // State at touchdown when a pass starts with this skill (no round-off).
    // [GUESS, typical round-off exit; tuned so repeated handsprings are steady]
    p.insert({"startSpeed", 4.46});   // approach speed of the standalone (tuning) start
    p.insert({"startLean", -0.6});
    p.insert({"startOmega", 4.0});
    p.insert({"startVz", -1.0});
    p.insert({"startDrop", 0.003});   // height of the lowest point above the floor at the start (m)
    // Autopilot spotting for the final landing: on/off and the target angular
    // momentum about the feet at touchdown (kg m^2/s), centre of the window
    // where landing-only simulations stick (see tools/validation_notes.md).
    p.insert({"spot", 1.0});
    p.insert({"landH", 100.0});
    p.insert({"landHold", 0.6});    // s on the mat before the landing is judged
    p.insert({"steerKp", 900.0});   // steering in support: PD on heading/roll [GUESS, ~30 rad/s bandwidth]
    p.insert({"steerKd", 60.0});
    p.insert({"roKp", 900.0});      // round-off: heading feedback on the hands [GUESS]
    p.insert({"roKd", 60.0});
    return p;
}

Params defaultTechnique(SkillId id) {
    switch (id) {
        case SkillId::RoundOff:
            // tuned with tools: trunk -64 deg at landing, facing back, 0.22 s flight
            return {{"entryAngle", 2.9698}, {"entryOmega", 4.8330}, {"entryVz", -0.4342}, {"entrySplit", 0.6430},
                    {"entryTwist", 2.2000}, {"entryTwistRate", 7.4733},
                    {"halfTurnTime", 0.3000}, {"snapHip", 0.5840}, {"snapTime", 0.1765}, {"shoulderPush", -0.2566},
                    {"landHip", 0.35}, {"landKnee", 0.25}, {"landShoulder", 1.6}, {"yawTorqueMax", 400},
                    {"archHip", 0.2000}, {"archSpine", -0.0965}, {"joinTime", 0.1230}, {"snapDelay", 0.1276}};
        case SkillId::BackHandspring:
            return {{"kneeAbs", 0.45}, {"tExt", 0.03}, {"extTime", 0.07}, {"hipExt", -0.35}, {"archSpine", -0.55},
                    {"armSwing", 3.4}, {"armTime", 0.12}, {"snapHip", 0.5}, {"snapTime", 0.10},
                    {"shoulderPush", 0.0}, {"landHip", 0.35}, {"landKnee", 0.2}, {"landShoulder", 1.6},
                    {"snapFb", 1.0}, {"snapX", 0.0}, {"pushK", 0.0}};
        case SkillId::Whip:
            return {{"kneeAbs", 0.4}, {"tExt", 0.03}, {"extTime", 0.07}, {"hipExt", -0.4}, {"archSpine", -0.6},
                    {"armSwing", 3.3}, {"armTime", 0.11}, {"snapAngle", 3.6}, {"snapHip", 0.45}, {"snapTime", 0.12},
                    {"landShoulder", 1.6}, {"landKnee", 0.2}, {"guideZeroLxz", 1.0}};
        case SkillId::DoubleBackTuck:
            // tuned (tools/tune) from the Yeadon & King (2002) touchdown state toward
            // Geiblinger takeoff values; see VALIDATION.md
            return {{"kneeAbs", 0.4641}, {"tExt", 0.0130}, {"extTime", 0.1309}, {"hipExt", 0.2736}, {"leanSpine", 0.2350},
                    {"armSwing", 2.1528}, {"armTime", 0.1950}, {"tTuck", 0.05}, {"tuckTime", 0.18},
                    {"openAngle", 10.5108}, {"openTime", 0.14},
                    {"landShoulder", 1.6}, {"landHip", 0.4}, {"landKnee", 0.3},
                    {"startLean", -1.0333}, {"startOmega", 10.0}, {"startVz", -0.27}};
        case SkillId::BackTuck: {
            const bool dbl = false;
            return {{"kneeAbs", 0.45}, {"tExt", 0.03}, {"extTime", 0.08}, {"hipExt", -0.05}, {"leanSpine", 0.0},
                    {"armSwing", 3.1}, {"armTime", 0.10}, {"tTuck", 0.05}, {"tuckTime", 0.18},
                    {"openAngle", dbl ? 3.6 * kPi - 0.2 : 1.6 * kPi}, {"openTime", 0.14},
                    {"landShoulder", 1.6}, {"landHip", 0.4}, {"landKnee", 0.3}};
        }
        case SkillId::BackLayout:
        case SkillId::FullTwist:
        case SkillId::DoubleFull: {
            const double twists = id == SkillId::FullTwist ? 1 : (id == SkillId::DoubleFull ? 2 : 0);
            return {{"kneeAbs", 0.45}, {"tExt", 0.03}, {"extTime", 0.08}, {"hipExt", -0.05}, {"leanSpine", 0.0},
                    {"armSwing", 3.1}, {"armTime", 0.10}, {"flightArch", -0.15}, {"armsDown", 1.0},
                    {"twists", twists}, {"twistStart", 0.12}, {"armLagTime", 0.06}, {"wrapTime", 0.12},
                    {"unwrapLead", 0.30}, {"unwrapFlex", 1.9}, {"unwrapAbd", 0.35}, {"pikeAngle", 1.65 * kPi}, {"landShoulder", 1.6}, {"contactTwist", 0.0},
                    {"landHip", 0.35}, {"landKnee", 0.25}};
        }
        case SkillId::Landing:
            // absorb posture from competition video (QA v3 L1/L3): knees ~90 deg,
            // trunk 30-45 deg forward over the thighs, hands forward-down near
            // the knees, then a quick stand-up (0.4-0.6 s) with the arms rising
            return {{"absorbKnee", 1.6}, {"absorbHip", 1.6}, {"absorbTime", 0.5}, {"armsFwd", 0.6}, {"absorbSpine", 0.4},
                    // balance feedback gains (rad per m of capture-point error) [tuned]
                    {"balHip", 0.0}, {"balArms", 0.0}, {"balAnkle", 0.0}, {"balKnee", 0.0},
                    {"landStiff", 1.0}, {"landDamp", 1.0}, {"landAnkleDamp", 1.0}, {"toeDown", 0.0},
                    // planned absorption (absorbDepth > 0) [GUESS: hips sink ~0.3 m, typical
                    // of competition landings]; landH: spotting target, angular
                    // momentum about the feet at touchdown (kg m^2/s) [tuned with assist]
                    {"absorbDepth", 0.2}, {"absorbPre", 0.5}, {"landHold", 1.4}, {"landH", 60.0},
                    {"standUp", 1.0}, {"standDelay", 0.0}, {"standTime", 0.45},
                    // balance assist (installLandingAssist) [GUESS gains]
                    {"assist", 1.0}, {"asKv", 10.0}, {"asKp", 25.0}, {"asKw", 15.0}, {"asCop", 0.20},   // 0.20 m (was 0.10): Coach saves graded double backs
                    // caps: total horizontal ground force <= asMu * N (landing GRFs are
                    // mostly vertical, horizontal/vertical ~0.3-0.5 [GUESS]), and the
                    // assist itself <= asMax body weights
                    {"asMu", 0.7}, {"asMax", 1.5},
                    {"tdHip", 0.6}, {"tdKnee", 0.7}};  // touchdown posture, only for landing-only tests
        default: break;   // the others come from clips
    }
    return {};
}

// What a salto that is decided in the air is taken off as, by the shape held. (With
// Shift down as well he sets the twist going on the floor: his shoulders lead)
static SkillId shapeSkill(Shape s, bool twists = false) {
    if (twists && s == Shape::Tight) return SkillId::FullFullLayout;
    if (twists && s == Shape::Tuck) return SkillId::FullFullTuck;
    return s == Shape::Tuck ? SkillId::DoubleBackTuck : s == Shape::Tight ? SkillId::DoubleLayout : s == Shape::Pike ? SkillId::BackPike : SkillId::BackLayout;
}

// How a salto decided in the air takes off: with the shape he holds by then, on s
// after the touchdown. For the straight double he goes deeper into the floor and
// lets himself fall back over his feet. Once he is on his way up that is over: he
// takes off as for any other and stretches in the air.
static SkillId takeoffSkill(Shape s, bool twists, double on) {
    return shapeSkill(s == Shape::Tight && on > PassController::kLateUp ? Shape::Open : s, twists);
}

PassController::PassController(Simulator& sim, std::vector<SkillId> pass, std::vector<Params> params)
    : sim_(&sim), loads_(sim.body()), pass_(std::move(pass)), params_(std::move(params)) {
    // a half or 1 1/2 twist lands facing forward: the pass ends there (Mads)
    for (size_t i = 0; i < pass_.size(); ++i)
        if (std::fmod(skillTwists(pass_[i]) + 1e-9, 1.0) > 0.25) { pass_.resize(i + 1); break; }
    params_.resize(std::min(params_.size(), pass_.size()));
    pass_.push_back(SkillId::Landing);
    free_.assign(pass_.size(), 0);
    for (size_t i = 0; i < pass_.size(); ++i)
        if (pass_[i] == SkillId::Salto) { free_[i] = 1; pass_[i] = shapeSkill(held_); }
    variant_ = pass_;
    for (auto& k : pass_) k = baseSkill(k);
    params_.resize(pass_.size());
    overrides_ = params_;
    for (size_t i = 0; i < pass_.size(); ++i) params_[i] = buildParams((int)i, overrides_[i]);
    clipOf(0);   // reads the built-in clips now (50 ms), not at the first takeoff
}

Params PassController::buildParams(int i, const Params& overrides) const {
    Params d = defaultParams(pass_[i]);
    // Technique adapted to the preceding element (entry state differs, e.g.
    // a handspring out of a round-off vs out of a whip): entries named
    // "<previous>__<skill>" in tuned_params.inc, tuned in the real pass.
    // Keys "prev.<key>" there belong to the element before (e.g. how a
    // round-off snaps down into a handspring rather than into a whip).
    // Elements are linked through two standard entries: every element that
    // leads into a handspring or whip hands it the state a round-off does,
    // and every element before a salto the state a handspring does (the
    // "prev." keys of "<x>__<y>" tune how x snaps down for that). So an entry
    // without its own technique uses the round-off's / handspring's one.
    if (i > 0) {
        const SkillId c = pass_[i], pr = pass_[i - 1];
        const bool linking = c == SkillId::BackHandspring || c == SkillId::Whip;
        const SkillId stdPrev = linking ? SkillId::RoundOff : SkillId::BackHandspring;
        if (pr != stdPrev && c != SkillId::Landing && c != SkillId::RoundOff) {
            auto it = tech(std::string(skillName(stdPrev)) + "__" + skillName(c));
            if (it)
                for (auto& kv : (*it))
                    if (kv.first.rfind("prev.", 0) != 0) d[kv.first] = kv.second;
        }
        auto it = tech(std::string(skillName(pr)) + "__" + skillName(c));
        if (it)
            for (auto& kv : (*it))
                if (kv.first.rfind("prev.", 0) != 0) d[kv.first] = kv.second;
    }
    if (i + 1 < (int)pass_.size()) {
        auto it = tech(std::string(skillName(pass_[i])) + "__" + skillName(pass_[i + 1]));
        if (it)
            for (auto& kv : (*it))
                if (kv.first.rfind("prev.", 0) == 0) d[kv.first.substr(5)] = kv.second;
    }
    // big skills: entries under their own names ("whip__double_layout",
    // "double_layout__whip", "double_layout") on top of the double back's
    if (i < (int)variant_.size() && (variant_[i] != pass_[i] || (i > 0 && variant_[i - 1] != pass_[i - 1]))) {
        if (variant_[i] != pass_[i]) if (auto it = tech(rowName(variant_[i]))) for (auto& kv : (*it)) d[kv.first] = kv.second;
        if (i > 0)
            if (auto it = tech(rowName(variant_[i - 1]) + "__" + rowName(variant_[i])))
                for (auto& kv : (*it)) if (kv.first.rfind("prev.", 0) != 0) d[kv.first] = kv.second;
    }
    if (i > 0 && exitIdx_ == i - 1 && exitKind_ != 0)
        if (auto it = tech(std::string(skillName(exitKind_ < 0 ? SkillId::ExitShort : SkillId::ExitOver)) + "__" + rowName(variant_[i])))
            for (auto& kv : (*it)) if (kv.first.rfind("prev.", 0) != 0) d[kv.first] = kv.second;
    if (i + 1 < (int)variant_.size() && variant_[i] != pass_[i])
        if (auto it = tech(rowName(variant_[i]) + "__" + rowName(variant_[i + 1])))
            for (auto& kv : (*it)) if (kv.first.rfind("prev.", 0) == 0) d[kv.first.substr(5)] = kv.second;
    // decided in the air: one takeoff for whatever it becomes, as high as his
    // speed takes him, or out of another salto as high as he came down from
    if (isFree(i) && i > 0) {
        const SkillId pr = i == asWhip_ ? SkillId::Whip : variant_[i - 1];
        const bool salto = skillSomersaults(pr) >= 1;
        if (auto it = tech(std::string(salto ? "salto" : skillName(pr)) + "__salto"))
            for (auto& kv : (*it)) d[kv.first] = kv.second;
        // (the first one has used up the speed: he goes up less high than he came down
        // from, enough for one more double, never for a triple)
        if (salto && i <= (int)reports_.size() && reports_[i - 1].vLandVert < -1)
            d["kin.guideVz"] = std::clamp(-reports_[i - 1].vLandVert * 0.86, 4.0, 5.6) * (isFree(i - 1) && reports_[i - 1].came != 0 ? 0.85 : 1.0);   // (out of a bad landing still less)
        if (i + 1 < (int)pass_.size() && pass_[i + 1] == SkillId::Landing) {   // the last one: he turns all the speed he has into height
            d["kin.guideVx"] = 2.6;
            if (salto) d["kin.guideVz"] = std::max(d["kin.guideVz"], 5.0);   // (however many he has done before it)
            else d["kin.vzMore"] = 1.11;
        }
    }
    if (isFree(i - 1) && pass_[i] == SkillId::Whip && !(exitIdx_ == i - 1 && exitKind_ != 0))
        if (auto it = tech("salto__whip")) for (auto& kv : (*it)) d[kv.first] = kv.second;
    if (i == cur_ && bed_ >= 0) bedGives(d);
    for (auto& kv : overrides) d[kv.first] = kv.second;
    return d;
}

bool PassController::chooseNext(SkillId next, const Params& overrides) {
    return setElement(cur_ + 1, next, overrides);
}

bool PassController::canChoose(int idx) const {
    if (finished_ || idx <= 0 || idx < cur_ || idx > (int)pass_.size() || forcedHandspring(idx) || fly_.fall != 0) return false;
    if (idx == cur_) {
        // Just touched down for it he can still go into another one, unless he
        // is too far over his feet by now to push off from them (out of a
        // double he comes down upright).
        const Vec3 up = sim_->xstate().q.toMat().col(2);
        return phase_ == Phase::FeetContact && kin_ && !falling_ && sim_->state().t - tContactStart_ < (id() == SkillId::Landing ? kLateLanding : on("lateChoice", kLateChoice, 0.12)) && std::atan2(up.x, up.z) < pd("lateLean", 0.22);
    }
    if (pass_[idx - 1] == SkillId::Landing) return false;
    return idx > cur_ + 1 || !tooLateToChoose();
}

double PassController::timeToLanding() const {
    const double t = sim_->state().t;
    if (finished_ || onFeet()) return 0;
    if (fronting_) return std::max(0.0, front_.left());
    if (playing_) return std::max(0.0, playT0_ + roundOffMotion().t1() / playRate_ - t);
    if (clipPhase_ >= 0 && (kin_ || (kinAir_ && clipAirPlaying_))) {
        double left = std::max(0.0, (kin_ ? kinT0_ + kinTc_ : kinAirEnd_) - t);
        const auto c = clipOf(cur_);
        for (size_t i = clipPhase_ + 1; i < c->phases.size() && c->phases[i].kind != "feet"; ++i) left += c->phases[i].duration;
        return left;
    }
    // (no clip: until he is as low as he usually lands)
    const double g = 9.81, vz = sim_->state().vcom.z, disc = vz * vz + 2 * g * (sim_->state().com.z - 0.85);
    return disc > 0 ? std::max(0.0, (vz + std::sqrt(disc)) / g) : 0;
}

bool PassController::setElement(int idx, SkillId next, const Params& overrides) {
    // An element can be replaced until its touchdown (free play: the keys held
    // at each punch pick the element). The pass is cut after it, and ends with
    // the landing. The adaptive autopilot plans each contact for the element
    // after it, so with adaptive=true choose two ahead (idx = current + 2)
    // where possible; choosing later still works but the current contact was
    // not planned for it.
    if (finished_ || next == SkillId::RoundOff || next == SkillId::FrontSalto) return false;
    if (real(idx) == SkillId::RoundOff) return false;   // (the one he goes into out of a front salto)
    const bool free = next == SkillId::Salto;   // (decided in the air)
    if (free) next = idx == cur_ ? takeoffSkill(held_, shift_, sim_->state().t - tContactStart_) : shapeSkill(held_);
    if (idx < cur_ || idx > (int)pass_.size() || idx < 1 || pass_[idx - 1] == SkillId::Landing) return false;
    if (next != SkillId::Landing && std::fmod(skillTwists(variant_[idx - 1]) + 1e-9, 1.0) > 0.25) return false;   // nothing after a half twist
    const bool late = idx == cur_;   // its contact has just begun
    if (late && (next == SkillId::Landing || !canChoose(idx))) return false;
    // (ending the pass is always allowed: a landing facing forward after a
    // half twist ends it wherever it is)
    if (idx == cur_ + 1 && idx < (int)pass_.size() && variant_[idx] != next && next != SkillId::Landing && tooLateToChoose()) return false;
    if (forcedHandspring(idx) && next != SkillId::Landing && next != SkillId::BackHandspring) return false;
    if (fly_.fall != 0) return false;   // (he can't get his feet under him any more)
    pass_.resize(idx + 1);
    variant_.resize(idx + 1);
    free_.resize(idx + 1);
    params_.resize(idx + 1);
    overrides_.resize(idx + 1);
    free_[idx] = free;
    pass_[idx] = baseSkill(next);
    variant_[idx] = next;
    overrides_[idx] = overrides;
    if (idx <= asWhip_) asWhip_ = -1;
    if (likeOutOfWhip(idx, late)) asWhip_ = idx;
    if (next != SkillId::Landing) {
        pass_.push_back(SkillId::Landing);
        variant_.push_back(SkillId::Landing);
        free_.push_back(0);
        params_.emplace_back();
        overrides_.emplace_back();
    }
    // the element before may adapt to its successor ("prev." keys): rebuild it
    // (its own technique is only read from its next phase on)
    // (the current element keeps what the autopilot adapted; only the
    // successor-dependent keys are merged in)
    for (int i = std::max(idx - 1, cur_ + 1); i < (int)pass_.size(); ++i) params_[i] = buildParams(i, overrides_[i]);
    if (late) {
        params_[idx] = buildParams(idx, overrides_[idx]);
        reports_.back().id = next;
        reports_.back().free = free;
        sim_->setOnLandingMat(false);
        downLate_ |= free;
        startContact(sim_->state().t - tContactStart_);
        return true;
    }
    if (idx - 1 == cur_) {
        const Params fresh = buildParams(cur_, overrides_[cur_]);
        // Set right at the touchdown, or with a late choice (the game does,
        // before the player has picked anything): the contact is planned
        // again, as a last salto takes off steeper than one he goes on from.
        if (phase_ == Phase::FeetContact && kin_ && sim_->state().t - kinTs_ < 1.5e-3) {
            bool other = false;
            for (auto& kv : fresh) if (kv.first.rfind("kin.", 0) == 0) { const auto was = params_[cur_].find(kv.first); other |= was == params_[cur_].end() || was->second != kv.second; }
            if (other) { params_[cur_] = fresh; startContact(sim_->state().t - tContactStart_); return true; }
        }
        auto it = tech(std::string(skillName(pass_[cur_])) + "__" + skillName(next));
        if (it)
            for (auto& kv : (*it))
                if (kv.first.rfind("prev.", 0) == 0) params_[cur_][kv.first.substr(5)] = fresh.at(kv.first.substr(5));
    }
    if (fronting_ && idx == 1) {
        downLate_ = front_.settled();   // (he comes down as he was going to, and goes on from there)
        front_.aim(frontGoals());
        return true;
    }
    // already in the last flight of the current element: mat or track below,
    // and the rest of the flight goes to the new element's first pose
    if (idx == cur_ + 1 && phase_ == Phase::Flight) {
        sim_->setOnLandingMat(next == SkillId::Landing);
        if (clipDrivesFeet(idx) && !playing_ && kinAir_ && clipAirPlaying_) {
            // (in the last moment he comes down as he was going to, and goes on
            // from there as after a choice just after the touchdown)
            downLate_ = next != SkillId::Landing && kinAirEnd_ - sim_->state().t < (free ? pd("lateFeet", 0.022) : pd("lateKeep", 0.045));
            if (!downLate_) planFlight(false);
        }
    }
    return true;
}

// What such a salto is after k somersaults in a shape.
static SkillId shapeAs(Shape s, int k) {
    if (s == Shape::Open || (s == Shape::Tight && k == 1)) return SkillId::BackLayout;
    if (s == Shape::Tight) return k == 2 ? SkillId::DoubleLayout : SkillId::TripleLayout;
    return k == 1 ? (s == Shape::Pike ? SkillId::BackPike : SkillId::BackTuck) : k == 2 ? SkillId::DoubleBackTuck : k == 3 ? SkillId::TripleBackTuck : SkillId::QuadBackTuck;
}

// How much further round (rad) than to land after k somersaults he comes down by
// himself, let go at the moment t (short of it: negative). For a single he can
// kill much of the rotation.
double PassController::offBy(int k, double t) const {
    int j = 0;
    while (j < Fly::kTries - 2 && fly_.at[j + 1] < t) ++j;
    const double u = std::clamp((t - fly_.at[j]) / std::max(1e-6, fly_.at[j + 1] - fly_.at[j]), 0.0, 1.0);
    auto off = [&](const double* v) { return (v[j] + (v[j + 1] - v[j]) * u - k) * 2 * kPi; };
    const double by = off(fly_.lands[k]);
    return k > 1 || by > 0 ? by : std::min(0.0, off(fly_.lands[0]));
}

// The shape it counts as: the easiest one he was in for more than a moment. (Two
// keys never come up together: out of a pike he is in a tuck for a moment.)
static Shape countsAs(const SkillReport& r, Shape last) {
    for (Shape s : {Shape::Tuck, Shape::Pike, Shape::Tight}) if (r.held[(int)s] >= 0.15) return s;
    return last;
}

// Short he lands with his feet further in front of him, over he goes on into a
// handspring more upright, so much (rad) by himself; the rest has to come from
// turning faster or slower than he would, and there is a limit to that (rad/s).
// A fall takes him as he comes, too, within these limits.
static constexpr double kShortBy = 0.45, kOverBy = 0.35, kFallShort = 1.4, kFallOver = 0.25;

// What becomes of him, coming down so much too far round (rad, for 1 to `all`
// somersaults) with `left` s to do something about it.
PassController::Outcome PassController::landsAs(int all, double left, double spur, double brake, const std::function<double(int)>& off, const std::function<double(int)>& late, const std::function<bool(int)>& open) {
    Outcome o;
    double least = 1e9;
    for (int k = 1; k <= all; ++k) {
        const double by = off(k);
        const bool over = by > 0 && open(k);
        const double need = std::max(0.0, over ? by - kOverBy : -by - kShortBy) / left, most = over ? brake : spur;
        if (need <= most && need / most + 0.01 * std::fabs(by) < least) { least = need / most + 0.01 * std::fabs(by); o = {k, late(k), by, over ? 1 : -1, false}; }
    }
    if (least < 1e8) return o;
    for (int k = 1; k <= all; ++k) {
        const double by = off(k), much = std::max({0.0, by - kFallOver, -by - kFallShort}) + 0.01 * std::fabs(by);
        if (much < least) { least = much; o = {k, late(k), by, by > 0 ? 1 : -1, true}; }
    }
    return o;
}

// How many somersaults it can be: straight two, unless he is round twice already and
// nearer to the third, otherwise three; and one more when he is up long enough for it.
// (over: how much further round than to land the second, rad)
int PassController::mostRounds(double over) const { return (fly_.shape == Shape::Tight && (fly_.pitch < 4 * kPi || over < kPi) ? 2 : 3) + (highUp() > 0 && (fly_.shape != Shape::Tight || fly_.pitch < 4 * kPi || over < kPi) ? 1 : 0); }

// Out of a shape, with nothing else held: worked out by findKickOut().
PassController::Outcome PassController::outcome(double t, bool forced) const {
    const int all = mostRounds(offBy(2, t));
    Outcome o;
    double least = 1e9;
    auto late = [&](int k) { return k == 1 ? std::max(0.0, t - fly_.best[1]) : t - fly_.best[k]; };   // (early out of a single he just kills less of the rotation)
    // is there time left to open for it (straight he only has to take the arms out)
    const double need = fly_.shape == Shape::Tight ? pd("openLeastTight", 0.14) : pd("openLeast", 0.21);
    auto open = [&](int k) { return k == 1 || fly_.best[k] < kinAirEnd_ - need; };
    if (!forced)
        for (int k = 1; k <= all; ++k)
            // (straight he slows down so little as he opens that a moment more or less hardly shows)
            if (const double l = late(k), by = offBy(k, t); open(k) && ((l >= -window("outEarly", 0.07, 0.11, 0.14) && l <= window("outLate", 0.09, 0.13, 0.16)) || std::fabs(by) < window("outAngle", 0.2, 0.3, 0.35)) && std::fabs(l) < least) { o = {k, l, by, 0, false}; least = std::fabs(l); }
    if (least < 1e8) return o;
    return landsAs(all, std::max(0.05, kinAirEnd_ - t - 0.05), pd("spurMost", 3.0), pd("brakeMost", 5.0), [&](int k) { return offBy(k, t); }, late, open);
}

// Is it high time to open, whatever is held? Later he would come down on his
// back, and it is not enough for one more somersault.
bool PassController::highTime(double t) const {
    const double out = pd("autoOut", 0.18);
    if (kinAirEnd_ - t < out) return true;
    const int all = (fly_.shape == Shape::Tight ? 2 : 3) + (highUp() > 0 ? 1 : 0);
    int k = 0;
    while (k < all && fly_.best[k + 1] < t) ++k;
    if (k == 0 || (offBy(k, t) - kFallOver) / (kinAirEnd_ - t) < pd("brakeMost", 5.0) + 0.5) return false;
    return k == all || (-offBy(k + 1, kinAirEnd_ - out) - kFallShort) / out > pd("spurMost", 3.0);
}

void PassController::hold(Shape s) {
    if (s == held_) return;
    if (fronting_) { front_.hold(held_ = s); return; }
    auto either = [&](Shape a) { return s == a || held_ == a; };
    const double until = either(Shape::Tight) ? kLateUp : either(Shape::Tuck) ? kLateTuck : 0.0;
    held_ = s;
    if (!isFree(cur_)) return;
    if (phase_ == Phase::Flight && kinAir_ && clipAirPlaying_ && flyToClip_) keysChanged();
    else keysOnFloor(until);
}

// The keys have changed while he is on the floor. For the straight double he lets
// himself fall back further, for a tuck his arms come up no higher than his
// shoulders, as long as there is time for it (`until` s after the touchdown); with
// Shift down as well he sets the twist going. (Once he has, he takes off as he is.)
void PassController::keysOnFloor(double until) {
    const double t = sim_->state().t, on = t - tContactStart_;
    if (phase_ != Phase::FeetContact || !kin_ || falling_ || offTurn(t) > 0) return;
    if (on < until) {
        flyAs(shapeSkill(held_, shift_));
        startContact(on);
    }
    else setOff();
}

PassController::Air PassController::air() const {
    if (fronting_) return frontAir();
    Air a;
    if (!isFree(cur_) || phase_ != Phase::Flight || finished_) return a;
    const double t = sim_->state().t, turn = 2 * kPi, left = std::max(0.02, (decided_ && fly_.due > 0 ? fly_.due : kinAirEnd_) - t);
    a.salto = true;
    a.som = (theta_ - thetaTakeoff_) / turn;
    a.twist = std::fabs(psi_ - psiTakeoff_) / turn;
    a.spin = sim_->xstate().w0.y / turn;
    a.left = timeToLanding();
    a.landsAs = real(cur_);
    a.kickOut = 9;
    a.again = left >= pd("shapeLeast", 0.3);
    a.twisting = twist_.on && t < twist_.end() - twist_.out;
    const bool open = !fly_.on || fly_.out;   // in no shape
    // the twists if Shift is let go now, or held from now on
    AirTwist off = twist_, on = twist_;
    const bool together = t - off.last < pd("outTogether", 0.08);
    if (off.held ? !off.ends(t) : !open && off.on && together) {   // (with everything else that is held)
        off.all = !open || together;
        if (!open && off.held) off.with = off.to;
        if (off.held) off.half = tapped(t);
        off.held = false; off.key = true;
        off = planTwist(off, t, left, twistFast(true));
    }
    if (!on.held && left >= pd("twistLeast", 0.2)) { on.held = on.key = true; on = planTwist(on, t, left, twistFast(open || fly_.shape == Shape::Pike)); }
    a.twistTo = off.to / turn;
    a.twistMost = std::max(off.to, on.to) / turn;
    if (fly_.on && !fly_.out) {
        a.shape = fly_.shape;
        const Outcome o = outcome(t);
        a.landsAs = shapeAs(fly_.shape, o.k);
        a.off = o.off / turn;
        a.came = o.came;
        a.falls = o.fall;
        a.kickOut = fly_.best[o.k] - t;
    } else if (fly_.on) {
        a.out = !twist_.held;
        a.came = reports_.back().came; a.falls = fly_.fall != 0;
        if (a.out && fly_.shape != Shape::Open) a.kickOut = -fly_.late;
        if (twist_.held && !twist_.ends(t) && fly_.shape != Shape::Open) {
            const double L = sim_->state().L.y;
            const Outcome o = t - fly_.opened < pd("outTogether", 0.08) ? outcome(t) : outcomeOpen(off, L, off.even ? evenLaw(off, L, {std::min(L, fly_.Lopen), 0.2}) : Law{std::min(L, fly_.Lopen), 0.2});
            a.landsAs = shapeAs(fly_.shape, o.k);
            a.off = o.off / turn;
            a.came = o.came;
            a.falls = o.fall;
        }
    }
    SkillReport r = reports_.back();
    r.id = a.landsAs; r.shape = fly_.shape; r.twist = a.twistTo;
    if (fly_.pitch < turn)   // (how much of it he does in the first somersault)
        r.twistFirst = twistAt(off, t + std::min(left, (turn - fly_.pitch) / std::max(3.0, sim_->xstate().w0.y))) / turn;
    a.name = saltoName(r);
    return a;
}

// ---------------------------------------------------------------------------
// Contact guidance (see PassController::guided)

// all references are run from the nominal round-off entry (the game's
// run-up), so a pass entered a little faster or slower is guided back to it
constexpr double kGuideSpeed = 5.0;

struct PassController::GuideRec {
    std::vector<double> t;
    std::vector<Vec3> v, L;
};

namespace {
std::mutex gGuideMu;
using GuideMap = std::map<std::string, std::pair<std::shared_ptr<PassController::GuideRec>, std::shared_ptr<PassController::GuideRec>>>;
GuideMap gGuidesShared;
thread_local GuideMap tlGuides;   // with technique overrides (tuner trials)
GuideMap& guides(bool own) { return own ? tlGuides : gGuidesShared; }

// how each element is normally reached, for its reference run
std::vector<SkillId> canonTo(SkillId a) {
    switch (a) {
        case SkillId::RoundOff: return {SkillId::RoundOff};
        case SkillId::BackHandspring: return {SkillId::RoundOff, SkillId::BackHandspring};
        case SkillId::Whip: return {SkillId::RoundOff, SkillId::Whip};
        default: return {SkillId::RoundOff, SkillId::BackHandspring, a};
    }
}

bool hasPrevKeys(SkillId a, SkillId b) {
    auto it = tech(std::string(skillName(a)) + "__" + skillName(b));
    if (!it) return false;
    for (auto& kv : (*it)) if (kv.first.rfind("prev.", 0) == 0) return true;
    return false;
}

Vec3 bodyMomentum(const Body& b, const Kinematics& k, Vec3& vcom) {
    double M = 0; Vec3 com{}, v{};
    for (int i = 0; i < kNumSeg; ++i) { const double m = b.segments()[i].mass; M += m; com += k.segCom[i] * m; v += k.segVel[i] * m; }
    com = com / M; v = v / M; vcom = v;
    Vec3 L{};
    for (int i = 0; i < kNumSeg; ++i) {
        const auto& sg = b.segments()[i];
        L += cross(k.segCom[i] - com, k.segVel[i] - v) * sg.mass;
        L += k.R[i] * (sg.inertia * (k.R[i].transpose() * k.segOmega[i]));
    }
    return L;
}

// linear interpolation in a recorded profile
bool sampleRec(const PassController::GuideRec& r, double t, Vec3& v, Vec3& L) {
    if (r.t.empty() || t < 0 || t > r.t.back()) return false;
    auto it = std::upper_bound(r.t.begin(), r.t.end(), t);
    size_t j = std::min<size_t>(it - r.t.begin(), r.t.size() - 1);
    size_t i = j ? j - 1 : 0;
    const double a = r.t[j] > r.t[i] ? (t - r.t[i]) / (r.t[j] - r.t[i]) : 0.0;
    v = r.v[i] * (1 - a) + r.v[j] * a;
    L = r.L[i] * (1 - a) + r.L[j] * a;
    return true;
}
}  // namespace

// round-off of the guide reference runs: the traced motion unless the pass
// being guided uses the old simulated one (roMotion 0 on element 0)
static thread_local double tlRefRoMotion = 1.0;

std::string PassController::guideKey(int idx) const {
    const SkillId c = pass_[idx];
    std::string k = idx > 0 ? std::string(skillName(pass_[idx - 1])) : std::string("start");
    k += "__" + std::string(skillName(c));
    if (idx + 1 < (int)pass_.size() && hasPrevKeys(c, pass_[idx + 1])) k += "|" + std::string(skillName(pass_[idx + 1]));
    return k;
}

struct GuideBuilder {
    // Run the reference pass for element idx of pc's pass and record its
    // contacts (guided itself up to that element, nominal technique).
    static std::pair<std::shared_ptr<PassController::GuideRec>, std::shared_ptr<PassController::GuideRec>>
    build(const PassController& pc, int idx) {
        const SkillId c = pc.pass_[idx];
        std::vector<SkillId> ref;
        if (idx == 0) ref = {c};
        else { ref = canonTo(pc.pass_[idx - 1]); ref.push_back(c); }
        const int rIdx = (int)ref.size() - 1;
        if (idx + 1 < (int)pc.pass_.size() && pc.pass_[idx + 1] != SkillId::Landing) ref.push_back(pc.pass_[idx + 1]);
        Body body;
        Simulator sim(body);
        struct RoSave { double v; ~RoSave() { tlRefRoMotion = v; } } roSave{tlRefRoMotion};
        // (the references stay the ones the techniques were tuned with: old
        // simulated round-off; the traced one enters through clip mode)
        tlRefRoMotion = 0.0;
        PassController r(sim, ref);
        r.adaptive = false;
        r.autopilot = true;
        r.guided = true;
        r.recordIdx_ = rIdx;
        r.recFeet_ = std::make_shared<PassController::GuideRec>();
        r.recHands_ = std::make_shared<PassController::GuideRec>();
        r.reset(kGuideSpeed);
        while (!r.finished() && sim.time() < 8.0 && r.cur_ <= rIdx) r.step(4e-4);
        if (r.cur_ < rIdx) return {nullptr, nullptr};   // never reached the element
        return {r.recFeet_->t.size() > 5 ? r.recFeet_ : nullptr, r.recHands_->t.size() > 5 ? r.recHands_ : nullptr};
    }
};

namespace { std::mutex gClipMu; std::map<int, std::shared_ptr<Clip>> gClips; }

void PassController::setClip(SkillId sk, std::shared_ptr<Clip> c) {
    std::lock_guard<std::mutex> g(gClipMu);
    if (c) gClips[(int)sk] = c; else gClips.erase((int)sk);
}

// transition clip ("<prev>__<skill>"), used before the skill's own one
void PassController::setClip(SkillId prev, SkillId sk, std::shared_ptr<Clip> c) {
    std::lock_guard<std::mutex> g(gClipMu);
    const int key = 1000 + 64 * (int)prev + (int)sk;
    if (c) gClips[key] = c; else gClips.erase(key);
}

// any key: "skill", "prev__skill", "skill__to__next", "prev__skill__to__next"
static int clipKey(const std::string& k) {
    const auto v = k.find("__to__");
    if (v != std::string::npos) {
        const std::string head = k.substr(0, v);
        const int nx = k.substr(v + 6) == "salto" ? 63 : (int)skillFromName(k.substr(v + 6));
        const auto u2 = head.find("__");
        if (u2 != std::string::npos) return 100000 + 4096 * (int)skillFromName(head.substr(0, u2)) + 64 * (int)skillFromName(head.substr(u2 + 2)) + nx;
        return 5000 + 64 * (int)skillFromName(head) + nx;
    }
    const auto u = k.find("__");
    if (u != std::string::npos) return 1000 + 64 * (int)skillFromName(k.substr(0, u)) + (int)skillFromName(k.substr(u + 2));
    return (int)skillFromName(k);
}
void PassController::setClip(const std::string& key, std::shared_ptr<Clip> c) {
    const int k = clipKey(key);
    std::lock_guard<std::mutex> g(gClipMu);
    if (c) gClips[k] = c; else gClips.erase(k);
}

bool PassController::useDefaultClips = true;

namespace {
// clips that end in another pose than the skill's usual one: "<skill>__to__<next>"
// or "<prev>__<skill>__to__<next>"; next "salto" = the block that the big saltos start from
constexpr int kAnySalto = 63;
int toKey(int prev, int sk, int next) { return (prev < 0 ? 5000 : 100000 + 4096 * prev) + 64 * sk + next; }
// built-in clips (clips/*.clip, embedded by tools/clips2inc.py)
struct DefaultClip { const char* key; const char* text; };
const DefaultClip kDefaultClips[] = {
#include "default_clips.inc"
};
std::map<int, std::shared_ptr<Clip>>& defaultClips() {
    static std::map<int, std::shared_ptr<Clip>> m = [] {
        std::map<int, std::shared_ptr<Clip>> r;
        for (const auto& d : kDefaultClips) {
            const std::string k = d.key; const auto u = k.find("__");
            if (k == "trampoline") continue;   // (no skill's: see offBed)
            auto c = Clip::fromText(d.text);
            if (!c) continue;
            if (const auto v = k.find("__to__"); v != std::string::npos) {
                const std::string from = k.substr(0, v), to = k.substr(v + 6);
                const int next = to == "salto" ? kAnySalto : (int)skillFromName(to);
                const auto w = from.find("__");
                if (w == std::string::npos) r[toKey(-1, (int)skillFromName(from), next)] = c;
                else r[toKey((int)skillFromName(from.substr(0, w)), (int)skillFromName(from.substr(w + 2)), next)] = c;
            } else if (u == std::string::npos) r[(int)skillFromName(k)] = c;
            else r[1000 + 64 * (int)skillFromName(k.substr(0, u)) + (int)skillFromName(k.substr(u + 2))] = c;
        }
        return r;
    }();
    return m;
}
}  // namespace

// A salto's clip with the takeoff from a trampoline in place of the one from the track.
static std::shared_ptr<Clip> offBed(const std::shared_ptr<Clip>& c) {
    static const std::shared_ptr<Clip> bed = [] {
        for (const auto& d : kDefaultClips) if (std::string(d.key) == "trampoline") return Clip::fromText(d.text);
        return std::shared_ptr<Clip>();
    }();
    if (!c || !bed || !PassController::useDefaultClips) return c;
    std::lock_guard<std::mutex> g(gClipMu);
    static std::map<std::shared_ptr<Clip>, std::shared_ptr<Clip>> made;
    auto& m = made[c];
    if (!m) {
        m = std::make_shared<Clip>(*c);
        for (auto& ph : m->phases) if (ph.kind == "feet") { ph = bed->phases.front(); break; }
    }
    return m;
}

// How far the pose a clip ends in is from the one another clip starts in (rad^2, joints only).
static double joinGap(const Clip& a, const Clip& b) {
    const Pose &p = a.phases.back().samples.back(), &q = b.phases.front().samples.front();
    double d = 0;
    for (int j = 1; j < kNumSeg; ++j) d += dot(p[j] - q[j], p[j] - q[j]);
    return d;
}

// only a "<prev>__<skill>__to__<next>" or "<skill>__to__<next>" clip
static std::shared_ptr<Clip> clipTo(int prev, SkillId sk, int next) {
    std::lock_guard<std::mutex> g(gClipMu);
    for (auto* m : {&gClips, PassController::useDefaultClips ? &defaultClips() : nullptr}) {
        if (!m) continue;
        if (prev >= 0) { auto it = m->find(toKey(prev, (int)sk, next)); if (it != m->end()) return it->second; }
        auto it = m->find(toKey(-1, (int)sk, next)); if (it != m->end()) return it->second;
    }
    return nullptr;
}

static std::shared_ptr<Clip> clipFor2(int prev, SkillId sk, int next = -1) {
    if (prev >= 0) prev = (int)playedAs((SkillId)prev);
    sk = playedAs(sk);
    std::lock_guard<std::mutex> g(gClipMu);
    for (auto* m : {&gClips, PassController::useDefaultClips ? &defaultClips() : nullptr}) {
        if (!m) continue;
        auto get = [&](int key) { auto it = m->find(key); return it == m->end() ? nullptr : it->second; };
        auto usual = [&](int pr, int s) {
            auto c = pr >= 0 ? get(1000 + 64 * pr + s) : nullptr;
            // (onto the mat out of a handspring: as out of a whip)
            if (!c && s == (int)SkillId::Landing && pr == (int)SkillId::BackHandspring) c = get(1000 + 64 * (int)SkillId::Whip + s);
            if (!c) c = get(s);
            return c || pr < 0 ? c : get(1000 + 64 * (int)SkillId::Whip + s);   // out of anything: as out of a whip
        };
        // lands in the next skill's first pose (e.g. the whip before a double
        // back), unless he comes out of something with its own start
        if (next >= 0) {
            if (auto c = prev >= 0 ? get(toKey(prev, (int)sk, next)) : nullptr) return c;
            if (prev < 0 || !get(1000 + 64 * prev + (int)sk))
                if (auto c = get(toKey(-1, (int)sk, next))) return c;
        }
        // (the tucked double back has the landing traced from the video, the other
        // doubles and the triples reach further and share the straight double's)
        if (sk == SkillId::Landing && prev >= 0 && prev != (int)SkillId::DoubleBackTuck && skillSomersaults((SkillId)prev) >= 2 && !get(1000 + 64 * prev + (int)sk))
            if (auto c = get(1000 + 64 * (int)SkillId::DoubleLayout + (int)sk)) return c;
        auto c = usual(prev, (int)sk);
        // into a salto (or the jump that ends a pass without one): the ending
        // that is nearer to where that clip starts
        auto block = prev >= 0 ? get(toKey(prev, (int)sk, kAnySalto)) : nullptr;
        if (!block) block = get(toKey(-1, (int)sk, kAnySalto));
        if (c && block && next >= 0 && (next != (int)SkillId::Landing || skillSomersaults(sk) == 0))
            if (auto n = usual((int)sk, next); n && joinGap(*block, *n) < joinGap(*c, *n)) return block;
        if (c) return c;
    }
    return nullptr;
}

// The landing after coming down too far short is a fall: feet, hands and knees.
// Turned too far he sits down and rolls onto his back.
std::shared_ptr<Clip> PassController::fallClip() const {
    std::lock_guard<std::mutex> g(gClipMu);
    const int key = 1000 + 64 * (int)(fallOver_ ? SkillId::ExitOver : SkillId::ExitShort) + (int)SkillId::Landing;
    for (auto* m : {&gClips, useDefaultClips ? &defaultClips() : nullptr})
        if (m) if (auto it = m->find(key); it != m->end()) return it->second;
    return nullptr;
}

std::shared_ptr<Clip> PassController::clipOf(int i) const {
    if (falling_ && i == cur_) return fallClip();
    if (exitIdx_ == i && exitKind_ != 0)   // missed exit: the clip that comes down short / over
        if (auto c = clipTo(clipPrev(i), real(i), (int)(exitKind_ < 0 ? SkillId::ExitShort : SkillId::ExitOver))) return c;
    // (the landing on the mat after a missed exit is the usual one: "exit_short__landing" is the fall.
    // While he holds a shape he reckons with a double's: what it is shows when he opens)
    const bool holds = i == cur_ + 1 && fly_.on && !fly_.out;
    const int prev = i == 0 || pass_[i] != SkillId::Landing ? clipPrev(i) : (int)(holds ? shapeAs(fly_.shape, 2) : real(i - 1));
    const auto c = clipFor2(prev, real(i), i + 1 >= (int)variant_.size() ? -1 : i + 1 == asWhip_ ? kAnySalto : (int)real(i + 1));
    return i == cur_ && bed_ >= 0 && isFree(i) ? offBed(c) : c;
}

void PassController::clipEnter(const char* kind, double duration) {
    auto c = clipOf(cur_);
    auto off = [&] {
        if (clipPhase_ >= 0 || legsPrescribed_)
            for (int j : {HipL, KneeL, AnkleL, HipR, KneeR, AnkleR}) sim_->setJointFree(j, true);
        legsPrescribed_ = false;
        clipPhase_ = -1;
    };
    if (!c || recordIdx_ >= 0 || pd("useClip", 1.0) <= 0) { off(); return; }   // guide references are recorded without clips
    int i = clipPhase_ + 1;
    while (i < (int)c->phases.size() && c->phases[i].kind != kind) ++i;
    if (i >= (int)c->phases.size()) { off(); return; }
    clipPhase_ = i;
    tClipPhase_ = sim_->state().t;
    // clipLegs 1: the legs are prescribed by the clip (kinematic, like the
    // rest of the body) instead of chasing it through strength-limited
    // torques; the contact force then comes from the track springs and the
    // guidance. Joint loads are still computed and reported.
    if (pd("clipLegs", 1.0) > 0)
    { for (int j : {HipL, KneeL, AnkleL, HipR, KneeR, AnkleR}) sim_->setJointFree(j, false); legsPrescribed_ = true; }
    clipDur_ = duration > 0 ? duration : c->phases[i].duration;
    tNextClip_ = 0;
}

void PassController::clipFollow(double t) {
    if (clipPhase_ < 0 || t < tNextClip_) return;
    if (clipAirPlaying_) return;   // clip mode scheduled the whole air phase (kinFinish)
    auto c = clipOf(cur_);
    if (!c || clipPhase_ >= (int)c->phases.size()) return;
    // follow a little ahead so the motor program arrives on time
    const double look = pd("clipLook", 0.025);
    const auto& ph = c->phases[clipPhase_];
    const Pose target = ph.at((t - tClipPhase_ + look) / std::max(0.05, clipDur_));
    static const std::vector<int> joints = [] { std::vector<int> j; for (int i = 1; i < kNumSeg; ++i) j.push_back(i); return j; }();
    sim_->motor().moveTo(target, t, look, &joints);
    tNextClip_ = t + 0.004;
    sim_->motor().prune(t - 0.05);
}


// ---- Kinematic contact from a clip -------------------------------------
namespace {
Quat qconj(const Quat& q) { return {q.w, -q.x, -q.y, -q.z}; }
Vec3 qAngVel(const Quat& q0, const Quat& q1, double dt) {   // world angular velocity q0 -> q1
    Quat d = q1 * qconj(q0); if (d.w < 0) d = d * -1.0;
    const double sn = std::sqrt(std::max(0.0, 1 - d.w * d.w));
    if (sn < 1e-12) return {};
    const double ang = 2 * std::atan2(sn, d.w);
    return Vec3{d.x / sn, d.y / sn, d.z / sn} * (ang / dt);
}
double pitchOf(const Kinematics& k) {   // pelvis long axis angle in the x-z plane (rad), as in the clip root
    const Vec3 a = k.R[Pelvis].col(2);
    return std::atan2(a.x, a.z);
}
double pitchOf(const Quat& q) { const Vec3 a = q.toMat().col(2); return std::atan2(a.x, a.z); }
double wrapPi(double a) { while (a > kPi) a -= 2 * kPi; while (a < -kPi) a += 2 * kPi; return a; }
// A direction of the body split into somersault (about the track's cross axis),
// side lean of the long axis, and twist about it (rad).
struct Turned { double som = 0, lean = 0, twist = 0; };
Turned splitTurn(const Quat& q) {
    const Mat3 R = q.toMat();
    const Vec3 a = R.col(2);
    Turned t;
    t.som = std::atan2(a.x, a.z);
    t.lean = -std::asin(std::clamp(a.y, -1.0, 1.0));
    const Mat3 S = (Quat::fromAxisAngle({0, 1, 0}, t.som) * Quat::fromAxisAngle({1, 0, 0}, t.lean)).toMat();
    t.twist = std::atan2(dot(S.col(1), R.col(0)), dot(S.col(0), R.col(0)));
    return t;
}
Quat joinTurn(const Turned& t) {
    return Quat::fromAxisAngle({0, 1, 0}, t.som) * Quat::fromAxisAngle({1, 0, 0}, t.lean) * Quat::fromAxisAngle({0, 0, 1}, t.twist);
}
}  // namespace

// Out of a double he comes down upright for a whip, a tenth of a turn further
// round than to stand or to go into a salto. With no time left to turn that
// far, or where the whip only stands in until something is picked (a weak one),
// he goes into it as out of another whip: that starts about where he is.
bool PassController::likeOutOfWhip(int idx, bool late) const {
    if (variant_[idx] != SkillId::Whip || skillSomersaults(variant_[idx - 1]) < 2) return false;
    const auto punch = overrides_[idx].find("punch");
    if (late || (punch != overrides_[idx].end() && punch->second < 0.5)) return true;
    const auto own = clipFor2((int)variant_[idx - 1], SkillId::Whip);
    if (idx != cur_ + 1 || phase_ != Phase::Flight || !kinAir_ || !own || flyPlan_.q.empty()) return false;
    return std::fabs(wrapPi(pitchOf(own->phases.front().rootQ.front()) - pitchOf(flyPlan_.q.back()))) > pd("lateSpin", 1.5) * (kinAirEnd_ - sim_->state().t);
}

double PassController::landOff(const ClipPhase& ph, double* over) const {
    const Quat first = ph.rootQ.front(), d = sim_->xstate().q * qconj(first);
    double off = 2 * std::acos(std::min(1.0, std::fabs(d.w)));
    const double far = -wrapPi(pitchOf(first) - pitchOf(sim_->xstate().q));   // + further round
    if (over) *over = far;
    // (he can jump out of a more upright stand just as well, up to a whip's)
    if (far > 0 && reboundIn(sim_->body(), ph).on) off = std::max(0.0, off - std::min(far, pd("reboundUp", 0.4)));
    return off;
}

// Is he, coming down, about as the fall after a short landing begins?
bool PassController::canFall() const {
    const auto c = fallClip();
    if (!c) return false;
    const Quat d = sim_->xstate().q * qconj(c->phases.front().rootQ.front());
    return 2 * std::acos(std::min(1.0, std::fabs(d.w))) < (fly_.fall ? 1.4 : pd("fallMost", 0.9));   // (known since the kick-out: whatever is down first)
}

// A landing that needs saving. One foot goes after him, far out to the side as well;
// there he catches himself, wide on both legs and with the arms out, and only when he
// has his balance the other foot comes next to it. (As in the last landings of the 2025
// team final. Until 2026-12-24 he squatted calmly first and then put one foot behind
// the other.) Turned too far he steps at once, too short he goes down first.
PassController::Saving PassController::saving(double t) const {
    Saving a;
    if (landSave_ <= 0) return a;
    auto part = [](double u) { u = std::clamp(u, 0.0, 1.0); return u * u * (3 - 2 * u); };
    const double s = t - kinT0_ - rebound_.down, at = landHands_ ? 0.35 : landStep_ > 0 ? 0.17 - 0.07 * landSave_ : 0.22 - 0.04 * landSave_, T = 0.2;
    const double close = landHands_ ? 1.0 : rebound_.on ? 0.62 : 0.2 + 0.62 * landSlow_, T2 = 0.24;
    a.foot[landFoot_] = part((s - at) / T);
    a.foot[1 - landFoot_] = part((s - close) / T2);
    a.body = 0.5 * part((s - at + 0.02) / (T + 0.1)) + 0.5 * part((s - close + 0.06) / (T2 + 0.06));
    a.arms = landHands_ ? 0.0 : (0.4 + 0.6 * landSave_) * part((s - 0.06) / 0.24) * (1 - part((s - close + 0.16) / 0.4));
    return a;
}

// ... the arms: forward and out when he tips back, out and back when he tips forward
void PassController::balance(double t, Pose& pose) const {
    const double w = saving(t).arms;
    if (w <= 0) return;
    for (int side = 0; side < 2; ++side) {
        const int sh = side ? ShoulderR : ShoulderL, el = side ? ElbowR : ElbowL;
        const Vec3 to{landStep_ > 0 ? 0.95 : 0.35, side == landFoot_ ? 1.05 : 1.4, 0};   // (flat out to the side; lower on the side he steps to)
        pose[sh] += (to - pose[sh]) * w;
        pose[el].x += (0.3 - pose[el].x) * w;
    }
    // (his chest goes on to that side while his hips stop between the feet, his head stays level)
    const double lean = (landFoot_ == 0 ? 0.17 : -0.17) * landSave_ * w;
    pose[Lumbar].y += 0.5 * lean;
    pose[Thoracic].y += 0.5 * lean;
    pose[Neck].y -= 0.6 * lean;
}

// Clearly too short, but not yet a fall: he goes all the way down, his chest between
// his knees and his hands on the mat beside his feet, and gets up from there. (The
// short triple of the 2025 team final, 17.8 s: hands down 0.1 s after the feet and
// off the mat after 0.4 s, the back straight again after 1.4 s.)
namespace {
double partOf(double u) { u = std::clamp(u, 0.0, 1.0); return u * u * (3 - 2 * u); }
constexpr double kHandsOff = 0.46;   // s after the feet
double chestDown(double s) { return partOf(s / 0.17) * (1 - partOf((s - kHandsOff) / 0.85)); }
double handsDown(double s) { return partOf(s / 0.11) * (1 - partOf((s - kHandsOff) / 0.4)); }
}  // namespace

// On his feet he shows it. As he straightens up his arms open out to the sides, level 0.5 s
// after the feet, and go on to a little over his shoulders; when he has it at once, without a
// step, he throws one of them on up, leans away under it, and both come back a little. (The
// last landings of the 2025 team final: 36.3, 81.4 and 141.4 s, 99.7 s for the one arm. Nobody
// lifts them in front of him and over his head, as he did here until 2026-12-24.) Who had his
// hands on the mat has nothing to show: his arms stay down and he looks at the floor.
void PassController::showLanding(double t, Pose& pose) const {
    const double s = kinTau(t) * kinTc_ - (rebound_.on ? rebound_.down0 : 0.0);   // s after the feet, at the pace he stands up with
    const double w = partOf((s - 0.14) / 0.16);
    if (w <= 0) return;
    const double one = landHands_ || landSave_ > 0 ? 0.0 : partOf((s - 0.42) / 0.5), top = one * (1 - partOf((s - 0.85) / 0.55));
    for (int side = 0; side < 2; ++side) {
        const int sh = side ? ShoulderR : ShoulderL, el = side ? ElbowR : ElbowL;
        Vec3 arm{1.05 - 0.5 * partOf((s - 0.2) / 0.5), 0.66 + 0.91 * partOf((s - 0.2) / 0.34) + 0.24 * partOf((s - 0.4) / 0.8), 0};
        double bend = 0.12 + 0.55 * (1 - partOf((s - 0.2) / 0.35)), turn = -1.6;
        arm += side ? Vec3{0, -0.3 * one, 0} : Vec3{-0.45 * one, 0.45 * one + 0.35 * top, 0};   // (the arm on the far side for who watches from beside the track)
        if (landHands_) { arm = {0.2, 0.4, 0}; bend = 0.4; turn = -1.2; }
        pose[sh] += (arm - pose[sh]) * w;
        pose[el].x += (bend - pose[el].x) * w;
        pose[el].z += (turn - pose[el].z) * w;
    }
    pose[Lumbar].y -= 0.09 * one + 0.09 * top;
    pose[Thoracic].y -= 0.11 * one + 0.1 * top;
    pose[Neck].y += 0.1 * one + 0.1 * top;
    if (landHands_) pose[Neck].x += 0.3 * partOf((s - 0.5) / 0.5);
}

double PassController::kinTau(double t) const {
    double s = t - kinT0_;
    if (kinLate_ > 0) {   // longer on the floor than in the clip: slower at first, at the clip's own speed again by the takeoff
        const double u = std::clamp(t - kinTs_, 0.0, kinLate_);
        return kinLate0_ + (kinSlow_ + (1 - kinSlow_) * 0.5 * u / kinLate_) * u / kinTc_;
    }
    if (rebound_.on) {   // the contact and the jump have their own length, landing it takes as long as in the clip
        const Rebound& b = rebound_;
        return (s < b.off ? s * b.off0 / b.off : s < b.down ? b.off0 + (s - b.off) * (b.down0 - b.off0) / (b.down - b.off) : b.down0 + s - b.down) / kinTc_;
    }
    if (landHands_ && id() == SkillId::Landing) {   // he stays down for as long as his hands are on the mat
        auto run = [&](double t0, double T) { const double u = std::clamp((s - t0) / T, 0.0, 1.0); return T * u * u * u * (1 - u / 2) + std::max(0.0, s - t0 - T); };
        s += -0.85 * run(0.1, 0.08) + 0.6 * run(0.38, 0.25);
    }
    if (landSlow_ != 1 && id() == SkillId::Landing) {   // the way down keeps its time, standing up takes longer (or shorter)
        constexpr double t0 = 0.2, T = 0.15;
        const double u = std::clamp((s - t0) / T, 0.0, 1.0);
        s += (1 / landSlow_ - 1) * (T * u * u * u * (1 - u / 2) + std::max(0.0, s - t0 - T));
    }
    return s / kinTc_;
}

// What the body brought along at the touchdown (its pose and joint rates against
// the clip's) on top of the clip's pose, gone after T s without a jump in speed.
static void addFading(Pose& pose, const Pose& off, const Pose& rate, double s, double T) {
    const double u = std::clamp(s / T, 0.0, 1.0);
    if (u >= 1) return;
    const double h00 = (2 * u - 3) * u * u + 1, h10 = ((u - 2) * u + 1) * u * T;
    for (int j = 1; j < kNumSeg; ++j) pose[j] += off[j] * h00 + rate[j] * h10;
}

// With Shift and a shape held his hips begin to come round before his feet leave the
// floor: over the last bit of the contact, or as much of it as there is left.
void PassController::setOff() {
    const double left = kinT0_ + kinTc_ - sim_->state().t, in = pd("offSpinIn", 0.07);
    offIn_ = std::min(in, left);
    offSpin_ = shift_ && (held_ == Shape::Tight || held_ == Shape::Tuck) && left > 0.01 ? pd("offSpin", 13.0) * offIn_ / in : 0.0;
}

// ... how far they have by then (rad)
double PassController::offTurn(double t) const {
    if (offSpin_ <= 0) return 0;
    const double end = kinT0_ + kinTc_, u = std::clamp((t - end) / offIn_ + 1, 0.0, 1.0);
    return offSpin_ * (offIn_ * u * u * u * (1 - 0.5 * u) + std::max(0.0, t - end));
}

// How far an air track gives under his hands, at the part u of the time they are on it (m).
// (The competition track hardly does: none of the clips has it.)
double PassController::handsGive(double u) const {
    if (surface != Surface::AirTrack || u <= 0 || u >= 1) return 0;
    return pd("airHands", 0.04) * (0.5 - 0.5 * std::cos(2 * kPi * u));
}

bool PassController::kinRoot(double t, Vec3& p, Quat& q, bool corr) const {
    // Clip root moved rigidly so its feet at touchdown sit where the actual
    // feet are (kinTm_), then turned about the feet by the touchdown
    // orientation error kinD_, which fades out by takeoff (the takeoff
    // orientation is the clip's, except for what is too much to turn in that
    // time, and where he leaves further over his feet or less: kinEnd_).
    // Hermite terms take the pelvis from its actual touchdown position/velocity
    // and turning speed onto that path (kinDp0_, kinA_, kinDw_) and give the
    // takeoff COM velocity (kinB_).
    const auto& c = kinClip_;
    if (!c || clipPhase_ < 0) return false;
    const auto& ph = c->phases[clipPhase_];
    const double tau = std::clamp(kinTau(t), 0.0, 1.0);
    Vec3 pc; Quat qc;
    ph.rootAt(tau, pc, qc);
    const double Tr = std::max(1e-3, kinTr_), v = std::clamp((t - kinTs_) / Tr, 0.0, 1.0);
    // (what is left of the turn: stopped soonest in a fall, slowest when he lands to stand)
    // Turned too far he takes it along into the roll onto his back, which is where the clip goes as well.
    const bool down = falling_ && !fallOver_, back = falling_ && fallOver_;
    // (What a step saves he is turned too far, or too little, until he has made it.)
    const double save = id() == SkillId::Landing && !falling_ ? (landHands_ ? 0.2 : landSave_) : 0.0;
    const double Tw = back ? pd("backTurn", 0.2) : std::min(Tr, down ? pd("fallTurn", 0.08) : id() == SkillId::Landing ? pd("landTurn", 0.25) : 0.12) + 0.2 * save, vw = std::clamp((t - kinTs_) / Tw, 0.0, 1.0);
    const double r = back ? std::clamp((t - kinTs_) / pd("backRoll", 0.35), 0.0, 1.0) : save > 0 ? std::clamp((t - kinTs_) / (Tr + 0.3 * save), 0.0, 1.0) : v;
    const Vec3 e = kinEnd_ + (qAngVel({}, kinD_, 1.0) - kinEnd_) * ((2 * r - 3) * r * r + 1) + kinDw_ * (((vw - 2) * vw + 1) * vw * Tw);
    const double turn = norm(e);
    const Quat D = turn > 1e-9 ? Quat::fromAxisAngle(e, turn) : Quat{};
    p = back ? pc + kinTm_ : kinF_ + D.toMat() * (pc + kinTm_ - kinF_);
    q = (D * qc).normalized();
    if (corr && (down || back)) {
        // He goes down in one movement, from the place and speed he comes with
        // (kinDp0_, kinA_) to where the clip has him by then, not along with it
        // (on his feet, hands and knees, or on his seat).
        if (v < 1) {
            Vec3 a, b; Quat qe;
            kinRoot(kinTs_ + Tr - 1e-3, a, qe, false);
            kinRoot(kinTs_ + Tr, b, qe, false);
            const double h00 = (2 * v - 3) * v * v + 1;
            p = kinDp0_ * h00 + b * (1 - h00) + (kinA_ * (((v - 2) * v + 1) * v) + (b - a) * (1e3 * (v - 1) * v * v)) * Tr;
        }
        p.z += kinB_.z;   // (his legs hold him up that much, see kinFootIK)
    } else if (corr) {
        const double t2 = v * v, t3 = t2 * v;
        const double h00 = 2 * t3 - 3 * t2 + 1, h11 = t3 - t2;
        const double vz = std::clamp((t - kinTs_) / kinTrZ_, 0.0, 1.0);   // (onto the mat his legs stop him sooner the faster his hips come down)
        p += kinDp0_ * h00 + Vec3{kinA_.x, kinA_.y, 0} * (((v - 2) * v + 1) * v * Tr) + kinB_ * (h11 * Tr);
        p.z += kinA_.z * (((vz - 2) * vz + 1) * vz * kinTrZ_);
        if (firm_ > 0) p.z += firm_ * pd("firmUp", 0.06) * std::pow(std::min(1.0, Tr / kinTc_), 2) * 16 * v * v * (1 - v) * (1 - v);   // (legs that hold don't let him down as far)
        // over his feet at an even speed (see kinEvenPath)
        if (kinEven_) {
            Pose pose = ph.at(tau);
            addFading(pose, kinPose0_, kinRate0_, t - kinTs_, kinFade_);
            firmLegs(pose);
            const Body& body = sim_->body();
            p.x = kinX0_ * h00 + kinX1_ * (1 - h00) + (kinXv0_ * ((v - 2) * v + 1) * v + kinXv1_ * h11) * Tr - (q.toMat() * body.aggregate(body.fk(pose)).com).x;
        }
    }
    if (rebound_.on && corr) p += reboundWay(t) + Vec3{kinX0_, 0, 0};   // (see kinFootIK)
    if (kinHands_ && corr) p.z -= handsGive((t - kinTs_) / (kinT0_ + kinTc_ - kinTs_));
    if (landStep_ != 0) {   // the body goes along with the feet, lower while he stands wide
        const Saving a = saving(t);
        const double leg = 0.826, d = 0.5 * std::hypot(landStep_, landWide_) * (a.foot[landFoot_] - a.foot[1 - landFoot_]);
        p += Vec3{landStep_, landWide_, 0} * a.body;
        p.z -= leg - std::sqrt(leg * leg - d * d);
    }
    if (landHands_ && corr && id() == SkillId::Landing) {   // all the way down, then his hips come up again before his hands and his chest do
        const double s = t - kinT0_, w = chestDown(s);
        p.z -= pd("handsDeep", 0.155) * partOf((s - 0.02) / 0.12) * (1 - partOf((s - 0.17) / 0.32));
        p += landFront_ * (-pd("handsBack", 0.1) * w);   // (they stay behind his feet, so that he doesn't fall on over his hands)
        const double lean = pd("handsLean", 0.45) * w + pd("handsMore", 0.2) * partOf((s - 0.18) / 0.26) * (1 - partOf((s - kHandsOff) / 0.4));
        q = (Quat::fromAxisAngle(cross({0, 0, 1}, landFront_), lean) * q).normalized();
    }
    if ((landDeep_ != 0 || landSoft_ != 0) && corr && id() == SkillId::Landing) {
        // Hard landing: the hips go down further, a little later the chest drops
        // forward and the hips back, so that he stays over his feet (soft: less of it).
        auto bump = [&](double T) { const double w = std::clamp((t - kinT0_) / T, 0.0, 1.0); return w * w * (1 - w) * (1 - w) * (1 - w) / 0.03456; };   // 1 at 0.4 T
        const double lean = pd("landLean", 1.6) * landDeep_ * bump(0.75 * landSlow_);
        p.z -= (landDeep_ - landSoft_) * bump(0.6 * landSlow_);
        p += landFront_ * (-0.17 * lean);
        q = (Quat::fromAxisAngle(cross({0, 0, 1}, landFront_), lean) * q).normalized();
    }
    if (offSpin_ > 0) q = (q * Quat::fromAxisAngle({0, 0, 1}, offTurn(t))).normalized();
    if (fallOver_ && falling_ && corr && turn > 1e-3) {
        // (turned further than the clip he still falls onto the floor, not into it)
        const Body& body = sim_->body();
        const auto k = body.fk(ph.at(tau));
        double up = 0;
        for (int j : {(int)KneeL, (int)KneeR, (int)HipL, (int)HipR, (int)Head}) {
            const Vec3 at = j == Head ? k.o[j] + k.R[j] * body.segments()[j].distal : k.o[j];
            const double in = (pc + qc.toMat() * at).z + kinTm_.z;
            up = std::max(up, std::min(in, j == Head ? 0.02 : 0.07) - (p + q.toMat() * at).z);
        }
        p.z += up;
    }
    return true;
}

Vec3 PassController::kinClipCom(double tau, const Vec3& p, const Quat& q, Vec3* feet) const {
    // whole-body COM (and the mean contact point of the feet, or of the hands
    // in a hand contact) of the clip pose at tau with root (p, q)
    const auto& c = kinClip_;
    const auto& ph = c->phases[clipPhase_];
    Simulator s2 = *sim_;
    s2.extForce = s2.extTorque = s2.guideForce = s2.guideTorque = nullptr;
    static const std::vector<int> joints = [] { std::vector<int> j; for (int i = 1; i < kNumSeg; ++i) j.push_back(i); return j; }();
    s2.motor().setPose(ph.at(tau), Pose{}, s2.time());
    s2.stepKinematic(1e-5, p, {}, q, {});
    const auto k = s2.kinematics();
    if (feet) {
        const auto& cps = s2.body().contacts();
        Vec3 f; int n = 0;
        const bool hands = ph.kind == "hands";
        for (size_t j = 0; j < cps.size(); ++j) if (hands ? isHand(cps[j].seg) : isFoot(cps[j].seg)) { f += k.cp[j]; ++n; }
        *feet = n ? f / double(n) : p;
    }
    return k.com;
}


bool PassController::clipDrivesFeet(int idx) const {
    if (idx <= 0 || idx >= (int)pass_.size() || recordIdx_ >= 0) return false;
    auto c = clipOf(idx);
    if (!c) return false;
    const auto k = params_[idx].find("clipKin");
    if (k != params_[idx].end() && k->second <= 0) return false;
    for (const auto& ph : c->phases) if (ph.kind == "feet") return ph.hasRoot();
    return false;
}

void PassController::legFk(int side, const Vec3& p, const Mat3& R, const Pose& pose, Vec3& ankle, Mat3& foot) const {
    const auto& segs = sim_->body().segments();
    ankle = p; foot = R;
    for (int i : side ? std::array<int, 3>{HipR, KneeR, AnkleR} : std::array<int, 3>{HipL, KneeL, AnkleL}) {
        ankle += foot * segs[i].jointPos;
        foot = foot * Body::jointRotation(i, pose[i]);
    }
}

Vec3 PassController::ballLocal(int side) const {
    for (const auto& cp : sim_->body().contacts())
        if (cp.seg == (side ? FootR : FootL) && cp.name.rfind("ball", 0) == 0) return cp.local;
    return {};
}

bool PassController::clipDrivesHands() const {
    if (cur_ <= 0 || recordIdx_ >= 0 || id() != SkillId::BackHandspring || pd("clipKin", 1.0) <= 0) return false;
    auto c = clipOf(cur_);
    if (c) for (const auto& ph : c->phases) if (ph.kind == "hands") return ph.hasRoot();
    return false;
}

void PassController::armFk(int side, const Vec3& p, const Mat3& R, const Pose& pose, Vec3& wrist, Mat3& hand) const {
    const auto& segs = sim_->body().segments();
    wrist = p; hand = R;
    for (int i : side ? std::array<int, 5>{Lumbar, Thoracic, ShoulderR, ElbowR, WristR} : std::array<int, 5>{Lumbar, Thoracic, ShoulderL, ElbowL, WristL}) {
        wrist += hand * segs[i].jointPos;
        hand = hand * Body::jointRotation(i, pose[i]);
    }
}

Vec3 PassController::palmLocal(int side) const {
    for (const auto& cp : sim_->body().contacts())
        if (cp.seg == (side ? HandR : HandL)) return cp.local;
    return {};
}

namespace {
// Least squares for a limb: Gauss-Newton steps on N joint angles until the
// residual (the first m of M values) is as small as it gets.
template <int N, int M, class Resid>
void solveLimb(double* (&var)[N], int m, Resid&& resid) {
    for (int it = 0; it < 6; ++it) {
        std::array<double, M> r0{}, r1{};
        resid(r0);
        double J[M][N];
        for (int k = 0; k < N; ++k) {
            const double h = 1e-5, save = *var[k];
            *var[k] = save + h;
            resid(r1);
            *var[k] = save;
            for (int i = 0; i < m; ++i) J[i][k] = (r1[i] - r0[i]) / h;
        }
        double A[N][N + 1] = {};   // normal equations
        for (int a = 0; a < N; ++a) {
            for (int b = 0; b < N; ++b) for (int i = 0; i < m; ++i) A[a][b] += J[i][a] * J[i][b];
            for (int i = 0; i < m; ++i) A[a][N] -= J[i][a] * r0[i];
            A[a][a] += 1e-6;
        }
        for (int a = 0; a < N; ++a) {   // Gauss-Jordan
            int piv = a; for (int b = a + 1; b < N; ++b) if (std::fabs(A[b][a]) > std::fabs(A[piv][a])) piv = b;
            for (int cc = 0; cc <= N; ++cc) std::swap(A[a][cc], A[piv][cc]);
            const double d = A[a][a]; if (std::fabs(d) < 1e-14) continue;
            for (int cc = 0; cc <= N; ++cc) A[a][cc] /= d;
            for (int b = 0; b < N; ++b) if (b != a) { const double g = A[b][a]; for (int cc = 0; cc <= N; ++cc) A[b][cc] -= g * A[a][cc]; }
        }
        double step = 0;
        for (int k = 0; k < N; ++k) { const double d = std::clamp(A[k][N], -0.2, 0.2); *var[k] += d; step = std::max(step, std::fabs(d)); }
        if (step < 1e-6) break;
    }
}
}  // namespace

void PassController::kinFootIK(double t, const Vec3& p0, const Quat& q, Pose& pose) {
    // The body's path is corrected against the clip's (kinRoot), so the clip's
    // legs would slide the feet. Hip (3), knee and ankle are solved so that the
    // ball of the foot stays where it was put down and the foot points as in
    // the clip; what differs at touchdown fades out (kinFootFade_). Position
    // and direction leave one solution near the clip's, so the legs move as
    // smoothly as the clip.
    // (Until 2026-12-22 only x and y of the loaded points were held: feet
    // pitched up or down by the same angle fitted equally well, and the legs
    // flicked between the two.)
    const auto& c = kinClip_;
    if (!c || clipPhase_ < 0) return;
    const auto& ph = c->phases[clipPhase_];
    const double tau = std::clamp(kinTau(t), 0.0, 1.0);
    const bool jumped = rebound_.on && t >= kinT0_ + rebound_.down;
    // Off the mat again: his feet come up out of it where they stood, and go
    // over into the clip's bit by bit (which sweeps them back at once).
    const double up = rebound_.on && !jumped ? std::clamp((t - kinT0_ - rebound_.off) / pd("reboundLegs", 0.2), 0.0, 1.0) : 0.0;
    if (up > 0) kinX0_ = 0;
    if (up >= 1) return;
    const double over = up * up * (3 - 2 * up);
    const Pose own = pose;
    const bool down = falling_ && !fallOver_;
    const double dt = t - sim_->state().t;
    double deep = -1e9;
    Vec3 off;
    const double bl = std::clamp((t - kinTs_) / kinFootFade_, 0.0, 1.0), fade = down ? 0 : 1 - bl * bl * (3 - 2 * bl);
    Vec3 pc; Quat qc;
    ph.rootAt(tau, pc, qc);
    const Pose clip = ph.at(tau);
    const Mat3 R0 = q.toMat();
    for (int side = 0; side < 2; ++side) {
        const int hip = side ? HipR : HipL, knee = side ? KneeR : KneeL, ank = side ? AnkleR : AnkleL;
        KinFoot& f = kinFoot_[side];
        // points on the sole that fix the foot: ball, heel and toe, the ball first
        std::vector<std::pair<Vec3, double>> pts;   // local position, weight
        const Vec3 ball = ballLocal(side);
        for (const auto& cp : sim_->body().contacts())
            if (cp.seg == (side ? FootR : FootL)) pts.push_back({cp.local, cp.name.rfind("ball", 0) == 0 ? 1.0 : 0.3});
        Vec3 ac; Mat3 Rc;
        legFk(side, pc, qc.toMat(), clip, ac, Rc);
        const double ang = norm(f.turn);
        Mat3 Rt = ang > 1e-9 ? Quat::fromAxisAngle(f.turn, ang * fade).toMat() * Rc : Rc;
        Vec3 target{f.ball.x, f.ball.y, (ac + Rc * ball).z + f.dz * fade};
        if (landHands_ && id() == SkillId::Landing) {   // down on his hands he is on his toes: the heels come up, and in, so his knees go out beside his chest
            const double s = t - kinT0_, down = partOf((s - 0.05) / 0.13) * (1 - partOf((s - 0.45) / 0.35)), up = pd("handsHeel", 0.6) * down;
            Rt = rotZ((side ? -1 : 1) * pd("handsKnees", 0.3) * down) * Quat::fromAxisAngle(cross({0, 0, 1}, landFront_), up).toMat() * Rt;
            target.z += 0.04 * std::sin(up);
        }
        if (falling_ && fallOver_ && t > kinT0_ + fallLift_) {   // up as he rolls back, and down again where the clip has them
            const double u = std::min(1.0, (t - kinT0_ - fallLift_) / 0.08), w = u * u * (3 - 2 * u);
            target.x += ((ac + Rc * ball).x + kinTm_.x - target.x) * w;
            target.y += ((ac + Rc * ball).y + kinTm_.y - target.y) * w;
        }
        if (jumped) {   // down again: where the clip has them, as much further on as he flew
            target.x = (ac + Rc * ball).x + kinTm_.x + rebound_.far;
            target.y = (ac + Rc * ball).y + kinTm_.y;
        }
        if (up > 0) {
            Vec3 a; Mat3 R;
            legFk(side, p0, R0, pose, a, R);
            const Vec3 at = a + R * ball;
            target.x += (at.x - target.x) * over;
            target.y += (at.y - target.y) * over;
        }
        if (id() != SkillId::Landing || (rebound_.on && !jumped)) {
            // The track gives as much as his legs leave: his knees bend and
            // stretch as in the clip wherever he is over his feet. (At the
            // clip's height the feet would be too far away for his legs now
            // and then, and the knees would snap straight.)
            const auto& segs = sim_->body().segments();
            const Vec3 h = p0 + R0 * segs[hip].jointPos, foot = Rt * ball, leg = target - foot - h;
            const double a = norm(segs[knee].jointPos), b = norm(segs[ank].jointPos);
            const double d = std::sqrt(a * a + b * b + 2 * a * b * std::cos(std::max(0.0, pose[knee].x)));   // hip to ankle
            target.z = h.z - std::sqrt(std::max(0.09, d * d - leg.x * leg.x - leg.y * leg.y)) + foot.z;
            // (only so far: thrown down hard he bends his knees more instead, see kinStart)
            const double deeper = std::max(0.0, std::min(f.ball.z, 0.0) - target.z);   // than at the start
            if (landDeep_ < 0) landDeep_ = std::min(side ? landDeep_ : -1e-9, target.z);
            else target.z += landDeep_ * deeper * deeper;
        }
        if (landStep_ != 0) {
            const double w = saving(t).foot[side];
            target.x += landStep_ * w;
            target.y += landWide_ * w;
            target.z += (0.06 + 0.12 * std::hypot(landStep_, landWide_)) * 4 * w * (1 - w);
        }
        auto lowest = [&](const Vec3& a, const Mat3& R) {
            double low = 1e9;
            for (const auto& pt : pts) low = std::min(low, (a + R * pt.first).z);
            return low;
        };
        // In a fall the legs go their own way at first and take hold bit by
        // bit once the foot is down (f.dz: since when): it gives, along the
        // floor as well, instead of folding the knee under him at once.
        double hold = 1, floor = 0;
        if (down) {
            if (f.dz < 0) {
                Vec3 a; Mat3 R;
                legFk(side, p0, R0, pose, a, R);
                if (lowest(a, R) < 0 || t >= kinTs_ + kinFade_) { f.dz = t; f.ball = a + R * ball; }
            }
            const double on = f.dz < 0 ? 0 : t - f.dz, u = std::min(1.0, on / pd("fallHold", 0.08)), s = std::min(1.0, on / 0.025), w = std::clamp((on - 0.025) / 0.12, 0.0, 1.0);
            hold = u * u * (3 - 2 * u);
            floor = -pd("fallGive", 0.06) * (2 - s) * s * (1 - w * w * (3 - 2 * w));   // (the mat gives, and comes up again)
            target = {f.ball.x, f.ball.y, target.z + floor};
        }
        double* var[5] = {&pose[hip].x, &pose[hip].y, &pose[hip].z, &pose[knee].x, &pose[ank].x};
        double ref[5];
        for (int k = 0; k < 5; ++k) { ref[k] = *var[k]; *var[k] += f.corr[k]; }
        constexpr int kMaxRes = 3 * 4 + 8;
        const int np = std::min<int>(4, (int)pts.size()), m = 3 * np + (down ? 8 : 6);
        auto resid = [&](std::array<double, kMaxRes>& r) {
            Vec3 a; Mat3 Rf;
            legFk(side, p0, R0, pose, a, Rf);
            for (int i = 0; i < np; ++i) {
                const Vec3 d = (a + Rf * pts[i].first - target - Rt * (pts[i].first - ball)) * (pts[i].second * hold);
                r[3 * i] = d.x; r[3 * i + 1] = d.y; r[3 * i + 2] = d.z;
            }
            // light pull toward the clip (m per rad); more on the thigh's turn, which hardly
            // moves the foot of a leg that is nearly straight and would run away there
            for (int k = 0; k < 5; ++k) r[3 * np + k] = ((k == 2 ? 0.012 : 0.004) + 0.046 * (1 - hold)) * (*var[k] - ref[k]);
            // out of reach: before the knee is quite straight the heel comes up instead
            const double nearly = std::max(0.0, 0.25 - pose[knee].x);
            r[3 * np + 5] = 0.4 * hold * (1 - over) * nearly * nearly;
            if (down) {   // neither the foot nor the knee into the floor
                const auto& segs = sim_->body().segments();
                const double kneeZ = (p0 + R0 * (segs[hip].jointPos + Body::jointRotation(hip, pose[hip]) * segs[knee].jointPos)).z;
                r[3 * np + 6] = std::max(0.0, floor - lowest(a, Rf));
                r[3 * np + 7] = std::max(0.0, 0.04 - kneeZ);
            }
        };
        solveLimb<5, kMaxRes>(var, m, resid);
        pose[knee].x = std::max(pose[knee].x, 0.0);   // a knee doesn't bend forward
        if (down) {
            // his legs give way no faster than joints can go, and hold him up for that long
            const double fast[5] = {18, 10, 10, pd("kneeGive", 26.0), pd("ankleGive", 14.0)};
            const int joint[5] = {hip, hip, hip, knee, ank}, axis[5] = {0, 1, 2, 0, 0};
            for (int k = 0; k < 5; ++k) {
                const double was = kinPrevOk_ ? kinPrevPose_[joint[k]][axis[k]] : sim_->jointAngle(joint[k], axis[k]), most = fast[k] * dt;
                *var[k] = std::clamp(*var[k], was - most, was + most);
            }
        }
        for (int k = 0; k < 5; ++k) f.corr[k] = *var[k] - ref[k];
        if (down && f.dz >= 0) {   // (the place he holds goes along with the foot, less and less)
            Vec3 a; Mat3 Rf;
            legFk(side, p0, R0, pose, a, Rf);
            deep = std::max(deep, floor - lowest(a, Rf) - 0.003);
            // (along the track: to the side they went past each other, the left leg where the right one belongs)
            const Vec3 at = a + Rf * ball, d{at.x - f.ball.x, 0, 0};
            const double most = pd("fallSlip", 4.0) * (1 - hold) * dt, n = norm(d);
            f.ball += n > most ? d * (most / n) : d;
            const Vec3 c = ac + Rc * ball + kinTm_;
            off += Vec3{f.ball.x - c.x, f.ball.y - c.y, 0} * hold;
        }
        if (std::getenv("TUMBLE_KIN_DEBUG3") && !inRollout_ && !kinDry_) {
            Vec3 a; Mat3 Rf;
            legFk(side, p0, R0, pose, a, Rf);
            std::fprintf(stderr, "    ik t=%.4f side %d ball off by %.4f m, at %.4f (put down at %.4f), corr hip %.2f %.2f %.2f knee %.2f ank %.2f\n", t, side, norm(a + Rf * ball - target), target.z, f.ball.z,
                         f.corr[0], f.corr[1], f.corr[2], f.corr[3], f.corr[4]);
        }
    }
    if (up > 0) {   // (the rest of him goes ahead of the feet, so that his weight flies on evenly)
        const Body& body = sim_->body();
        kinX0_ = (R0 * (body.aggregate(body.fk(own)).com - body.aggregate(body.fk(pose)).com)).x;
    }
    if (down) {
        // Where they can't fold as fast as he comes down they hold him up (kinB_.z,
        // see kinRoot; kinB_.y its speed): they catch him softly, not at once.
        const double need = std::max(deep, -kinB_.z), T = need > 0 ? pd("fallCatch", 0.009) : pd("fallLet", 0.03);
        kinB_.y += (need / (T * T) - 2 * kinB_.y / T) * dt;
        kinB_.z = std::max(0.0, kinB_.z + kinB_.y * dt);
        kinTm_ += off * (0.5 * (1 - std::exp(-dt / 0.05)));   // (the clip goes on from where his feet have come to rest)
    }
}

void PassController::kinHandIK(double t, const Vec3& p0, const Quat& q, Pose& pose) {
    // The arms of a handspring's hand contact, as kinFootIK does the legs: the
    // palm stays where it was put down, at the clip's height (it rolls down
    // from the fingertips and up again), the hand pointing as in the clip.
    // Shoulder (3), elbow, forearm turn and wrist (2) are solved for it.
    const auto& c = kinClip_;
    if (!c || clipPhase_ < 0) return;
    const auto& ph = c->phases[clipPhase_];
    const double tau = std::clamp((t - kinT0_) / kinTc_, 0.0, 1.0);
    const double bl = std::clamp((t - kinTs_) / 0.04, 0.0, 1.0), fade = 1 - bl * bl * (3 - 2 * bl);
    Vec3 pc; Quat qc;
    ph.rootAt(tau, pc, qc);
    const Pose clip = ph.at(tau);
    const Mat3 R0 = q.toMat();
    for (int side = 0; side < 2; ++side) {
        const int sh = side ? ShoulderR : ShoulderL, el = side ? ElbowR : ElbowL, wr = side ? WristR : WristL;
        KinFoot& f = kinFoot_[side];
        const Vec3 palm = palmLocal(side);
        // points that fix the hand: palm, wrist, fingertip and one beside the palm
        const std::pair<Vec3, double> pts[4] = {{palm, 1.0}, {{0, 0, 0}, 0.3}, {sim_->body().segments()[wr].distal, 0.3}, {palm + Vec3{0, 0.05, 0}, 0.3}};
        Vec3 wc; Mat3 Rc;
        armFk(side, pc, qc.toMat(), clip, wc, Rc);
        const double ang = norm(f.turn);
        const Mat3 Rt = ang > 1e-9 ? Quat::fromAxisAngle(f.turn, ang * fade).toMat() * Rc : Rc;
        Vec3 target{f.ball.x, f.ball.y, (wc + Rc * palm).z + f.dz * fade - handsGive((t - kinTs_) / (kinT0_ + kinTc_ - kinTs_))};
        {   // near the end of its reach the palm gives way by millimetres, so the elbow doesn't snap straight
            const auto& segs = sim_->body().segments();
            Vec3 s0 = p0; Mat3 Rs = R0;
            for (int i : {int(Lumbar), int(Thoracic)}) { s0 += Rs * segs[i].jointPos; Rs = Rs * Body::jointRotation(i, pose[i]); }
            s0 += Rs * segs[sh].jointPos;
            const double a = norm(segs[el].jointPos), b = norm(segs[wr].jointPos), m = 0.004;
            const double most = std::sqrt(a * a + b * b + 2 * a * b * std::cos(0.04)) - m;
            const Vec3 arm = target - Rt * palm - s0;
            const double d = norm(arm);
            if (d > most) target += arm * ((most + m * (1 - std::exp(-(d - most) / m)) - d) / d * (1 - fade));
        }
        double* var[7] = {&pose[sh].x, &pose[sh].y, &pose[sh].z, &pose[el].x, &pose[el].z, &pose[wr].x, &pose[wr].y};
        double ref[7];
        for (int k = 0; k < 7; ++k) { ref[k] = *var[k]; *var[k] += f.corr[k]; }
        constexpr int kRes = 3 * 4 + 7;
        auto resid = [&](std::array<double, kRes>& r) {
            Vec3 w; Mat3 Rh;
            armFk(side, p0, R0, pose, w, Rh);
            for (int i = 0; i < 4; ++i) {
                const Vec3 d = (w + Rh * pts[i].first - target - Rt * (pts[i].first - palm)) * pts[i].second;
                r[3 * i] = d.x; r[3 * i + 1] = d.y; r[3 * i + 2] = d.z;
            }
            for (int k = 0; k < 7; ++k) r[12 + k] = 0.004 * (*var[k] - ref[k]);   // light pull toward the clip (m per rad)
        };
        solveLimb<7, kRes>(var, kRes, resid);
        pose[el].x = std::max(pose[el].x, 0.0);   // an elbow doesn't bend backward
        for (int k = 0; k < 7; ++k) f.corr[k] = *var[k] - ref[k];
        if (std::getenv("TUMBLE_KIN_DEBUG3") && !inRollout_ && !kinDry_) {
            Vec3 w; Mat3 Rh;
            armFk(side, p0, R0, pose, w, Rh);
            std::fprintf(stderr, "    ik t=%.4f side %d palm off by %.4f m, corr shoulder %.2f %.2f %.2f elbow %.2f forearm %.2f wrist %.2f %.2f\n", t, side,
                         norm(w + Rh * palm - target), f.corr[0], f.corr[1], f.corr[2], f.corr[3], f.corr[4], f.corr[5], f.corr[6]);
        }
    }
}

// In a fall the hands go down wherever the floor is: a palm that would be
// under it is lifted onto it by shoulder and elbow.
void PassController::armsOffFloor(const Vec3& p0, const Quat& q, Pose& pose, double dt) const {
    // (his arms give way no faster than joints can go, his hands sink into the
    // mat for that long)
    const bool down = !fallOver_;
    const double most = pd("armsGive", 22.0) * dt, on = std::clamp((sim_->state().t + dt - kinTs_ - 0.05) / kinTr_, 0.0, 1.0);
    const double least = down ? 0.04 - pd("palmGive", 0.07) * (1 - on * on * (3 - 2 * on)) : 0.04;
    const Mat3 R0 = q.toMat();
    for (int side = 0; side < 2; ++side) {
        const int sh = side ? ShoulderR : ShoulderL, el = side ? ElbowR : ElbowL, wr = side ? WristR : WristL;
        const Vec3 palm = palmLocal(side);
        Vec3 w; Mat3 Rh;
        armFk(side, p0, R0, pose, w, Rh);
        const double low = std::min(w.z, (w + Rh * palm).z);
        if (low < least) {
            const Vec3 to = w + Vec3{0, 0, least - low};
            double* var[2] = {&pose[sh].x, &pose[el].x};
            const double ref[2] = {*var[0], *var[1]};
            solveLimb<2, 5>(var, 5, [&](std::array<double, 5>& r) {
                Vec3 w2; Mat3 R2;
                armFk(side, p0, R0, pose, w2, R2);
                const Vec3 d = w2 - to;
                r[0] = 0.3 * d.x; r[1] = 0.3 * d.y; r[2] = d.z;
                for (int k = 0; k < 2; ++k) r[3 + k] = 0.01 * (*var[k] - ref[k]);
            });
            pose[el].x = std::max(pose[el].x, 0.0);
        }
        // (and his fingers bend back on it; under his weight in the handspring's clip the wrist goes to 96 degrees)
        armFk(side, p0, R0, pose, w, Rh);
        const Vec3 hand = Rh * sim_->body().segments()[wr].distal;
        const double tip = w.z + hand.z, lift = 0.5 * (std::sqrt(tip * tip + 4e-4) - tip);
        pose[wr].x = std::max(pose[wr].x - lift / norm(hand), std::min(pose[wr].x, -pd("wristMost", 1.6)));
        for (int j : {sh, el, wr}) {
            const double was = kinPrevOk_ ? kinPrevPose_[j].x : sim_->jointAngle(j, 0);
            pose[j].x = std::clamp(pose[j].x, was - most, was + most);
        }
    }
}

// His chest and his arms while he is down on his hands to save a short landing (chestDown).
void PassController::onHands(double t, const Vec3& p0, const Quat& q, Pose& pose) {
    const double s = t - kinT0_, chest = chestDown(s), w = handsDown(s);
    pose[Lumbar].x += pd("handsLumbar", 0.45) * chest;
    pose[Thoracic].x += pd("handsThoracic", 0.3) * chest;
    pose[Neck].x -= pd("handsNeck", 0.3) * chest;
    if (w <= 0) return;
    const Mat3 R0 = q.toMat();
    for (int side = 0; side < 2; ++side) {
        const int js[3] = {side ? ShoulderR : ShoulderL, side ? ElbowR : ElbowL, side ? WristR : WristL};
        if (s <= kHandsOff) {
            const double above = std::max(0.0, 1 - s / 0.13);
            const Vec3 on = landPalm_[side] + Vec3{0, 0, pd("handsAbove", 0.3) * above * above};   // (they come down onto their place, they don't slide into it)
            // on the fingers and the front of the palm, the fingers forward and a little outward
            const Vec3 aside = normalized(Vec3{0, landPalm_[side].y - landPalm_[1 - side].y, 0}), z = normalized(landFront_ * -0.8 - aside * 0.45 + Vec3{0, 0, pd("handsSteep", 0.7)}), y = normalized(cross(z, Vec3{0, 0, -1})), x = cross(y, z), palm = palmLocal(side);
            Mat3 Rt;
            for (int r = 0; r < 3; ++r) { Rt(r, 0) = r == 0 ? x.x : r == 1 ? x.y : x.z; Rt(r, 1) = r == 0 ? y.x : r == 1 ? y.y : y.z; Rt(r, 2) = r == 0 ? z.x : r == 1 ? z.y : z.z; }
            const std::pair<Vec3, double> pts[4] = {{palm, 1.0}, {{0, 0, 0}, 0.3}, {sim_->body().segments()[js[2]].distal, 0.2}, {palm + Vec3{0, 0.05, 0}, 0.2}};
            Pose arm = pose;
            arm[js[0]] = {1.0, 0.95, -0.8}; arm[js[1]] = {1.3, 0, -1.5}; arm[js[2]] = {-1.1, 0, 0};   // (the elbows out)
            double* var[7] = {&arm[js[0]].x, &arm[js[0]].y, &arm[js[0]].z, &arm[js[1]].x, &arm[js[1]].z, &arm[js[2]].x, &arm[js[2]].y};
            double ref[7];
            for (int k = 0; k < 7; ++k) ref[k] = *var[k];
            const double free = std::max(0.0, 1 - s / 0.13), keep = 0.01 + 0.5 * free * free;   // (out of reach still he goes toward the pose he will have there)
            solveLimb<7, 19>(var, 19, [&](std::array<double, 19>& r) {
                Vec3 a; Mat3 Rh;
                armFk(side, p0, R0, arm, a, Rh);
                for (int i = 0; i < 4; ++i) {
                    const Vec3 d = (a + Rh * pts[i].first - on - Rt * (pts[i].first - palm)) * pts[i].second;
                    r[3 * i] = d.x; r[3 * i + 1] = d.y; r[3 * i + 2] = d.z;
                }
                for (int k = 0; k < 7; ++k) r[12 + k] = keep * (*var[k] - ref[k]);
            });
            arm[js[1]].x = std::max(arm[js[1]].x, 0.0);
            for (int k = 0; k < 3; ++k) landArm_[side][k] = arm[js[k]];
            if (std::getenv("TUMBLE_KIN_DEBUG3") && !inRollout_ && !kinDry_) {
                Vec3 a; Mat3 Rh;
                armFk(side, p0, R0, arm, a, Rh);
                const Vec3 d = a + Rh * palm - on;
                std::fprintf(stderr, "    hands t=%.4f side %d w %.2f palm off by (%.3f %.3f %.3f) shoulder %.2f %.2f %.2f elbow %.2f %.2f wrist %.2f %.2f\n", s, side, w, d.x, d.y, d.z, *var[0], *var[1], *var[2], *var[3], *var[4], *var[5], *var[6]);
            }
        }
        for (int k = 0; k < 3; ++k) pose[js[k]] += (landArm_[side][k] - pose[js[k]]) * w;
        if (s > kHandsOff) pose[js[0]].y += pd("handsPast", 0.4) * 4 * w * (1 - w);   // (out past his knee on the way up)
    }
}

namespace {
constexpr double kG = 9.81;
// How fast a joint goes when he is in a hurry (rad/s, over the whole way; half
// as much again in the middle of it)
double jointPace(int j) {
    switch (j) {
        case Lumbar: return 5.5;
        case Thoracic: return 6.0;
        case Neck: return 8.0;
        case WristL: case WristR: return 10.0;
        case HipL: case HipR: return 10.7;
        case ElbowL: case ElbowR: return 12.0;
        default: return 14.0;
    }
}
// whole-body COM of a clip's sample, in the clip's coordinates
Vec3 sampleCom(const Body& body, const ClipPhase& ph, size_t i) {
    return ph.rootP[i] + ph.rootQ[i].toMat() * body.aggregate(body.fk(ph.samples[i])).com;
}
// How far the body can go over the feet in a contact of T s without being
// pulled along or held back: his speed goes from v0 to v1 and never past them.
std::pair<double, double> wayOver(double v0, double v1, double T) {
    const double a = std::min(v0, v1), b = std::max(v0, v1);
    return {T * (2 * a + b) / 3, T * (a + 2 * b) / 3};
}
// middle of the balls of the feet in a pose
Vec3 feetOf(const Body& body, const Pose& pose, const Vec3& p, const Quat& q) {
    const auto f = body.fk(pose);
    Vec3 s; int n = 0;
    for (const auto& cp : body.contacts()) if (isFoot(cp.seg) && cp.name.rfind("ball", 0) == 0) { s += f.o[cp.seg] + f.R[cp.seg] * cp.local; ++n; }
    return p + q.toMat() * (s / double(std::max(1, n)));
}
// height of the COM over the lowest point of the feet
double comAbove(const Body& body, const Pose& pose, const Quat& q, bool (*of)(int) = isFoot) {
    const auto f = body.fk(pose);
    const Vec3 c0 = body.aggregate(f).com;
    const Mat3 R = q.toMat();
    double low = 1e9;
    for (const auto& cp : body.contacts()) if (of(cp.seg)) low = std::min(low, (R * (f.o[cp.seg] + f.R[cp.seg] * cp.local - c0)).z);
    return -low;
}
// speed of the COM along the track in a clip's air phase
double airVx(const Body& body, const ClipPhase& air) {
    return (sampleCom(body, air, air.samples.size() - 1).x - sampleCom(body, air, 0).x) / air.duration;
}
// what a back handspring keeps of its speed along the track over the hands
double overHands(const Body& body, const Clip& c) {
    for (size_t i = 1; i + 1 < c.phases.size(); ++i)
        if (c.phases[i].kind == "hands" && c.phases[i - 1].hasRoot() && c.phases[i + 1].hasRoot())
            return airVx(body, c.phases[i + 1]) / airVx(body, c.phases[i - 1]);
    return 1;
}
// vertical speed that takes the COM from height z0 to the height it has at the
// end of a clip's air phase, in that phase's own time
double airVz(const Body& body, const ClipPhase& air, double z0) {
    return (sampleCom(body, air, air.samples.size() - 1).z - z0) / air.duration + 0.5 * 9.81 * air.duration;
}
// How deep the track gives is what his legs leave (kinFootIK). Thrown down hard,
// as when he comes down short out of a double, that would be 0.2 m and more; the
// part of it beyond `some` that is too much (it ends near `most`) goes into his
// knees instead, as far as knees and hips can bend and stretch again in that
// time: `pace` times their speed at ease. Returned is by how much less it gives,
// per square of how much deeper it is than `from` at the start (1/m).
struct LegAt { double t, deep, knee, hip; };   // (deeper than at the start, m; joint angles)
double lessDeep(const Body& body, const std::vector<LegAt>& legs, double from, double some, double most, double pace) {
    double deep = 0;
    for (const auto& l : legs) deep = std::max(deep, l.deep);
    const double over = from + deep - some, more = most - some;
    if (over <= 0 || deep < 1e-3) return 0;
    const double a = norm(body.segments()[KneeL].jointPos), b = norm(body.segments()[AnkleL].jointPos);
    auto fastest = [&](double less) {   // of knee and hip, against that pace
        double top = 0, knee0 = 0, hip0 = 0;
        for (size_t i = 0; i < legs.size(); ++i) {
            const auto& l = legs[i];
            const double c = std::sqrt(a * a + b * b + 2 * a * b * std::cos(l.knee)) - less * l.deep * l.deep;   // hip to ankle
            const double knee = std::acos(std::clamp((c * c - a * a - b * b) / (2 * a * b), -1.0, 1.0));
            const double hip = l.hip + std::atan2(b * std::sin(knee), a + b * std::cos(knee)) - std::atan2(b * std::sin(l.knee), a + b * std::cos(l.knee));
            const double T = i > 0 ? pace * (l.t - legs[i - 1].t) : 1.0;
            if (i > 0) top = std::max({top, std::fabs(knee - knee0) / (T * jointPace(KneeL)), std::fabs(hip - hip0) / (T * jointPace(HipL))});
            knee0 = knee; hip0 = hip;
        }
        return top;
    };
    double less = std::min((over - more * (1 - std::exp(-over / more))) / (deep * deep), 0.5 / deep);
    const double limit = std::max(1.0, fastest(0));
    while (less > 0.05 && fastest(less) > limit) less *= 0.9;
    return less > 0.05 ? less : 0;
}
}  // namespace

// Which part of a landing's clip is a jump, if there is one: from the last
// sample with the feet on the floor to the first with them down again.
PassController::Rebound PassController::reboundIn(const Body& body, const ClipPhase& ph) {
    Rebound b;
    if (!ph.hasRoot()) return b;
    const size_t m = ph.samples.size() - 1;
    size_t first = 0, last = 0;
    for (size_t i = 1; i < m; ++i)
        if (feetOf(body, ph.samples[i], ph.rootP[i], ph.rootQ[i]).z > 0.01) { if (!first) first = i; last = i; }
    if (last < first + 10) return b;   // (feet that are only lifted a little)
    b.on = true;
    b.off0 = ph.duration * double(first - 1) / m;
    b.down0 = ph.duration * double(last + 1) / m;
    const Vec3 way = sampleCom(body, ph, last + 1) - sampleCom(body, ph, first - 1);
    const double T = b.down0 - b.off0;
    b.v0 = {way.x / T, 0, way.z / T + 0.5 * kG * T};
    return b;
}

// Thrown up faster or slower than in the clip he flies longer or shorter and
// lands further on or less far; what is left of that speed goes as he lands.
Vec3 PassController::reboundWay(double t) const {
    const Rebound& b = rebound_;
    const double T = b.down - b.off, T0 = b.down0 - b.off0, s = t - kinT0_ - b.off;
    if (s <= 0) return {};
    auto fly = [](const Vec3& v, double u) { return v * u + Vec3{0, 0, -0.5 * kG * u * u}; };
    if (s < T) return fly(b.v, s) - fly(b.v0, s * T0 / T);
    const Vec3 fast = b.v - b.v0 + Vec3{0, 0, -kG * (T - T0)};
    const double Tl = 0.25, u = std::min(1.0, (s - T) / Tl);
    return fly(b.v, T) - fly(b.v0, T0) + fast * (((u - 2) * u + 1) * u * Tl);
}

// The clips of some skills go over the feet in a rush (they were made one by
// one, each with a landing of its own), and the terms in kinRoot that take him
// from where he is to where the clip takes off add to that or go against it.
// So the COM goes along the track evenly, from the place and speed it has at
// the start of that path to those at its end, and the pelvis follows from it.
void PassController::kinEvenPath() {
    kinEven_ = false;
    if (kinHands_ || id() == SkillId::Landing) return;
    const double t0 = kinTs_, t1 = kinT0_ + kinTc_, h = 1e-3;
    // (of the body as he comes in: an arm that is not where the clip has it, as
    // when he chose late, takes the COM along on its way there)
    auto x = [&](double t) {
        Vec3 p; Quat q;
        kinRoot(t, p, q);
        Pose pose = kinClip_->phases[clipPhase_].at(std::clamp(kinTau(t), 0.0, 1.0));
        addFading(pose, kinPose0_, kinRate0_, t - kinTs_, kinFade_);
        firmLegs(pose);
        const Body& body = sim_->body();
        return p.x + (q.toMat() * body.aggregate(body.fk(pose)).com).x;
    };
    kinX0_ = x(t0);
    kinX1_ = x(t1);
    kinXv0_ = (x(t0 + h) - kinX0_) / h;
    kinXv1_ = (kinX1_ - x(t1 - h)) / h;
    kinEven_ = true;
}

// From as high as a trampoline throws him he doesn't go down in his knees on the
// next track: on film they hardly bend at all, and the track gives instead.
void PassController::firmLegs(Pose& pose) const {
    if (firm_ <= 0) return;
    const double more = pd("firmKnee", 0.16);   // rad
    const auto stay = [&](int j, double from) {
        const double over = pose[j].x - from;
        if (over > 0) pose[j].x -= firm_ * (over - more * (1 - std::exp(-over / more)));
    };
    stay(KneeL, firmFrom_[0]); stay(KneeR, firmFrom_[0]);
    stay(ElbowL, firmFrom_[1]); stay(ElbowR, firmFrom_[1]);   // (the arms swing up long as well)
}

void PassController::kinStart(double since) {
    // since: how long he is on the floor already (a contact that goes on into
    // another element than it began with)
    auto c = clipOf(cur_);
    if (!c || clipPhase_ < 0 || !c->phases[clipPhase_].hasRoot()) return;
    const auto& ph = c->phases[clipPhase_];
    const auto& x = sim_->xstate();
    kin_ = true;
    clearGuide();
    sim_->extForce = nullptr;
    kinClip_ = c;
    kinTc_ = std::max(0.05, ph.duration);
    kinTs_ = x.t;
    const bool mat = id() == SkillId::Landing;
    const bool late = (since > 2e-3 || downLate_) && !mat && ph.kind == "feet";
    // (its first frame has the feet deep in the track then: such a salto takes off
    // from the floor all the same, not from as much above it)
    const bool onFloor = late && isFree(cur_);
    kinLate_ = kinLate0_ = 0;
    kinSlow_ = 1;
    offSpin_ = 0;
    double lean = 0;
    double offFar = 0, offClip = 0, offBeat = 0;   // (at the takeoff: from the feet to the COM (m), and how far that leans over them in the clip and with the timing he has (rad))
    if (!mat && ph.kind == "feet") {
        // How long he stays on the floor, and how far over his feet he leaves
        // it. The clip's contact is right when he comes in as in the clip.
        // Slower, or not standing as there, he would be pulled over his feet
        // or stop dead on them; so he takes the time his own speed needs, and
        // where that is not enough he leaves from where it has taken him,
        // leaning further back or forward.
        const Body& body = sim_->body();
        const Vec3 com = sim_->state().com;
        const auto k = sim_->kinematics();
        Vec3 sole, ball; int ns = 0, nb = 0;
        for (const auto& cp : body.contacts()) {
            if (!isFoot(cp.seg)) continue;
            const Vec3 at = k.origin[cp.seg] + k.R[cp.seg] * cp.local;
            sole += at; ++ns;
            if (cp.name.rfind("ball", 0) == 0) { ball += at; ++nb; }
        }
        sole = sole / double(std::max(1, ns));
        ball = ball / double(std::max(1, nb));
        const size_t m = ph.samples.size() - 1;
        const Pose end = ph.at(1);
        if (late) {   // he goes on from where the clip is as far over the feet
            size_t i = 0;
            while (i < m && sampleCom(body, ph, i).x - feetOf(body, ph.samples[i], ph.rootP[i], ph.rootQ[i]).x < com.x - ball.x) ++i;
            // (for a salto decided in the air as far as he has been on the floor by
            // now: Space on the beat is the takeoff it is a moment earlier. Not back
            // to the deepest point: he would stop rising and be thrown up from there)
            kinLate0_ = isFree(cur_) ? std::min({double(i) / m, pd("spaceFrom", 0.8), since / kinTc_}) : std::min(double(i) / m, pd("lateFrom", 0.4));
        }
        else kinLate0_ = beginsAt(cur_);
        double clip = kinTc_ * (1 - kinLate0_);   // what is left of the clip's contact
        double left = clip;
        if (late)
            // Picked at the last moment or just after the touchdown he came
            // down for something else: he stays long enough for hips, knees
            // and arms to get to the takeoff at a gymnast's speed.
            for (int j : {HipL, HipR, KneeL, KneeR, ShoulderL, ShoulderR}) left = std::max(left, std::fabs(end[j].x - sim_->jointAngle(j, 0)) / (1.2 * jointPace(j)));
        Vec3 p0, p1, f0; Quat q0, q1;
        ph.rootAt(kinLate0_, p0, q0);
        ph.rootAt(1, p1, q1);
        kinClipCom(kinLate0_, p0, q0, &f0);
        const double over = isFree(cur_) ? takeoffAt(beatOff(cur_)).over : 0.0;
        const Vec3 off0 = p1 + q1.toMat() * body.aggregate(body.fk(end)).com - f0;   // the takeoff, from where the feet are put down
        const double v0 = sim_->state().vcom.x, v1 = guideEndOk_ ? guideEndV_.x : v0, way = off0.x + over - (com.x - sole.x);
        const auto one = wayOver(v0, v1, 1.0);   // per second
        // (and long enough that he is not thrown up faster than he leaves the floor)
        if (guideEndOk_ && guideEndV_.z > 1) {
            double up = off0.z;
            if (late && isFree(cur_)) {   // (already past his feet he leaves leaning, so less high)
                const double x = std::max(off0.x, com.x - sole.x + 0.5 * (v0 + v1) * left);
                up = std::sqrt(std::max(0.25 * up * up, off0.x * off0.x + up * up - x * x));
            }
            left = std::max(left, (up - (com.z - sole.z)) / (pd("riseMost", 0.85) * guideEndV_.z));
        }
        if (surface == Surface::AirTrack && onFloor && left > 1.9 * clip) {   // (there he can press so late that the clip has less of its contact left than he needs: he goes back in it)
            kinLate0_ = std::max(0.0, 1 - left / (1.9 * kinTc_));
            clip = kinTc_ * (1 - kinLate0_);
        }
        if (surface == Surface::AirTrack) left = std::max(left, pd("airStay", 1.2) * clip);   // (it never throws him off as quickly)
        const bool leaning = !late && kinLate0_ > 0;
        if (leaning) left = std::min(1.9 * clip, std::max(left, on("overStay", 0.095, 0.135)));   // (he falls from high up: that takes time to stop)
        // (in a salto decided in the air that is all in all: a key that comes late costs no time)
        const double longest = std::min(std::max(left, on("feetMost", 0.12, 0.15) + (late ? pd("lateMore", 0.01) - (isFree(cur_) ? since : 0.0) : 0.0)), 1.9 * clip);
        left = std::clamp(way / std::max(0.5, one.second), std::min(left, longest), longest);
        double more = way < one.first * left ? one.first * left - way : way > one.second * left ? one.second * left - way : 0.0;
        // (at most about as far as into a whip)
        more = over + std::clamp(more, -pd("lateBack", 0.35), std::clamp((leaning ? pd("overLeave", 0.8) : pd("leaveOver", 0.54)) - off0.x, 0.05, 0.75));
        const double r = std::hypot(off0.x, onFloor ? off0.z + f0.z : off0.z);
        lean = std::asin(std::clamp((off0.x + more) / r, -0.9, 0.9)) - std::asin(off0.x / r);
        offFar = r;
        offClip = std::asin(off0.x / r);
        offBeat = std::asin(std::clamp((off0.x + over) / r, -0.9, 0.9));
        if (late || kinLate0_ > 0 || left > clip * 1.01) {
            kinLate_ = left;
            kinSlow_ = 2 * clip / left - 1;
        }
    }
    const double tau0 = kinLate0_;
    kinT0_ = kinLate_ > 0 ? x.t + kinLate_ - kinTc_ : x.t;
    const bool down = falling_ && !fallOver_, back = falling_ && fallOver_;   // (down on feet, hands and knees, or on his seat and back)
    kinTr_ = back ? pd("fallSeat", 0.16) : falling_ ? 0.2 : mat ? 0.35 : kinLate_ > 0 ? kinLate_ : kinTc_;
    fallLift_ = 1e9;
    if (back)   // his feet come off the floor again when the clip's do
        for (size_t i = ph.samples.size(); i-- > 0;) {
            Vec3 a; Mat3 R;
            legFk(0, ph.rootP[i], ph.rootQ[i].toMat(), ph.samples[i], a, R);
            if ((a + R * ballLocal(0)).z > 0.06) fallLift_ = ph.duration * i / (ph.samples.size() - 1);
        }
    if (down) {
        // As long as it takes to stop his hips on the way without throwing them
        // up again: from high up longer, the faster he comes the shorter.
        Vec3 pe; Quat qe;
        ph.rootAt(0.12 / kinTc_, pe, qe);
        kinTr_ = std::clamp(3 * (x.p0.z - pe.z) / std::max(1.0, -x.v0.z), pd("fallMin", 0.11), pd("fallLong", 0.16));
    }
    landStep_ = landDeep_ = landSoft_ = landSave_ = landWide_ = 0;
    landHands_ = false;
    landSlow_ = 1;
    firmV_ = std::max(since > 2e-3 ? firmV_ : 0.0, -sim_->state().vcom.z);   // (chosen anew on the floor: as fast as he came down)
    firm_ = onCourse_ && bed_ < 0 && !mat && !falling_ && ph.kind == "feet" && id() != SkillId::BackHandspring ? std::clamp((firmV_ - pd("firmVz", 5.0)) / 1.2, 0.0, 1.0) : 0.0;
    firmFrom_[0] = std::max({0.2, sim_->jointAngle(KneeL, 0), sim_->jointAngle(KneeR, 0)});
    firmFrom_[1] = std::max({0.2, sim_->jointAngle(ElbowL, 0), sim_->jointAngle(ElbowR, 0)});
    rebound_ = {};
    if (mat && !falling_) rebound_ = reboundIn(sim_->body(), ph);
    if (rebound_.on) {
        kinX0_ = 0;
        // The faster he comes in the higher and further he jumps, less high and
        // further out of a whip that went wrong. He is on the floor as long as
        // it takes him to get over his feet and up.
        Rebound& b = rebound_;
        const Body& body = sim_->body();
        const Vec3 com = sim_->state().com;
        Vec3 at; int balls = 0;   // where the balls of his feet are
        const auto now = sim_->kinematics();
        for (const auto& cp : body.contacts()) if (isFoot(cp.seg) && cp.name.rfind("ball", 0) == 0) { at += now.origin[cp.seg] + now.R[cp.seg] * cp.local; ++balls; }
        at = at / double(std::max(1, balls));
        const double vx = sim_->state().vcom.x, more = vx - pd("reboundIn", 5.9);
        const auto punch = params_[cur_ - 1].find("punch");
        const double off = landOff(ph), stick = pd("landStick", 0.12);
        if (off > stick || (punch != params_[cur_ - 1].end() && punch->second < 0.5)) {   // ... with a step on the way he travels
            landSave_ = 0.3 + 0.4 * std::clamp((off - stick) / (pd("landMost", 0.35) - stick), 0.0, 1.0);
            landStep_ = 0.18 + 0.17 * std::clamp((off - stick) / (pd("landMost", 0.35) - stick), 0.0, 1.0);
            b.v = {0.2, 0, -0.3};
        }
        b.v = {std::clamp(b.v.x + b.v0.x + 0.25 * more, 1.0, 2.2), 0, std::clamp(b.v.z + b.v0.z + 0.3 * more, 2.2, 3.5)};
        const double z0 = sampleCom(body, ph, 0).z;
        const double m = double(ph.samples.size() - 1) / ph.duration;
        const size_t i = size_t(std::lround(b.off0 * m)), k = size_t(std::lround(b.down0 * m));
        const Vec3 up = sampleCom(body, ph, i), on = feetOf(body, ph.samples[i], ph.rootP[i], ph.rootQ[i]);
        b.off = std::clamp(std::max((up.x - on.x - (com.x - at.x)) / (0.5 * (vx + b.v.x)), (up.z - z0) / (pd("riseMost", 0.85) * b.v.z)), 0.13, 0.20);
        const double T0 = b.down0 - b.off0, T = (b.v.z + std::sqrt(b.v.z * b.v.z + 2 * kG * (up.z - sampleCom(body, ph, k).z))) / kG;
        b.down = b.off + T;
        b.far = b.v.x * T - b.v0.x * T0;
        kinTr_ = b.off;
    } else if (mat && !falling_) {
        // The harder he comes down, the deeper the crouch and the longer he takes to get up
        const double hard = -sim_->state().vcom.z - pd("landVz", 5.0);
        landDeep_ = std::clamp(pd("landDeep", 0.07) * hard, -0.07, 0.14);
        landSlow_ = std::clamp(1 + pd("landSlow", 0.2) * hard, 0.8, 1.4);
        if (const int on = onCourse_ ? pieceAt(sim_->state().com.x) : -1; on >= 0 && course_.pieces[on].kind == PieceKind::Mat) {
            // the soft mat takes the fall (matGives): his legs hardly have to, on film they stay nearly straight
            landSoft_ = pd("landSoft", 0.10);
            landDeep_ = std::min(landDeep_, 0.0);
            landSlow_ = std::min(landSlow_, 1.0);
        }
        landFront_ = x.q.toMat().col(0); landFront_.z = 0;
        landFront_ = normalized(landFront_);
    }
    kinHands_ = ph.kind == "hands";
    // actual feet (hands): mean of their contact points
    {
        const auto k = sim_->kinematics();
        const auto& cps = sim_->body().contacts();
        Vec3 f; int n = 0;
        for (size_t j = 0; j < cps.size(); ++j) if (kinHands_ ? isHand(cps[j].seg) : isFoot(cps[j].seg)) { f += k.cp[j]; ++n; }
        kinF_ = f / double(std::max(1, n));
    }
    kinPrevOk_ = false;
    Vec3 pc0, pc1, fc0; Quat qc0, qc1;
    ph.rootAt(tau0, pc0, qc0);
    ph.rootAt(1, pc1, qc1);
    kinClipCom(tau0, pc0, qc0, &fc0);
    kinTm_ = kinF_ - fc0;
    if (kinHands_ || mat || onFloor) kinTm_.z = 0;   // the palms still come down onto the floor (he ends up standing on it): heights are the clip's
    {   // where the feet (hands) are put down, against the clip's first frame
        const auto k = sim_->kinematics();
        for (int side = 0; side < 2; ++side) {
            const int ft = kinHands_ ? (side ? HandR : HandL) : (side ? FootR : FootL);
            const Vec3 on = kinHands_ ? palmLocal(side) : ballLocal(side);
            Vec3 ac; Mat3 Rc;
            if (kinHands_) armFk(side, pc0, qc0.toMat(), ph.at(tau0), ac, Rc); else legFk(side, pc0, qc0.toMat(), ph.at(tau0), ac, Rc);
            KinFoot& f = kinFoot_[side];
            f = KinFoot{};
            f.ball = k.origin[ft] + k.R[ft] * on;
            f.dz = f.ball.z - (ac + Rc * on).z;
            f.turn = angVelFromRotations(Rc, k.R[ft], 1.0);
            if (down) f.dz = -1;   // (not down yet, see kinFootIK)
        }
    }
    if (isFree(cur_) && !mat && ph.kind == "feet") setOff();
    auto turned = [&](const Quat& q, double at) { return offSpin_ > 0 ? (q * Quat::fromAxisAngle({0, 0, 1}, offTurn(at))).normalized() : q; };   // (as in kinRoot)
    qc0 = turned(qc0, x.t);
    kinD_ = x.q * qconj(qc0);
    if (kinD_.w < 0) kinD_ = kinD_ * -1.0;
    {   // what he can turn back by the takeoff (rad/s); the rest he takes along into the flight
        const double err = 2 * std::acos(std::min(1.0, kinD_.w)), can = (down ? 6.0 : pd("kinTurnBack", 3.0)) * kinTr_;
        const Vec3 e = qAngVel({}, kinD_, 1.0);
        kinEnd_ = e * (err > can && !rebound_.on && !back ? 1 - can / err : 0);   // (he jumps straight up)
        if (lean != 0 || late) {
            // (also as far as he turns anyway with the spin he brings along)
            const size_t m = ph.rootQ.size() - 1;
            const auto on = wayOver(x.w0.y, qAngVel(ph.rootQ[m - 1], ph.rootQ[m], kinTc_ / m).y, kinTr_);
            const double turn = wrapPi(pitchOf(qc1) - pitchOf(x.q));
            kinEnd_.y = std::clamp(lean, std::min(e.y - can, on.first - turn), std::max(e.y + can, on.second - turn));
        }
        Vec3 pn; Quat qn;
        ph.rootAt(kinTau(x.t + 1e-3), pn, qn);
        kinDw_ = x.w0 - kinD_.toMat() * qAngVel(qc0, turned(qn, x.t + 1e-3), 1e-3);
    }
    kinA_ = kinB_ = kinDp0_ = {};
    kinEven_ = false;
    Vec3 pb, pb2; Quat qb;
    kinRoot(x.t, pb, qb, false);
    kinDp0_ = x.p0 - pb;
    const double h = 1e-3;
    kinRoot(x.t + h, pb2, qb, false);
    kinA_ = x.v0 - (pb2 - pb) / h;
    kinTrZ_ = std::max(1e-3, kinTr_);
    if (mat && !falling_ && !rebound_.on && kinA_.z < 0) kinTrZ_ = std::min(kinTrZ_, std::max(pd("landQuick", 0.1), 6.75 * pd("landSink", 0.04) / -kinA_.z));   // (the most of that term is 4/27 of speed times time)
    if (down || back) {
        // His speed along the track takes him on, over the feet or with them:
        // they slide as far as it is too much for the clip's place. (On his seat
        // he comes down further behind them, the legs less bent.)
        kinDp0_ = x.p0;
        kinA_ = x.v0;
        kinRoot(x.t + kinTr_, pb, qb, false);
        kinRoot(x.t + kinTr_ + h, pb2, qb, false);
        kinTm_.x += std::clamp(0.5 * kinTr_ * (sim_->state().vcom.x + (pb2.x - pb.x) / h) - (pb.x - x.p0.x), -pd("fallBack", 0.1), back ? pd("backSlide", 0.3) : pd("fallSlide", 0.2));
    }
    // takeoff target: the end state the guided contact aims at (reference
    // contact + speed/timing rule, see installGuide)
    const double ds = 1.0 / std::max<size_t>(8, ph.rootP.size() - 1);
    Vec3 pe, pe2; Quat qe, qe2;
    kinRoot(kinT0_ + kinTc_ * (1 - ds), pe, qe, false);
    kinRoot(kinT0_ + kinTc_, pe2, qe2, false);
    const Vec3 vcEnd = (kinClipCom(1, pe2, qe2) - kinClipCom(1 - ds, pe, qe)) / (ds * kinTc_);
    double vx = guideEndOk_ ? guideEndV_.x : vcEnd.x, vz = guideEndOk_ ? guideEndV_.z : vcEnd.z;
    // A handspring flies low and flat, so its two flights keep the clip's time
    // and he leaves the floor at the vertical speed that takes (for the height
    // he really has at takeoff, see the dry runs below).
    const ClipPhase* air = clipPhase_ + 1 < (int)c->phases.size() && c->phases[clipPhase_ + 1].kind == "air" && c->phases[clipPhase_ + 1].hasRoot() ? &c->phases[clipPhase_ + 1] : nullptr;
    const bool handspring = id() == SkillId::BackHandspring && air;
    if (handspring) vz = airVz(sim_->body(), *air, kinClipCom(1, pe2, qe2).z);
    // Off the hands he keeps the part of his speed that the clip keeps (traced:
    // 0.91 into a whip, 0.74 when the feet go far in front of him to block for
    // a salto).
    if (kinHands_ && air) {
        handsKeep_ = overHands(sim_->body(), *c);
        vx = sim_->state().vcom.x * handsKeep_;
    }
    // Out of a double, or late, he has gone further over his feet by the time he
    // leaves the floor and is lower there. He has pushed as hard as ever: what
    // he lacks in height he has in speed.
    if (isFree(cur_) && offFar > 0) {
        const double low = offFar * (std::cos(offBeat) - std::cos(offClip + kinEnd_.y));
        vz = std::sqrt(vz * vz + 2 * kG * std::max(0.0, low));
    }
    kinVt_ = {vx, 0, vz};
    kinB_ = kinVt_ - vcEnd;
    kinB_.y = 0;
    if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
        std::fprintf(stderr, "kinStart %s (%s) t=%.3f ok=%d end=(%.2f %.2f) clip COM end=(%.2f %.2f) dp0=(%.3f %.3f) A=(%.2f %.2f) tilt err=%.1f deg tc=%.3f\n", skillName(id()), c->skill.c_str(), x.t,
                     (int)guideEndOk_, vx, vz, vcEnd.x, vcEnd.z, kinDp0_.x, kinDp0_.z, kinA_.x, kinA_.z,
                     deg(2 * std::acos(std::min(1.0, kinD_.w))), kinTc_);
    // joints start from the actual touchdown pose and speed; what differs from
    // the clip there fades out (kinStep)
    {
        const Pose c0 = ph.at(tau0), c1 = ph.at(kinTau(x.t + 1e-3));
        for (int j = 1; j < kNumSeg; ++j)
            for (int cc = 0; cc < 3; ++cc) {
                kinPose0_[j][cc] = sim_->jointAngle(j, cc) - c0[j][cc];
                double rate = sim_->jointRate(j, cc);
                if (down) rate = std::clamp(rate, -0.8 * jointPace(j), 0.8 * jointPace(j));   // (the floor stops what the flight threw his legs at it with)
                kinRate0_[j][cc] = rate - (c1[j][cc] - c0[j][cc]) / 1e-3;
            }
        // (over the whole contact after a late choice; else in 0.06 s, or as
        // much longer as the joints need for it)
        const double rest = rebound_.on ? rebound_.off : kinT0_ + kinTc_ - x.t;
        double need = 0;
        for (int j = 1; j < kNumSeg; ++j) need = std::max(need, norm(kinPose0_[j]) / (pd("fadeJoint", 0.75) * jointPace(j)));
        kinFade_ = down ? kinTr_ : late ? kinLate_ : std::clamp(need, pd("kinBlend", 0.06), std::max(pd("kinBlend", 0.06), rest));
        kinFootFade_ = (mat && !rebound_.on) || ph.kind != "feet" ? 0.04 : 0.8 * rest;
    }
    if (mat) {   // he stays: the clip ends standing still
        kinB_ = kinVt_ = {};
        auto wide = [&] {   // the step goes to the side as well: with the one foot or the other, as it comes
            landFoot_ = int(std::llround(std::fabs(x.p0.x) * 1000)) & 1;
            landWide_ = std::copysign(0.10 + 0.22 * landSave_, kinFoot_[landFoot_].ball.y - kinFoot_[1 - landFoot_].ball.y);
        };
        if (rebound_.on) {
            if (landStep_ != 0) wide();
            kinB_ = rebound_.v - rebound_.v0 * (rebound_.off0 / rebound_.off);
            if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
                std::fprintf(stderr, "   onto the mat out of a whip: %.1f deg off, on the floor %.3f s, leaves it with (%.2f %.2f), down again after %.3f s, step %.2f m\n", deg(landOff(ph)), rebound_.off, rebound_.v.x, rebound_.v.z, rebound_.down, landStep_);
            return;
        }
        // Rotation that is missing (or too much) at the touchdown: a little he
        // absorbs, more he saves with a step, forward when he came up short.
        const double shrt = -wrapPi(pitchOf(x.q) - pitchOf(qc0)), off = 2 * std::acos(std::min(1.0, kinD_.w));
        const double most = pd("landMost", 0.35), stick = pd("landStick", 0.12);
        if (off > stick && !falling_) {
            landSave_ = std::clamp((off - stick) / (most - stick), 0.05, 1.0);
            landStep_ = (shrt >= 0 ? -1.0 : 1.0) * (0.15 + 0.4 * landSave_);
            wide();
            landHands_ = shrt > pd("handsFrom", 0.28) && landFront_.x < -0.5;   // (forward is where he falls short: not after a half twist)
            if (landHands_) {
                landDeep_ = 0;
                landStep_ = -0.3;
                landWide_ *= pd("handsStepWide", 0.1);
                const Vec3 mid = (kinFoot_[0].ball + kinFoot_[1].ball) * 0.5;
                for (int side = 0; side < 2; ++side)
                    landPalm_[side] = {mid.x + pd("handsFront", 0.28) * landFront_.x, mid.y + std::copysign(pd("handsWide", 0.35), kinFoot_[side].ball.y - kinFoot_[1 - side].ball.y), 0.02};
            }
        }
        if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
            std::fprintf(stderr, "   landing: %.1f deg short, %.1f deg off in all, step %.2f m, comes down at %.2f m/s: %.3f m deeper, stands up in %.2f x the time, turning on at (%.2f %.2f %.2f)\n", deg(shrt), deg(off), landStep_,
                         -sim_->state().vcom.z, landDeep_, landSlow_, kinDw_.x, kinDw_.y, kinDw_.z);
        return;
    }
    // The foot IK changes the legs' motion, so the takeoff COM velocity is
    // not quite the clip's: play the contact on a copy and correct kinB_.
    kinEvenPath();
    // (The first of these runs also shows how deep the track would give under
    // him, landDeep_ < 0 so long, see lessDeep.)
    const double from = std::max({0.0, -kinFoot_[0].ball.z, -kinFoot_[1].ball.z});
    std::vector<LegAt> legs;
    landDeep_ = -1e-9;
    for (int it = 0; it < 2; ++it) {
        const auto feet0 = kinFoot_; const Pose pp = kinPrevPose_; const bool po = kinPrevOk_;
        Simulator s2 = *sim_;
        s2.extForce = s2.extTorque = s2.guideForce = s2.guideTorque = nullptr;
        Simulator* save = sim_;
        sim_ = &s2; kinDry_ = true;
        // (in steps of 2 ms, so that the picture doesn't wait for it: the speed he
        // leaves with is that of the last few, which are the contact's own)
        const double dt = 4e-4, end = kinT0_ + kinTc_ - 1e-9;
        while (s2.state().t < end) {
            kinStep(s2.state().t < end - 8 * dt ? 5 * dt : dt);
            if (it == 0) legs.push_back({s2.state().t, std::max(0.0, -landDeep_ - from), s2.jointAngle(KneeL, 0), s2.jointAngle(HipL, 0)});
        }
        const Vec3 ve = s2.state().vcom;
        if (handspring) kinVt_.z = airVz(s2.body(), *air, s2.state().com.z);
        sim_ = save; kinDry_ = false; kin_ = true;
        kinFoot_ = feet0; kinPrevPose_ = pp; kinPrevOk_ = po;
        if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
            std::fprintf(stderr, "   dry run %d: takeoff COM v (%.2f %.2f) target (%.2f %.2f)\n", it, ve.x, ve.z, kinVt_.x, kinVt_.z);
        kinB_.x += kinVt_.x - ve.x;
        kinB_.z += kinVt_.z - ve.z;
        kinEvenPath();
        if (it == 0) landDeep_ = lessDeep(sim_->body(), legs, from, on("sinkSome", 0.14, 0.08) + firm_ * pd("firmSink", 0.10), on("sinkMost", 0.155, 0.12) + firm_ * pd("firmSink", 0.10), on("sinkPace", 1.5, 1.8));
    }
}

void PassController::kinStep(double dt) {
    const double t = sim_->state().t + dt;
    const auto& c = kinClip_;
    if (!c || clipPhase_ < 0) { kin_ = false; sim_->step(dt); return; }
    const auto& ph = c->phases[clipPhase_];
    const double tau = kinTau(t);
    // joints: the clip, plus what the body brought along at touchdown (angles
    // and speeds against the clip's), faded out over kinBlend s without a
    // jump in speed; legs corrected so the feet stay put
    Pose qa = ph.at(tau);
    {
        const double T = kinFade_, u = std::clamp((t - kinTs_) / T, 0.0, 1.0);
        if (u < 1) {
            if (falling_ && !fallOver_) {
                // (in a fall straight from the one pose to the other: the clip's
                // own knees fold at once, as fast as no knee does)
                const double e = 1e-3, h00 = (2 * u - 3) * u * u + 1, h10 = ((u - 2) * u + 1) * u * T, h11 = (u - 1) * u * u * T;
                const Pose a = ph.at(kinTau(kinTs_)), a2 = ph.at(kinTau(kinTs_ + e)), b = ph.at(kinTau(kinTs_ + T)), b2 = ph.at(kinTau(kinTs_ + T - e));
                for (int j = 1; j < kNumSeg; ++j) qa[j] = a[j] * h00 + b[j] * (1 - h00) + (a2[j] - a[j]) * (h10 / e) + (b[j] - b2[j]) * (h11 / e);
            }
            addFading(qa, kinPose0_, kinRate0_, t - kinTs_, T);
        }
        firmLegs(qa);
    }
    Vec3 p1, p2, pa; Quat q1, q2, qa2;
    kinRoot(t, p1, q1);
    const double tb = std::min(t + 1e-3, kinT0_ + kinTc_), ta = id() == SkillId::Landing && tau > 1 ? tb : tb - 1e-3;
    kinRoot(ta, pa, qa2);
    kinRoot(tb, p2, q2);
    bool own = (falling_ && !fallOver_) || (rebound_.on && t > kinT0_ + rebound_.off);   // (his way hangs on his legs as well)
    if (kinHands_) kinHandIK(t, p1, q1, qa);
    else if (pd("kinFootIK", 1.0) > 0) {
        const Pose clip = qa;
        kinFootIK(t, p1, q1, qa);
        if (id() == SkillId::Landing && !falling_ && !rebound_.on) {
            // (Short and hard he goes down as far as his knees let him, not
            // through the mat with them.)
            auto knees = [&] { const auto k = sim_->body().fk(qa); const Mat3 R = q1.toMat(); return p1.z + std::min((R * k.o[KneeL]).z, (R * k.o[KneeR]).z); };
            const double z = knees(), d = z - 0.05, stay = z + std::max(0.0, 0.5 * (std::sqrt(d * d + 0.0016) - d) - 0.002);
            for (int it = 0; it < 5 && z < 0.25; ++it) {
                const double more = stay - knees();
                if (more < 1e-4) break;
                p1.z += more; own = true;
                qa = clip;
                kinFootIK(t, p1, q1, qa);
            }
        }
    }
    if (falling_) armsOffFloor(p1, q1, qa, dt);
    else if (id() == SkillId::Landing) {
        showLanding(t, qa);
        if (landHands_) onHands(t, p1, q1, qa);
        else if (landSave_ > 0) balance(t, qa);
    }
    // (The last step of a contact goes past its end: he moves only for a part of
    // it, so his joints go on as fast as before. As much slower as that part was
    // short they left the COM up to 1 m/s off the takeoff speed, which was made
    // up for on the way there and then jumped at the takeoff.)
    const bool cut = kinPrevOk_ && id() != SkillId::Landing && t > kinT0_ + kinTc_ + 1e-9;
    Pose v;
    if (kinPrevOk_) for (int j = 1; j < kNumSeg; ++j) for (int c2 = 0; c2 < 3; ++c2) v[j][c2] = cut ? sim_->jointRate(j, c2) : (qa[j][c2] - kinPrevPose_[j][c2]) / dt;
    kinPrevPose_ = qa; kinPrevOk_ = true;
    sim_->motor().setPose(qa, v, t);
    sim_->stepKinematic(dt, p1, own ? (p1 - sim_->xstate().p0) / dt : (p2 - pa) / 1e-3, q1, qAngVel(qa2, q2, 1e-3));
    tNextClip_ = t + 1.0;   // the per-tick follow is not used in kinematic contact
    if (std::getenv("TUMBLE_KIN_TRACE") && !inRollout_ && (std::fmod(tau * 16, 1.0) < dt / kinTc_ * 16 || tau > 0.98))
        std::fprintf(stderr, "    %s dt %.5f v0 (%.2f %.2f) tau %.4f vcom (%.2f %.2f) p0 (%.3f %.3f)\n", kinDry_ ? "dry " : "real", dt, sim_->xstate().v0.x, sim_->xstate().v0.z, tau, sim_->state().vcom.x, sim_->state().vcom.z, sim_->xstate().p0.x, sim_->xstate().p0.z);
    if (kinDry_) return;
    if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_) {   // foot slip: how far the balls of the feet leave their place
        const auto k = sim_->kinematics();
        const auto& cps = sim_->body().contacts();
        static double tl = -1, worst = 0, minz = 1;
        if (tl != kinT0_) { tl = kinT0_; worst = 0; minz = 1; }
        for (size_t j = 0; j < cps.size(); ++j) if (kinHands_ ? isHand(cps[j].seg) : isFoot(cps[j].seg)) minz = std::min(minz, k.cp[j].z);
        for (int side = 0; side < 2; ++side) {
            const int ft = kinHands_ ? (side ? HandR : HandL) : (side ? FootR : FootL);
            const Vec3 b = k.origin[ft] + k.R[ft] * (kinHands_ ? palmLocal(side) : ballLocal(side)) - kinFoot_[side].ball;
            worst = std::max(worst, std::hypot(b.x, b.y));
        }
        if (tau >= 1.0 - 1e-6 && id() != SkillId::Landing) std::fprintf(stderr, "   slip %.3f m, lowest contact point %.3f m, vcom before takeoff (%.2f %.2f)\n", worst, minz, sim_->state().vcom.x, sim_->state().vcom.z);
    }
    if (id() == SkillId::Landing) {
        if (t - tLanding_ < (falling_ ? kinTc_ : rebound_.on ? rebound_.down + kinTc_ - rebound_.down0 : p("landHold") + (landHands_ ? 0.2 : 0.0))) return;
        kin_ = false;
        finished_ = true;
        if (falling_) { crashed_ = true; crashReason_ = fallOver_ ? "over-rotated" : "came down short"; }
        phase_ = Phase::Done;
        auto& r = reports_.back();
        r.comOverFeet = 0;
        r.standAt = 0.27;
        r.stuck = !falling_ && landStep_ == 0;
        r.step = falling_ ? 0.0 : std::hypot(landStep_, landWide_);
        r.hands = !falling_ && landHands_;
        return;
    }
    if (tau >= 1.0 - 1e-6) kinFinish();
}

void PassController::kinFinish() {
    kin_ = false;
    firmV_ = 0;
    // Missed exit of a big skill into a whip (Mads 2026-12-22): a badly timed
    // takeoff comes down short (a higher, wobblier whip follows) or, pressed
    // late, over-rotated (forced into a back handspring that costs speed).
    // punchDir: -1 early, +1 late (game); without it a miss is short.
    // (doubles and triples; one without exit clips of its own flies its usual
    // clip, turned short or over by exitRot, into the same next element)
    if (!isFree(cur_) && skillSomersaults(real(cur_)) >= 2 && cur_ + 1 < (int)variant_.size() && variant_[cur_ + 1] == SkillId::Whip &&
        params_[cur_].count("punch") && p("punch") < pd("exitMissQ", 0.5)) {
        const int kind = pd("punchDir", -1.0) > 0 ? 1 : -1;
        {
            exitIdx_ = cur_; exitKind_ = kind;
            if (kind > 0) {   // the next element becomes a handspring
                pass_[cur_ + 1] = variant_[cur_ + 1] = SkillId::BackHandspring;
                for (int i = cur_ + 1; i < (int)pass_.size(); ++i) params_[i] = buildParams(i, overrides_[i]);
            } else params_[cur_ + 1] = buildParams(cur_ + 1, overrides_[cur_ + 1]);
        }
    }
    const double t = sim_->state().t;
    // the clip's next air phase
    auto c = clipOf(cur_);
    int ia = clipPhase_ + 1;
    while (c && ia < (int)c->phases.size() && c->phases[ia].kind != "air") ++ia;
    const ClipPhase* air = c && ia < (int)c->phases.size() && c->phases[ia].hasRoot() ? &c->phases[ia] : nullptr;
    // A handspring's flights keep the clip's time (near the top of a low
    // flight the time hangs on millimetres of height).
    if (id() == SkillId::BackHandspring && air && (kinHands_ ? clipDrivesFeet(cur_ + 1) : clipDrivesHands()))
        kinVt_.z = airVz(sim_->body(), *air, sim_->state().com.z);
    const Vec3 com = sim_->state().com;
    const Quat qr = sim_->xstate().q;
    Vec3 w = sim_->xstate().w0;
    if (real(cur_) != pass_[cur_]) w.x = w.z = 0;   // big skills: their twist is planned (planFlight)
    // The contact was played as one linear motor segment per step, so joint
    // rates jump at every step boundary, and the takeoff is on one. The
    // dynamics take bias accelerations by central differences across t, which
    // would see that jump as a huge acceleration (several g of momentum
    // change with no force). Make the motion linear across t first.
    for (int j = 1; j < kNumSeg; ++j)
        for (int c3 = 0; c3 < 3; ++c3) {
            const double q0 = sim_->motor().dof(j, c3, t), v0 = sim_->motor().dofRate(j, c3, t);
            sim_->motor().setLinear(j, c3, t - 1e-4, q0 - v0 * 1e-4, v0);
        }
    // takeoff now (reports, flight phase), then the clip's air phase on the motor
    sim_->place(com, qr, kinVt_, w);
    // the spin is solved for the clip's own flight; inputs the player gave
    // before takeoff (early tuck, twist) act on top of it afterwards
    auto held = std::move(pendingInputs_);
    pendingInputs_.clear();
    // Decided in the air: he leaves as for a layout, whatever is held. (Shift may
    // be down since the element before.)
    if (isFree(cur_)) { flyAs(SkillId::BackLayout); held.clear(); }
    // Shift down as he leaves: he goes for as many twists as there are, until it
    // is let go
    const TwistFamily* family = isFree(cur_) ? nullptr : twistFamily(real(cur_));
    if (!kinHands_ && family && pd("holdTwist", 1.0) > 0) {
        std::vector<Input> rest;
        for (Input in : held) {
            if (in == Input::TwistHold || in == Input::Twist) twistHeld_ = true;
            else if (in == Input::TwistRelease || in == Input::Unwrap) twistHeld_ = false;
            else rest.push_back(in);
        }
        held = rest;
        if (twistHeld_) {
            hold_ = Hold::On;
            holdLeast_ = std::max(family->by[1].first, skillTwists(real(cur_)));
            holdMost_ = family->by.back().first;
            holdT0_ = t; holdIn_ = kArmsIn; holdLate_ = false;
            flyAs(family->by.back().second);
        }
    }
    if (phase_ == Phase::FeetContact) onTakeoff();
    else if (phase_ == Phase::HandContact) onHandTakeoff();
    sim_->extTorque = nullptr;   // (steering is for the contact)
    kinAir_ = true;
    if (bed_ >= 0) { bedOff_ = sim_->motor().pose(t); bedOffRate_ = sim_->motor().velocity(t); bedOffT_ = t; }
    fly_ = {};
    fly_.last = cur_ + 1 >= (int)pass_.size() || pass_[cur_ + 1] == SkillId::Landing;
    decided_ = false;
    twist_ = {};
    if (offSpin_ > 0) {   // (he has it from the floor: his hips come round already, his shoulders are ahead of them)
        twist_.off = true;
        twist_.from = offTurn(t);
        twist_.r0 = offSpin_;
        psiTakeoff_ -= twist_.from;
        offSpin_ = 0;
    }
    fly_.pitch = fly_.pitch0 = pitchOf(qr);
    planFlight(true);
    if (isFree(cur_)) {
        if (held_ == Shape::Tight) sim_->place(com, qr, kinVt_, w);   // (straight on with the spin he has)
        if (shift_ || twist_.off) airTwist(true);
        else if (held_ != Shape::Open) keysChanged();
        if (!shift_ && twist_.held) airTwist(false);   // (let go at the last moment: one turn all the same)
    }
    // (no more twists than there is time for in a low flight)
    while (hold_ == Hold::On && holdMost_ > std::max(1.0, holdLeast_) + 0.1 && planSpin() > pd("clipSpin", kClipTwistMost)) {
        holdMost_ = skillTwists(family->with(holdMost_ - 0.3, false));
        flyAs(family->with(holdMost_, false));
        planFlight(true);
    }
    if (!reports_.empty()) reports_.back().LTakeoff = sim_->state().L;
    if (!kinHands_) for (Input in : held) input(in);   // no tuck or twist in a handspring's snap-down
    if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_) {
        const auto k = sim_->kinematics();
        const auto& cps = sim_->body().contacts();
        for (size_t j = 0; j < cps.size(); ++j)
            if (isFoot(cps[j].seg) && k.cp[j].z < 0.03) std::fprintf(stderr, "   foot cp %zu z=%.3f vz=%.2f vx=%.2f\n", j, k.cp[j].z, k.cpVel[j].z, k.cpVel[j].x);
    }
    tNextClip_ = t + 1e9;   // air already scheduled
}

// The state the next element's clip starts in, if its feet contact is played
// from one.
// The speed along the track element n will leave the floor with, when he comes
// in with v0 (as installGuide sets it for a well-timed one, near enough)
double PassController::leaveSpeed(int n, double v0) const {
    const Params& q = params_[n];
    auto get = [&](const char* k, double d) {
        auto i = q.find(std::string("kin.") + k);
        if (i == q.end()) i = q.find(k);
        return i == q.end() ? d : i->second;
    };
    const double more = v0 - get("nomSpeedIn", v0);
    if (pass_[n] == SkillId::Whip || pass_[n] == SkillId::BackHandspring)
        return std::clamp(get("guideVx", v0) + get("whipCarry", 0.6) * more, get("whipVxMin", 3.6), std::max(get("whipVxMin", 3.6), get("whipVxMax", 5.3) * whipTop()));
    return get("guideVx", 3.0) + get("saltoCarryVx", 0.4) * more;
}

// How far into its contact element n begins (0 to 1): the handspring he is thrown into
// over-rotated goes on from where he comes down for it, leaning back already.
double PassController::beginsAt(int n) const { return forcedHandspring(n) && pass_[n] == SkillId::BackHandspring ? fly_.from : 0.0; }

bool PassController::landTarget(LandTarget& g) const {
    const int n = cur_ + 1;
    if (!clipDrivesFeet(n)) return false;
    auto c = fly_.fall ? fallClip() : clipOf(n);
    if (!c) return false;
    for (const auto& ph : c->phases) {
        if (ph.kind != "feet") continue;
        // (over-rotated he is some way into the handspring already: leaning back, on the way to his hands)
        const double from = beginsAt(n), h = 1e-3;
        Vec3 p;
        ph.rootAt(from, p, g.q);
        g.pose = ph.at(from);
        const Pose q1 = ph.at(from + h / ph.duration);
        for (int j = 1; j < kNumSeg; ++j) {
            g.rate[j] = (q1[j] - g.pose[j]) / h;
            // (into a short fall no faster than half his pace: the clip's own knees fold at once there)
            if (fly_.fall && !fallOver_) g.rate[j] = g.rate[j] * std::min(1.0, 0.5 * jointPace(j) / std::max(1e-6, norm(g.rate[j])));
        }
        // A half or 1 1/2 twist lands facing forward. The landings on the mat
        // for them do; any other pose is turned half about his long axis.
        if (std::fmod(skillTwists(real(cur_)) + 1e-9, 1.0) > 0.25 && g.q.toMat()(0, 0) < 0) g.q = g.q * Quat::fromAxisAngle({0, 0, 1}, kPi);
        g.comZ = sampleCom(sim_->body(), ph, 0).z;
        if (from > 0) g.comZ += comAbove(sim_->body(), g.pose, g.q) - comAbove(sim_->body(), ph.samples.front(), ph.rootQ.front());
        if (landAhead_ != 0) {
            // Coming in slowly (out of a salto) he can't land with his feet as
            // far in front of him as in the clip, where he comes in fast: he
            // would have to be pulled over them. He comes down further round,
            // more upright, with the feet flat all the same. So he does where
            // another skill is picked too late to get to its first pose.
            const Body& body = sim_->body();
            const Quat r = Quat::fromAxisAngle({0, 1, 0}, landAhead_) * g.q;
            const double before = comAbove(body, g.pose, g.q);
            g.pose[AnkleL].x += landAhead_;
            g.pose[AnkleR].x += landAhead_;
            g.q = r;
            g.comZ += comAbove(body, g.pose, g.q) - before;
        }
        return true;
    }
    return false;
}

// ... how much further round (rad)
double PassController::aheadFor(int n, double v0) const {
    if (n >= (int)pass_.size() || pass_[n] == SkillId::Landing || !clipDrivesFeet(n)) return 0;
    const auto c = clipOf(n);
    const Body& body = sim_->body();
    for (const auto& ph : c->phases) {
        if (ph.kind != "feet") continue;
        const Vec3 c0 = sampleCom(body, ph, size_t(std::lround(beginsAt(n) * (ph.samples.size() - 1))));
        const double way = sampleCom(body, ph, ph.samples.size() - 1).x - c0.x;
        const double slow = surface == Surface::AirTrack ? pd("airPace", 0.68) : 1.0;   // (there he goes along so much more slowly than the speed that counts)
        const double can = wayOver(v0, slow * leaveSpeed(n, v0 / slow), std::max(ph.duration, on("feetMost", 0.12, 0.15))).second;
        return std::clamp(std::asin(std::clamp((way - can) / std::max(0.4, c0.z), 0.0, 1.0)), 0.0, pd("aheadMost", 0.44));
    }
    return 0;
}

// How much of its rotation an element loses when the takeoff is timed badly
// (all of this at a missed one, 0 at a perfect one): on a single he saves it
// with a small step, on a double with a bigger one, and the hardest are a fall.
static double gradeRot(SkillId s) {
    switch (s) {
        case SkillId::TripleBackTuck: case SkillId::TripleLayout: case SkillId::QuadBackTuck: return 0.042;
        case SkillId::Miller: return 0.055;
        case SkillId::FullFullLayout: return 0.045;
        case SkillId::FullInLayout: case SkillId::FullOutLayout: return 0.038;
        case SkillId::DoubleLayout: return 0.034;
        default: return skillSomersaults(s) >= 2 ? 0.030 : 0.036;
    }
}

namespace {
// How the body turns in one flight. Every joint follows the program there, so
// momentum conservation gives it at once from the shapes he goes through; the
// dynamics would take a second for a double salto, and the game would stand
// still for it.
struct Turn {
    Vec3 w;                     // spin at the start
    std::vector<Quat> path;     // direction of the pelvis on the way, evenly spaced in time
    double som = 0, tw = 0;     // somersault and twist made (rad)
    double off = 0;             // how far the end is from the direction wanted (rad)
    int flights = 0;            // tried for it
    bool given = false;         // the turn is a clip's: played as it is, not worked out from the momentum
    double Ly = 0;              // ... and the momentum about the cross axis it takes
};
struct TurnGoal {
    double som = 0, tw = 0;     // somersault and twist to make (rad)
    bool count = true;          // look for that number of somersaults and twists
    bool exact = true;          // and end exactly in the direction q
    Quat q;
    double most = 16;           // no faster somersault than this (rad/s)
    double change = 1e9;        // and no more change to the spin he has than this
    double has = 0;             // the somersault he makes with that spin
};

Turn flyTurn(const Simulator::FlightShape& shape, const Quat& q0, const Vec3& w) {
    const Mat3 R0 = q0.toMat();
    const Vec3 L = R0 * (shape.I[0] * (R0.transpose() * w) + shape.L[0]);
    Vec3 wb;   // spin in his own axes
    auto rate = [&](const Quat& q, size_t i) {
        const Mat3 R = q.toMat();
        const Mat3& I = shape.I[i];
        const Vec3 r = R.transpose() * L - shape.L[i], a = I.col(0), b = I.col(1), c = I.col(2);   // I is symmetric
        const double d = dot(a, cross(b, c));
        wb = {dot(r, cross(b, c)) / d, dot(a, cross(r, c)) / d, dot(a, cross(b, r)) / d};
        return q.derivWorld(R * wb);
    };
    Turn t;
    t.w = w;
    t.path.push_back(q0);
    Quat q = q0, k1 = rate(q, 0);
    double th = pitchOf(q), tw = wb.z;
    const double h = shape.h;
    for (size_t i = 0; i + 2 < shape.I.size(); i += 2) {
        const Quat k2 = rate((q + k1 * (h / 2)).normalized(), i + 1), k3 = rate((q + k2 * (h / 2)).normalized(), i + 1), k4 = rate((q + k3 * h).normalized(), i + 2);
        q = (q + (k1 + k2 * 2 + k3 * 2 + k4) * (h / 6)).normalized();
        k1 = rate(q, i + 2);
        const double th2 = pitchOf(q), tw2 = wb.z;
        t.som += wrapPi(th2 - th);
        t.tw += 0.5 * (tw + tw2) * h;
        th = th2; tw = tw2;
        t.path.push_back(q);
    }
    return t;
}

// The spin that makes a flight end as wanted. now: the spin he has; guess:
// where to start looking.
Turn solveTurn(const Simulator::FlightShape& shape, const Quat& q0, const Vec3& now, const Vec3& guess, const TurnGoal& to) {
    int flights = 0;
    auto fly = [&](const Vec3& w) { ++flights; return flyTurn(shape, q0, w); };
    auto within = [&](Vec3 w) {
        const Vec3 d = w - now;
        const double n = norm(d);
        if (n > to.change) w = now + d * (to.change / n);
        if (to.most > 0) w.y = std::clamp(w.y, -5.0, to.most);
        return w;
    };
    Turn e = fly(within(guess));
    const Mat3 R = q0.toMat();
    // The right number of somersaults and twists first: Newton on the spin
    // about the track's cross axis and about his long axis.
    auto miss = [&](const Turn& x) { return Vec3{x.som - to.som, x.tw - to.tw, 0}; };
    for (int it = 0; to.count && it < 12 && norm(miss(e)) > (to.exact ? 0.5 : 0.01); ++it) {
        const Vec3 m = miss(e), ax = R.col(2);
        const double h = 0.05;
        const Vec3 a = (miss(fly(e.w + Vec3{0, h, 0})) - m) * (1 / h), b = (miss(fly(e.w + ax * h)) - m) * (1 / h);
        const double det = a.x * b.y - b.x * a.y;
        if (std::fabs(det) < 1e-4) break;
        double dy = (b.x * m.y - b.y * m.x) / det, dt = (a.y * m.x - a.x * m.y) / det;
        const double big = std::max(std::fabs(dy) / 3.0, std::fabs(dt) / 5.0);
        if (big > 1) { dy /= big; dt /= big; }
        for (int half = 0; half < 4; ++half, dy *= 0.5, dt *= 0.5) {
            Turn e2 = fly(within(e.w + Vec3{0, dy, 0} + ax * dt));
            if (norm(miss(e2)) < norm(m) || half == 3) { e = std::move(e2); break; }
        }
    }
    // Then his exact direction at the end, square to the track: Newton on the
    // whole spin, in his own axes. The slopes are measured once and kept up
    // to date by the steps themselves (Broyden), and measured again when they
    // no longer serve.
    auto offBy = [&](const Turn& x) { return qAngVel(x.path.back(), to.q, 1.0); };
    Vec3 r = to.exact ? offBy(e) : Vec3{};
    Mat3 J;
    bool haveJ = false, fresh = false;
    for (int it = 0; to.exact && it < 12 && norm(r) > 0.002; ++it) {
        if (!haveJ) {
            const double h = 0.02;
            for (int k = 0; k < 3; ++k) {
                Vec3 d; d[k] = h;
                const Vec3 c = (offBy(fly(e.w + R * d)) - r) * (1 / h);
                for (int i = 0; i < 3; ++i) J.m[i][k] = c[i];
            }
            haveJ = fresh = true;
        }
        // (damped: where one axis hardly turns the end any more, no wild steps along it)
        Mat3 A = J.transpose() * J;
        const double damp = 3e-4 * (A(0, 0) + A(1, 1) + A(2, 2));
        for (int i = 0; i < 3; ++i) A(i, i) += damp;
        Vec3 step = A.inverse() * (J.transpose() * r) * -1.0;
        if (norm(step) > 2.0) step = step * (2.0 / norm(step));
        bool better = false;
        for (int half = 0; !better && half < (fresh ? 4 : 1); ++half, step = step * 0.5) {
            Turn e2 = fly(within(e.w + R * step));
            const Vec3 d = R.transpose() * (e2.w - e.w), r2 = offBy(e2);
            const double dd = dot(d, d);
            better = norm(r2) < (fresh ? 1.0 - 0.1 / (1 << half) : 0.8) * norm(r) && dd > 1e-12;
            if (!better) continue;
            const Vec3 u = (r2 - r - J * d) * (1 / dd);
            for (int i = 0; i < 3; ++i) for (int k = 0; k < 3; ++k) J.m[i][k] += u[i] * d[k];
            e = std::move(e2); r = r2;
        }
        if (!better && (fresh || norm(r) < 0.02)) break;   // that is all there is (or good enough: a degree)
        if (!better) haveJ = false;
        fresh = false;
    }
    e.off = norm(r);
    e.flights = flights;
    return e;
}

// The same for an element without a twist: he turns about the track's cross
// axis only. (Tucked or arched he would wobble off from a degree of side lean,
// which a gymnast steadies with his arms.) What he leans or faces aside at the
// start goes over into the direction wanted at the end on the way. The turn
// goes up evenly with the momentum, so the spin for it needs no search.
Turn planeTurn(const Simulator::FlightShape& shape, const Quat& q0, const Vec3& now, const TurnGoal& to) {
    const double s = q0.toMat()(1, 1) < 0 ? -1 : 1;   // his left is the track's left, or its right
    auto square = [&](double th) {
        const Quat r = Quat::fromAxisAngle({0, 1, 0}, th);
        return s > 0 ? r : r * Quat::fromAxisAngle({0, 0, 1}, kPi);
    };
    const size_t n = (shape.I.size() - 1) / 2;
    std::vector<double> a(n + 1, 0.0), b(n + 1, 0.0);   // turn so far: momentum * a - b
    auto inv = [&](size_t i) { return 1 / shape.I[i](1, 1); };
    auto own = [&](size_t i) { return s * shape.L[i].y / shape.I[i](1, 1); };
    for (size_t k = 0; k < n; ++k) {
        a[k + 1] = a[k] + shape.h / 6 * (inv(2 * k) + 4 * inv(2 * k + 1) + inv(2 * k + 2));
        b[k + 1] = b[k] + shape.h / 6 * (own(2 * k) + 4 * own(2 * k + 1) + own(2 * k + 2));
    }
    double w = (to.som + b[n]) / a[n] * inv(0) - own(0);
    if (to.most > 0) w = std::clamp(w, -5.0, to.most);
    w = std::clamp(w, now.y - to.change, now.y + to.change);
    const double L = (w + own(0)) / inv(0), th0 = pitchOf(q0);
    const Vec3 e0 = qAngVel({}, qconj(square(th0)) * q0, 1.0);
    const Vec3 e1 = to.exact ? qAngVel({}, qconj(square(pitchOf(to.q))) * to.q, 1.0) : Vec3{};
    Turn t;
    t.w = {0, w, 0};
    t.som = L * a[n] - b[n];
    t.tw = e1.z - e0.z;
    t.off = to.exact ? std::fabs(t.som - to.som) : 0.0;
    t.flights = 1;
    for (size_t k = 0; k <= n; ++k) {
        const double u = double(k) / n, f = (3 - 2 * u) * u * u;
        const Vec3 e = e0 * (1 - f) + e1 * f;
        const double an = norm(e);
        const Quat q = square(th0 + L * a[k] - b[k]);
        t.path.push_back(an > 1e-9 ? q * Quat::fromAxisAngle(e * (1 / an), an) : q);
    }
    return t;
}

// A clip's way of turning through its air phase, the angles running on.
struct ClipTurns {
    std::vector<Turned> c;
    explicit ClipTurns(const ClipPhase& air) : c(air.rootQ.size()) {
        for (size_t i = 0; i < c.size(); ++i) {
            c[i] = splitTurn(air.rootQ[i]);
            if (i) { c[i].som = c[i - 1].som + wrapPi(c[i].som - c[i - 1].som); c[i].twist = c[i - 1].twist + wrapPi(c[i].twist - c[i - 1].twist); }
        }
    }
    Turned at(double s) const {
        const double x = std::clamp(s, 0.0, 1.0) * (c.size() - 1);
        const size_t k = std::min(c.size() - 2, (size_t)x);
        const double f = x - k;
        return {c[k].som + (c[k + 1].som - c[k].som) * f, c[k].lean + (c[k + 1].lean - c[k].lean) * f, c[k].twist + (c[k + 1].twist - c[k].twist) * f};
    }
};

double smooth01(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3 - 2 * x); }

// A twist decided in the air (Shift pressed or let go): how far he turns from
// now on by each moment up to the landing, and how fast (rad, rad/s).
struct TwistRun {
    std::vector<double> turn, spin;   // evenly spaced in time
    double T = 0, most = 0;           // time to the landing; fastest spin on the way
    bool clip = false;                // it goes along with a clip's (and so does the lean to the side)
    TwistRun() = default;
    template <class F> TwistRun(double T_, double sign, F&& rate) : turn(1, 0.0), T(T_) {
        const int n = 200;
        for (int k = 0; k <= n; ++k) {
            spin.push_back(sign * rate(T * k / n));
            most = std::max(most, std::fabs(spin.back()));
            if (k) turn.push_back(turn.back() + 0.5 * (spin[k] + spin[k - 1]) * T / n);
        }
    }
    static double pick(const std::vector<double>& v, double x) {
        x = std::clamp(x, 0.0, 1.0) * (v.size() - 1);
        const size_t k = std::min(v.size() - 2, (size_t)x);
        return v[k] + (v[k + 1] - v[k]) * (x - k);
    }
    TwistRun& to(double left) {   // (what the sums miss)
        const double more = (left - turn.back()) / (turn.size() - 1);
        for (size_t k = 0; k < turn.size(); ++k) turn[k] += more * k;
        return *this;
    }
    double at(double t) const { return pick(turn, t / T); }
    double rate(double t) const { return pick(spin, t / T); }
};

double twistRate(const Quat& q, const Vec3& w) {   // how fast he twists, turning with w
    const double e = 1e-4;
    return wrapPi(splitTurn(Quat::fromAxisAngle(w, norm(w) * e) * q).twist - splitTurn(q).twist) / e;
}

// He lets the twist run out: the spin he has goes down to nothing just before
// the landing, sooner or later so that exactly the turn that is left comes out
// of it. (Where that is not enough he speeds up first.)
TwistRun finishTwist(double rate, double left, double T) {
    const double sign = left < 0 ? -1 : 1, a = std::fabs(left), Te = std::max(0.6 * T, T - 0.05), r = std::max(0.0, sign * rate), own = r * Te / 2;
    if (a < 1e-6) return TwistRun(T, sign, [](double) { return 0.0; });
    if (own >= a) return TwistRun(T, sign, [=](double t) { return r * std::pow(std::max(0.0, 1 - t / Te), r * Te / a - 1); });
    return TwistRun(T, sign, [=](double t) { const double u = std::min(1.0, t / Te); return r * (1 - u) + (a - own) / Te * 6 * u * (1 - u); });
}

// Can he? Not when he would have to stop the twist dead.
bool canFinish(double rate, double left, double T) {
    if (left <= 0) return false;
    const double Te = std::max(0.6 * T, T - 0.05), p = rate * Te / left - 1;
    return p < 1 || Te * (1 - std::pow(0.5, 1 / p)) >= 0.05;   // (time for the spin to come down to half)
}

// He goes into the twist: the arms come in, he spins on evenly, opens at a
// certain time and the rest drifts in, about half as fast, until he lands.
TwistRun startTwist(double rate, double left, double T, double in, double open) {
    const double sign = left < 0 ? -1 : 1, r = std::max(0.0, sign * rate);
    in = std::max(in, 0.05);
    auto old = [=](double t) { return r * (1 - smooth01(t / in)); };
    auto fresh = [=](double t) { return smooth01(t / in) * (1 - 0.45 * smooth01((t - open) / 0.15)) * (1 - smooth01((t - T + 0.12) / 0.1)); };
    const double w = std::max(0.0, std::fabs(left) - std::fabs(TwistRun(T, 1, old).turn.back())) / std::max(1e-3, TwistRun(T, 1, fresh).turn.back());
    return TwistRun(T, sign, [=](double t) { return old(t) + w * fresh(t); });
}

// He twists along with a clip, a little more or less of it.
TwistRun followTwist(const ClipTurns& c, double s0, double rate, double left, double T) {
    const double a = c.at(s0).twist, all = c.at(1).twist - a, f = std::fabs(all) > 1e-6 ? left / all : 0.0, ds = (1 - s0) / T, h = 0.004;
    auto own = [=, &c](double t) { const double s = s0 + ds * t; return f * (c.at(s + h).twist - c.at(s - h).twist) / (std::min(1.0, s + h) - std::max(0.0, s - h)) * ds; };
    // (the spin he brings along goes over into the clip's within a tenth of a second)
    const double spin = std::min(0.1, T), more = rate - own(0);
    TwistRun r(T, 1, [&](double t) { const double u = std::min(1.0, t / spin); return own(t) + more * (1 - u) * (1 - 3 * u); });
    r.clip = true;
    return r;
}

// For an element with a twist: he turns as in its clip, which has it from the
// videos (when he starts to twist, how far he leans to the side for it, that
// it is done before he lands). Worked out from the momentum instead, small
// differences in shape made the double full twist late, lean 40 degrees and
// spin into the landing. What differs from the clip at the two ends is made up
// on the way: somersault evenly with the momentum, twist along with the
// clip's, side lean and the spin he brings along in the first and last tenths.
// run: the twist was decided in the air and goes its own way.
Turn clipTurn(const Simulator::FlightShape& shape, const ClipTurns& clip, double s0, const Quat& q0, const Vec3& now, const TurnGoal& to, const TwistRun* run) {
    const size_t n = shape.I.size() - 1;   // n steps of half a shape step
    const double dt = shape.h / 2, T = n * dt;
    const Turned a = clip.at(s0), b = clip.at(1), start = splitTurn(q0), end = to.exact ? splitTurn(to.q) : Turned{};
    std::vector<double> even(n + 1, 0.0);   // how far he would be on, turning with even momentum
    for (size_t k = 0; k < n; ++k) even[k + 1] = even[k] + 0.5 * (1 / shape.I[k](1, 1) + 1 / shape.I[k + 1](1, 1));
    const double e = 1e-4;
    const Turned next = splitTurn(Quat::fromAxisAngle(now, norm(now) * e) * q0);
    double som = to.som;
    if (to.change < 1e6) {   // in the air the spin can only change a little
        som = to.has + std::clamp(som - to.has, -to.change * T, to.change * T);
    }
    const double moreSom = som - (b.som - a.som), moreTwist = to.exact ? wrapPi(end.twist - start.twist - (b.twist - a.twist)) : 0.0;
    const double lean0 = start.lean - a.lean, lean1 = to.exact ? end.lean - b.lean : 0.0;
    const double tin = std::min(0.2, T), tout = std::min(0.2, T), spin = std::min(0.1, T);
    auto at = [&](size_t k) {
        const double t = k * dt, s = s0 + (1 - s0) * t / T, in = 1 - smooth01(t / tin), out = smooth01((t - T + tout) / tout);
        Turned x = clip.at(s);
        x.som += start.som - a.som + moreSom * even[k] / even[n];
        if (run) x.twist = start.twist + run->at(t);
        else x.twist += start.twist - a.twist + moreTwist * (std::fabs(b.twist - a.twist) > 0.5 ? (clip.at(s).twist - a.twist) / (b.twist - a.twist) : smooth01(t / T));
        // (he leans to the side for a twist, the more the faster: 1 degree for 53 deg/s in the videos)
        if (run && !run->clip) x.lean = start.lean * in - 0.019 * run->rate(t) * (1 - in) * (1 - out) + end.lean * out;
        else x.lean += lean0 * in + lean1 * out;
        return x;
    };
    // the spin he has goes over into the clip's within a tenth of a second
    const Turned p0 = at(0), p1 = at(1);
    const Turned off{wrapPi(next.som - start.som) / e - (p1.som - p0.som) / dt, (next.lean - start.lean) / e - (p1.lean - p0.lean) / dt, run ? 0.0 : wrapPi(next.twist - start.twist) / e - (p1.twist - p0.twist) / dt};
    Turn r;
    r.w = now;
    r.som = som;
    r.tw = run ? run->turn.back() : b.twist - a.twist + moreTwist;
    r.flights = 1;
    for (size_t k = 0; k <= n; ++k) {
        Turned x = at(k);
        const double u = std::min(1.0, k * dt / spin), h = ((u - 2) * u + 1) * u * spin;
        x.som += off.som * h; x.lean += off.lean * h; x.twist += off.twist * h;
        r.path.push_back(joinTurn(x));
    }
    if (to.exact) r.off = norm(qAngVel(r.path.back(), to.q, 1.0));
    // momentum about the cross axis, on average over the middle of the flight
    int cnt = 0;
    for (size_t k = n / 5 + 1; k + 1 < n - n / 5; ++k, ++cnt) {
        const Mat3 R = r.path[k].toMat();
        r.Ly += (R * (shape.I[k] * (R.transpose() * qAngVel(r.path[k - 1], r.path[k + 1], 2 * dt)) + shape.L[k])).y;
    }
    if (cnt) r.Ly /= cnt;
    r.given = true;
    return r;
}
}  // namespace

// When the arms are in for the twist and when they start to open again, as
// parts of the flight (measured in the videos).
struct Wrap { double in, out; };
static Wrap wrapOf(SkillId s) {
    switch (s) {
        case SkillId::HalfTwist: return {0.47, 0.69};
        case SkillId::FullTwist: return {0.38, 0.56};
        case SkillId::OneHalfTwist: return {0.46, 0.62};
        case SkillId::DoubleFull: return {0.35, 0.54};
        case SkillId::FullInLayout: return {0.17, 0.32};
        case SkillId::FullInTuck: return {0.15, 0.35};
        case SkillId::FullOutLayout: return {0.52, 0.70};
        case SkillId::FullOutTuck: return {0.55, 0.73};
        case SkillId::Miller: return {0.20, 0.72};
        default: return {0.16, 0.62};   // two twists in a double
    }
}
static const int kWrapJoints[] = {Neck, ShoulderL, ElbowL, WristL, ShoulderR, ElbowR, WristR};

// ---- his hands go round his legs, not through them
//
// How thick the legs of the drawn figure are (cm): every 4 cm down from the joint, every 30
// degrees round from the front (0) over the outside (90) to the back (180) and the inside.
constexpr double kShankThick[11][12] = {
    {6.6, 5.8, 5.2, 4.7, 5.0, 5.3, 5.9, 6.0, 5.6, 5.7, 6.4, 6.6}, {5.5, 5.3, 5.3, 5.4, 5.5, 5.7, 6.1, 6.2, 5.9, 5.9, 5.9, 5.8},
    {5.4, 5.3, 5.4, 5.5, 5.8, 6.2, 6.8, 6.8, 6.4, 6.1, 6.1, 5.9}, {4.9, 5.1, 5.4, 5.5, 5.9, 7.1, 7.4, 7.5, 6.8, 6.3, 6.1, 5.6},
    {4.2, 4.5, 4.8, 5.2, 6.1, 7.3, 7.8, 7.6, 6.7, 6.2, 5.9, 4.7}, {3.5, 3.9, 4.4, 4.9, 6.0, 7.2, 7.7, 7.3, 6.5, 5.7, 4.6, 3.8},
    {2.8, 3.1, 3.8, 4.6, 5.8, 6.7, 7.4, 6.8, 5.9, 4.5, 3.7, 3.1}, {2.5, 2.8, 3.3, 4.2, 5.5, 6.6, 7.1, 6.3, 5.2, 3.8, 3.3, 2.6},
    {2.5, 2.9, 3.2, 3.9, 4.8, 6.0, 6.4, 5.8, 4.4, 3.4, 3.1, 2.7}, {3.2, 3.1, 3.2, 3.5, 4.3, 5.3, 5.9, 5.2, 4.1, 3.3, 3.1, 3.0},
    {4.5, 4.5, 3.8, 3.7, 3.9, 4.7, 5.4, 5.1, 3.9, 3.8, 3.8, 4.5}};
constexpr double kThighThick[11][12] = {   // (above 8 cm it is his hip)
    {11.5, 11.2, 9.6, 7.8, 7.1, 6.9, 6.9, 7.7, 8.1, 9.3, 10.4, 11.4}, {11.5, 11.2, 9.6, 7.8, 7.1, 6.9, 6.9, 7.7, 8.1, 9.3, 10.4, 11.4},
    {11.5, 11.2, 9.6, 7.8, 7.1, 6.9, 6.9, 7.7, 8.1, 9.3, 10.4, 11.4}, {11.0, 10.7, 9.4, 7.6, 6.5, 6.4, 6.8, 7.3, 7.7, 8.5, 9.8, 10.9},
    {10.6, 10.4, 9.2, 7.4, 6.4, 6.5, 6.8, 7.5, 7.9, 8.6, 9.5, 10.5}, {10.2, 9.9, 9.1, 7.0, 6.0, 6.2, 6.9, 7.5, 7.8, 8.5, 9.3, 10.1},
    {9.6, 9.3, 8.1, 6.4, 5.7, 6.0, 6.8, 7.4, 7.7, 8.4, 9.0, 9.6}, {8.9, 8.6, 7.3, 5.8, 5.2, 5.7, 6.6, 7.2, 7.3, 8.1, 8.7, 8.7},
    {8.1, 7.7, 7.0, 5.6, 4.8, 5.3, 6.1, 6.6, 6.8, 7.4, 8.0, 7.9}, {7.1, 6.6, 5.9, 5.1, 4.6, 5.0, 5.9, 6.2, 6.1, 6.9, 7.2, 7.3},
    {6.7, 6.2, 5.2, 4.7, 5.0, 5.3, 5.9, 6.0, 5.6, 6.1, 6.6, 6.7}};

// How deep a ball of radius r at p (in the segment's frame) is in that part of the leg (m),
// and which way is out of it. -1 if it is more than `near` outside.
static double inLeg(const double (&thick)[11][12], double from, double side, const Vec3& p, double r, double near, Vec3& way) {
    const double z = -p.z, zc = std::clamp(z, from, 0.40), far = (from > 0 ? 0.115 : 0.078) + r + near;
    if (std::fabs(z - zc) > 0.08 || p.x * p.x + p.y * p.y > far * far) return -1;
    const double rho = std::sqrt(p.x * p.x + p.y * p.y);
    const double a = std::atan2(p.y * side, p.x) * 6 / kPi + 12, u = zc / 0.04;
    const int i = std::min(9, (int)u), k = (int)a;
    const double v = u - i, w = a - k;
    auto row = [&](int n) { return thick[n][k % 12] * (1 - w) + thick[n][(k + 1) % 12] * w; };
    const double R = 0.01 * (row(i) * (1 - v) + row(i + 1) * v), over = z - zc;
    if (std::fabs(over) >= R) return -1;
    // (right inside he takes them out to the front and to his side)
    const double off = std::min(1.0, rho / 0.03);
    way = Vec3{p.x, p.y, 0} * (off / std::max(1e-6, rho)) + Vec3{0.8, 0.6 * side, 0} * (1 - off);
    way = way / std::max(1e-6, norm(way));
    return std::sqrt(R * R - over * over) + r - rho;
}

// What the joints of one arm have to add for forearm and hand to lie on the legs and not in
// them: shoulder (3), elbow, the forearm's turn and the wrist. grip (0 to 1): he holds on,
// so a palm that is less than 7 cm off his leg comes onto it. On the way there it is
// forearm and palm that go round the leg; the hand turns to it as it takes hold.
constexpr int kArmVars = 6;
static double* armVar(Pose& q, int side, int k) {
    Vec3 &sh = q[side ? ShoulderR : ShoulderL], &el = q[side ? ElbowR : ElbowL], &wr = q[side ? WristR : WristL];
    double* v[kArmVars] = {&sh.x, &sh.y, &sh.z, &el.x, &el.z, &wr.x};
    return v[k];
}
static std::array<double, kArmVars> besideLegs(const Body& body, Pose q, Body::Frame& f, int side, double grip) {
    struct Ball { bool hand; Vec3 at; double r; bool palm = false; };   // (left; the thumb is on the +y side, the palm on the +x side)
    static const Ball balls[] = {{false, {0, 0, -0.07}, 0.040}, {false, {0, 0, -0.13}, 0.036}, {false, {0, 0, -0.19}, 0.029},
                                 {true, {0, 0, 0}, 0.023}, {true, {0, 0, -0.04}, 0.026, true}, {true, {0, 0, -0.08}, 0.026, true},
                                 {true, {0.005, 0.040, -0.055}, 0.014}, {true, {0.018, 0.048, -0.092}, 0.010}, {true, {0, -0.027, -0.05}, 0.015}, {true, {0, -0.028, -0.085}, 0.014},
                                 {true, {0.022, 0.018, -0.12}, 0.011}, {true, {0.022, -0.018, -0.11}, 0.011}, {true, {0.048, -0.009, -0.118}, 0.008}, {true, {0.040, 0.006, -0.142}, 0.008}, {true, {0.026, 0.018, -0.155}, 0.008}};
    const int sh = side ? ShoulderR : ShoulderL, el = side ? ElbowR : ElbowL, wr = side ? WristR : WristL;
    const int fore = side ? ForearmR : ForearmL, hand = side ? HandR : HandL, up = side ? UpperArmR : UpperArmL;
    static const double stiff[kArmVars] = {0.006, 0.006, 0.006, 0.006, 0.0006, 0.0012}, least[kArmVars] = {-9, -9, -9, 0.02, -2.97, -0.6}, most[kArmVars] = {9, 9, 9, 2.5, 0.1, 0.9};
    std::array<double, kArmVars> add{};
    for (int it = 0; it < 6; ++it) {
        for (int j : {sh, el, wr}) {   // (the rest of him stays as it is in f)
            const Segment& s = body.segments()[j];
            f.o[j] = f.o[s.parent] + f.R[s.parent] * s.jointPos;
            f.R[j] = f.R[s.parent] * Body::jointRotation(j, q[j]);
        }
        double A[kArmVars][kArmVars + 1] = {};
        bool any = false;
        Vec3 ax[kArmVars], o[kArmVars] = {f.o[up], f.o[up], f.o[up], f.o[fore], f.o[fore], f.o[hand]};
        for (const Ball& b : balls) {
            const int seg = b.hand ? hand : fore;
            const Vec3 p = f.o[seg] + f.R[seg] * Vec3{b.at.x, side ? -b.at.y : b.at.y, b.at.z};
            const auto lies = [&](int leg, int part, Vec3& out) {   // (how deep in that part of that leg, and the way out)
                const int s = part ? (leg ? ShankR : ShankL) : (leg ? ThighR : ThighL);
                const Vec3 at = f.R[s].transpose() * (p - f.o[s]);
                const double near = b.palm && leg == side ? 0.07 : 0.0;
                const double d = part ? inLeg(kShankThick, 0.0, leg ? -1 : 1, at, b.r, near, out) : inLeg(kThighThick, 0.08, leg ? -1 : 1, at, b.r, near, out);
                out = f.R[s] * out;
                return d;
            };
            const double own = b.hand && !b.palm && b.at.y != 0 ? 0.15 + 0.85 * grip : 1.0;
            const auto count = [&](double d, const Vec3& out, double w) {
                if (!any) {
                    for (int k = 0; k < 3; ++k) ax[k] = f.R[Thorax] * Body::jointAngVel(sh, q[sh], Vec3{k == 0 ? 1.0 : 0.0, k == 1 ? 1.0 : 0.0, k == 2 ? 1.0 : 0.0});
                    ax[3] = f.R[up] * Body::jointAngVel(el, q[el], Vec3{1, 0, 0});
                    ax[4] = f.R[up] * Body::jointAngVel(el, q[el], Vec3{0, 0, 1});
                    ax[5] = f.R[fore] * Body::jointAngVel(wr, q[wr], Vec3{1, 0, 0});
                    any = true;
                }
                double J[kArmVars];
                for (int k = 0; k < kArmVars; ++k) J[k] = k == 5 && !b.hand ? 0.0 : dot(out, cross(ax[k], p - o[k]));
                for (int r = 0; r < kArmVars; ++r) { for (int c = 0; c < kArmVars; ++c) A[r][c] += w * J[r] * J[c]; A[r][kArmVars] += w * J[r] * d; }
            };
            double most = -1;
            Vec3 to;
            for (int leg = 0; leg < 2; ++leg) for (int part = 0; part < 2; ++part) {
                Vec3 out;
                const double d = lies(leg, part, out);
                if (d > 0) count(d, out, own);
                if (leg == side && d > most) { most = d; to = out; }
            }
            if (b.palm && grip > 0 && most <= 0 && most > -0.07) count(most, to, 0.5 * grip * smooth01((0.07 + most) / 0.03));
        }
        if (!any) break;
        for (int k = 0; k < kArmVars; ++k) A[k][k] += stiff[k];
        for (int c = 0; c < kArmVars; ++c) for (int r = 0; r < kArmVars; ++r) if (r != c) { const double m = A[r][c] / A[c][c]; for (int k = c; k <= kArmVars; ++k) A[r][k] -= m * A[c][k]; }
        double moved = 0;
        for (int k = 0; k < kArmVars; ++k) {
            double& v = *armVar(q, side, k);
            const double x = std::clamp(v + std::clamp(A[k][kArmVars] / A[k][k], -0.25, 0.25), std::min(v, least[k]), std::max(v, most[k])) - v;
            v += x; add[k] += x; moved = std::max(moved, std::fabs(x));
        }
        if (moved < 0.004) break;
    }
    return add;
}

// What is different this time, -1 to 1: the k-th thing about flight `which`, always the same for it.
static double ownDraw(int which, int k) {
    uint32_t h = (uint32_t)which * 0x9E3779B1u ^ (uint32_t)(k + 1) * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h / 2147483647.5 - 1;
}

// No two of his whips are the same, and his arms are never quite level with each other: three
// filmed in a row differ by 5 to 10 degrees in hips and knees and by 10 to 20 in the arms.
// Adds what is different this time to the pose at the part s of a flight (nothing as he leaves
// the floor and as he lands): on the way up and over, and while he snaps his feet down.
static void ownWay(Pose& q, double s, int which, double much) {
    const auto draw = [&](int k) { return ownDraw(which, k); };
    const auto part = [&](double from, double to) { return s <= from || s >= to ? 0.0 : (0.5 - 0.5 * std::cos(2 * kPi * (s - from) / (to - from))) * much * kPi / 180; };
    const double up = part(0, 0.72), snap = part(0.36, 1);
    q[Lumbar].x += 2.0 * draw(0) * up;
    q[Neck].x += 4.0 * (draw(1) * up + draw(2) * snap);
    const double arms = 7 * draw(3) * up + 6 * draw(4) * snap, wide = 4 * draw(5) * up, hips = 3.5 * draw(6) * up + 6 * draw(7) * snap, knees = 2.5 * (1 + draw(8)) * up + 3 * (1 + draw(9)) * snap;
    for (int side = 0; side < 2; ++side) {
        const auto own = [&](int k) { return draw(10 + 10 * side + k); };
        Vec3 &sh = q[side ? ShoulderR : ShoulderL], &el = q[side ? ElbowR : ElbowL], &hip = q[side ? HipR : HipL], &knee = q[side ? KneeR : KneeL], &foot = q[side ? AnkleR : AnkleL];
        sh.x += arms + 5 * own(0) * up + 4 * own(1) * snap;
        sh.y += wide + 3.5 * own(2) * up + 3 * own(3) * snap;
        el.x += 5 * (1 + own(4)) * up + 4 * (1 + own(5)) * snap;
        hip.x += hips + 0.8 * own(6) * (up + snap);
        knee.x += knees + 0.8 * (1 + own(7)) * (up + snap);
        foot.x += 3 * own(8) * up;
    }
}

// Over a flight, a pose every dt: his hands and forearms go round thighs and shins and rest
// on them. What it takes is spread in time, so he does it with one smooth movement (the turn
// of the hand over longer); how he begins and how he ends stays as it is. He holds on while
// he is folded and the hand goes along with the shin.
static void roundLegs(const Body& body, std::vector<Pose>& q, double dt) {
    const int n = (int)q.size();
    if (n < 6) return;
    const int arm = (int)std::lround(0.035 / dt), turn = 2 * arm;   // (poses to both sides)
    std::vector<Body::Frame> f(n);
    std::vector<std::array<Vec3, 2>> palm(n);   // (in the frame of the shin)
    for (int i = 0; i < n; ++i) {
        f[i] = body.fk(q[i]);
        for (int side = 0; side < 2; ++side) palm[i][side] = f[i].R[side ? ShankR : ShankL].transpose() * (f[i].o[side ? HandR : HandL] + f[i].R[side ? HandR : HandL] * Vec3{0, 0, -0.06} - f[i].o[side ? ShankR : ShankL]);
    }
    std::vector<std::array<double, 2>> grip(n);
    for (int i = 0; i < n; ++i) for (int side = 0; side < 2; ++side) {
        const int a = std::max(0, i - 1), b = std::min(n - 1, i + 1);
        const double v = norm(palm[b][side] - palm[a][side]) / ((b - a) * dt), hip = q[i][side ? HipR : HipL].x;
        grip[i][side] = smooth01((2.5 - v) / 1.5) * smooth01((hip - 1.05) / 0.52);
    }
    const int every = dt < 0.02 ? 2 : 1;   // (every second pose is enough)
    for (int pass = 0; pass < 3; ++pass) {
        std::vector<std::array<double, 2 * kArmVars>> add(n);
        bool any = false;
        for (int i = every; i < n - 1; i += every) for (int side = 0; side < 2; ++side) {
            const auto a = besideLegs(body, q[i], f[i], side, grip[i][side]);
            for (int k = 0; k < kArmVars; ++k) { add[i][kArmVars * side + k] = a[k]; any |= a[k] != 0; }
        }
        if (!any) return;
        for (int i = 1; i < n - 1; ++i) {
            const double w = smooth01(i * dt / 0.05) * smooth01((n - 1 - i) * dt / 0.05);
            for (int c = 0; c < 2 * kArmVars; ++c) {
                const int wide = c % kArmVars < 4 ? arm : turn;
                double sum = 0, all = 0;
                for (int k = -wide; k <= wide; ++k) {
                    if ((i + k + n * every) % every) continue;
                    const double h = 1 + std::cos(kPi * k / (wide + 1.0));
                    all += h;
                    if (i + k > 0 && i + k < n - 1) sum += h * add[i + k][c];
                }
                *armVar(q[i], c / kArmVars, c % kArmVars) += sum * w / all;
            }
        }
    }
}

// Off a trampoline he goes up in one straight line with his arms over his head. Then his knees
// come up in front of him at once, his back rounds, his arms swing down in front, and only
// after that do his hips fold. When each of them moves is traced from a triple back off a
// double mini (tools/make_bed_clip.py says how): knees at 80 degrees 0.12 s after the feet are
// off, arms in front of him at 0.15 s, the hips hardly folded until 0.1 s and all the way by 0.35 s.
Pose PassController::offBedYet(Pose q, double t) const {
    const double since = t - bedOffT_;
    if (bed_ < 0 || !isFree(cur_) || since < -1e-9 || since > 0.56) return q;
    constexpr double kEase = 0.12;   // s in which the joints come to rest from how they left the bed
    const double x = std::clamp(since, 0.0, kEase), on = x * (1 - x / kEase) * (1 - x / kEase);
    for (int j = 1; j < kNumSeg; ++j) {
        double from = 0, over = 0.14;                                                          // s: the knees and the ankles
        if (j == HipL || j == HipR) { from = 0.03; over = 0.50; }
        else if (j <= Neck) over = 0.25;
        else if (j == ShoulderL || j == ShoulderR) { from = 0.01; over = 0.20; }
        else if (j < HipL) { from = 0.12; over = 0.24; }                                       // (the arms stay long until they are down)
        const double w = smooth01((since - from) / over);
        q[j] = (bedOff_[j] + bedOffRate_[j] * on) * (1 - w) + q[j] * w;
    }
    return q;
}

// Puts the poses of a flight on the motor program, n of them over the T seconds
// from now to its end: at(x), x seconds from now, from the pose and the speed
// the joints have now and into the pose the next element starts in (goal, if
// it has one).
void PassController::flyPoses(MotorProgram& m, double t, double T, int n, const std::function<Pose(double)>& to0, const LandTarget* goal, bool takeoff) const {
    const auto at = [&](double x) { return offBedYet(to0(x), t + x); };
    static const std::vector<int> joints = [] { std::vector<int> j; for (int i = 1; i < kNumSeg; ++i) j.push_back(i); return j; }();
    // C1 through the samples (rates by central differences; the last
    // sample keeps the next pose's rate, or the clip's own end rate, then
    // eases to rest over 60 ms, so a touchdown a little late does not
    // stop the limbs dead).
    // What the joints differ from the clip here fades out over 0.1 s (more
    // where it is far: out of a tuck to twist), and what the next pose
    // differs from the clip's end fades in over the last 0.2 s (less when
    // there is no time for all of it).
    // Picked just before the landing he has no time for all of it: no joint
    // goes faster than a gymnast can, and what is left he brings along to
    // the floor (the contact starts from the pose he has).
    const Pose now = m.pose(t), nowRate = m.velocity(t), at0 = at(0), end = at(T);
    double far = 0, need = 0, needArm = 0, needEnd = 0;   // how far, and how long that takes at least
    const bool into = !takeoff && fly_.on && !fly_.out;   // (into a shape the knees come up first and the hands meet them, as filmed: his arms don't chop down)
    for (int j = 1; j < kNumSeg; ++j) {
        const bool arm = j >= Neck && j <= WristR;
        const double d = norm(now[j] - at0[j]);
        double pace = takeoff ? 1e9 : jointPace(j);
        if (!arm) far = std::max(far, d);
        if (into && (j == ShoulderL || j == ShoulderR)) pace = std::min(pace, pd("armsPace", 8.5));
        (arm ? needArm : need) = std::max(arm ? needArm : need, d / pace);
        if (goal) needEnd = std::max(needEnd, norm(goal->pose[j] - end[j]) / pace);
    }
    const double out = std::min(0.2, 0.7 * T), part = std::min(std::clamp(T / 0.08, 0.0, 1.0), out / std::max(1e-6, needEnd));
    const double dt = T / (n - 1), in = std::max(std::min(std::clamp(far / 5, 0.1, 0.28), 0.6 * T), need), inArm = std::max(std::min(!takeoff && fly_.on && fly_.out ? std::clamp(pd("letGoArms", 0.25) * T, armBlend_, 0.22) : armBlend_, 0.6 * T), needArm);   // (letting go of his legs, the arms take as long as the legs)
    const Pose at1 = at(dt);
    // With hardly any time left he goes straight to the next pose, as far
    // as he gets, and not by way of the clip's.
    const bool straight = !takeoff && goal && T < pd("lateStraight", 0.15);
    Pose to, toRate;
    if (goal) { to = goal->pose; toRate = goal->rate; }
    const double pace = isFree(cur_ + 1) ? pd("lateReach", 0.8) : 1.0;
    if (straight)
        for (int j = 1; j < kNumSeg; ++j) {
            const double w = pace * jointPace(j) * T / std::max(1e-6, norm(goal->pose[j] - now[j]));
            if (w < 1) { to[j] = now[j] + (goal->pose[j] - now[j]) * w; toRate[j] = {}; }
        }
    std::vector<Pose> q(n);
    for (int i = 0; i < n; ++i) {
        if (straight) {
            const double u = double(i) / (n - 1), h = u * u * (3 - 2 * u);
            for (int j = 1; j < kNumSeg; ++j) q[i][j] = now[j] * (1 - h) + to[j] * h + (nowRate[j] * (u * (1 - u) * (1 - u)) - toRate[j] * (u * u * (1 - u))) * T;
            continue;
        }
        const double x = dt * i, v = std::clamp(1 - (T - x) / out, 0.0, 1.0);
        const double wo = goal ? part * v * v * (3 - 2 * v) : 0.0;
        q[i] = at(x);
        for (int j = 1; j < kNumSeg; ++j) {
            const double over = j >= Neck && j <= WristR ? inArm : in, u = std::min(1.0, x / over);
            q[i][j] += (now[j] - at0[j]) * (1 - smooth01(u)) + (to[j] - end[j]) * wo;
            if (!takeoff) q[i][j] += (nowRate[j] - (at1[j] - at0[j]) / dt) * (over * u * (1 - u) * (1 - u));   // (and he goes over from how the joints are moving)
        }
    }
    // Knees and elbows stop where they are straight: how he moved them before, or what
    // the next pose differs by, would take them past it, up to 18 degrees.
    for (Pose& p : q)
        for (int j : {KneeL, KneeR, ElbowL, ElbowR}) p[j].x = std::max(p[j].x, std::min(now[j].x, 0.0));
    if (&m == &sim_->motor() && !inRollout_ && pd("roundLegs", 1.0) > 0) roundLegs(sim_->body(), q, dt);
    m.setPose(now, nowRate, t);   // nothing scheduled earlier is left over
    Pose r{};
    for (int i = 1; i < n; ++i) {
        r = Pose{};
        const int a = i - 1, b = std::min(i + 1, n - 1);
        for (int j = 1; j < kNumSeg; ++j) r[j] = i == n - 1 && straight ? toRate[j] : i == n - 1 && goal && part >= 1 && std::max(in, inArm) <= T ? goal->rate[j] : (q[b][j] - q[a][j]) / ((b - a) * dt);
        m.moveThrough(q[i], r, t + dt * (i - 1), dt, &joints);
    }
    Pose q1 = q[n - 1];
    for (int j = 1; j < kNumSeg; ++j) q1[j] += r[j] * 0.03;
    m.moveThrough(q1, Pose{}, t + T, 0.06, &joints);
}

// Plan the flight from here to its end: the clip's air phase on the motor
// program, stretched to the time the COM needs, its last part bent to the pose
// the next element starts in, and the spin that lands him at that element's
// angle. At the takeoff, and again when the player picks another element in
// the air (the spin can only change a little then).
// Found by planning again (pass): lack, the somersault (rad) he can't make for
// want of momentum, and down, the direction he will come down in where he can't
// get to the one he aims at any more.
void PassController::planFlight(bool takeoff, double lack, int pass, const Reached* last) {
    if (takeoff) downLate_ = false;
    if (pass == 0) flySlow_ = 1;
    if (!takeoff && fly_.on && (!fly_.out || fly_.shape == Shape::Open || (twist_.on && sim_->state().t < twist_.end()))) {   // (he still holds a shape, or twists)
        const double t = sim_->state().t;
        // (another landing than he left the floor for: he has only just begun to turn for it)
        if (!fly_.out && fly_.shape == Shape::Tight && t - fly_.t0 < 0.15) fly_.L1 = momentumIn(Shape::Tight);
        // Out of the shape he can turn only a little faster or slower for it than he was going
        // to (the same limit as further down in here). The rest he comes down further round
        // than he should for it, or less far.
        auto adds = [&] { return fly_.extra * (kinAirEnd_ - t); };   // (rad)
        const double had = adds(), can = pd("lateSpin", 1.5) * (kinAirEnd_ - t);
        fly_.further = 0;
        flyShape();
        if (!fly_.out || fly_.fall) return;
        const double to = std::clamp(adds(), had - can, had + can), base = landAhead_;
        double off = adds() - to, slope = 1.5;   // (less far round he is down later as well, and turns for longer)
        for (int i = 0; i < 6 && std::fabs(off) > 0.01; ++i) {
            const double before = fly_.further, was = off;
            fly_.further = std::clamp(before - off / slope, pd("aheadLeast", -0.4) - base, pd("aheadFar", 0.9) - base);
            if (fly_.further == before) break;
            flyShape();
            off = adds() - to;
            slope = std::clamp((off - was) / (fly_.further - before), 0.7, 4.0);
        }
        return;
    }
    auto c = clipOf(cur_);
    const ClipPhase* air = c && clipPhase_ >= 0 && clipPhase_ < (int)c->phases.size() && c->phases[clipPhase_].kind == "air" ? &c->phases[clipPhase_] : nullptr;
    if (!air) { flyToClip_ = false; return; }
    const double t = sim_->state().t, g = 9.81;
    const Vec3 com = sim_->state().com;
    Vec3 vcom = sim_->state().vcom;
    const Quat qr = sim_->xstate().q;
    const Vec3 w = sim_->xstate().w0;
    // the first flight of a handspring ends on the hands, in the clip's own pose
    const bool toHands = clipPhase_ + 1 < (int)c->phases.size() && c->phases[clipPhase_ + 1].kind == "hands" && c->phases[clipPhase_ + 1].hasRoot() && clipDrivesHands();
    LandTarget goal;
    if (pass == 0) landAhead_ = aheadFor(cur_ + 1, vcom.x);
    const bool toFeet = !toHands && air->hasRoot() && landTarget(goal);
    const bool toClip = toHands || toFeet;
    flyToClip_ = toFeet;
    const bool ownTime = takeoff && toClip && id() == SkillId::BackHandspring;
    // how far through the clip's air phase he is
    const double s0 = takeoff ? 0.0 : std::min(0.98, flyS0_ + (1 - flyS0_) * std::clamp((t - flyT0_) / flyT_, 0.0, 1.0));
    // somersault in the air: the clip's own (unwrapped long-axis angle)
    double dTheta = 0;
    if (air->hasRoot()) {
        double prev = 0;
        for (size_t i = 0; i < air->rootQ.size(); ++i) {
            const Vec3 a = air->rootQ[i].toMat().col(2);
            const double th = std::atan2(a.x, a.z);
            if (i) dTheta += wrapPi(th - prev);
            prev = th;
        }
    }
    // bad timing: up to gradeRot of the rotation is missing, or too much of it
    // where a salto was pressed late (punchDir +1)
    // (decided in the air it only costs height: how he lands is up to the kick-out)
    const double missed = params_[cur_].count("punch") > 0 && !isFree(cur_) ? 1.0 - std::clamp(p("punch"), 0.0, 1.0) : 0.0;
    const bool over = real(cur_) != SkillId::Whip && real(cur_) != SkillId::BackHandspring && pd("punchDir", -1.0) > 0;
    if (takeoff) {
        flyMiss_ = dTheta * pd("gradeRot", gradeRot(real(cur_))) * missed * (over ? -1 : 1);
        // (a missed exit has it in its clip, or without a clip of its own is short or over by exitRot of a turn)
        if (exitIdx_ == cur_ && exitKind_ != 0)
            flyMiss_ = clipTo(clipPrev(cur_), real(cur_), (int)(exitKind_ < 0 ? SkillId::ExitShort : SkillId::ExitOver)) ? 0.0 : -exitKind_ * 2 * kPi * pd("exitRot", 0.04);
        flyShort_ = flyMiss_ + lack;
    }
    // The flight ends when the COM is down at the height it has in the next
    // pose; short of that pose he comes down further before the feet touch.
    // (Before a simulated contact: 5 cm below the takeoff, those are tuned to
    // that.)
    double zEnd = toFeet ? goal.comZ : toHands ? sampleCom(sim_->body(), *air, air->samples.size() - 1).z : com.z - pd("clipLandDz", 0.05);
    if (toFeet && std::fabs(flyShort_) > 1e-3)
        zEnd += comAbove(sim_->body(), goal.pose, Quat::fromAxisAngle({0, 1, 0}, -flyShort_) * goal.q) - comAbove(sim_->body(), goal.pose, goal.q);
    // (a handspring's flights have the clip's time; or as much more as he needs
    // to turn that far, and so much higher, down at the same height)
    if (ownTime && flySlow_ > 1) vcom.z = (vcom.z - 0.5 * g * air->duration) / flySlow_ + 0.5 * g * air->duration * flySlow_;
    double T = ownTime ? air->duration * flySlow_ : (vcom.z + std::sqrt(std::max(0.0, vcom.z * vcom.z + 2 * g * (com.z - zEnd)))) / g;
    // (off his hands he can be down again while he still rises: with another
    // element picked there, the flight keeps its time)
    const bool rising = !takeoff && id() == SkillId::BackHandspring && vcom.z > g * (kinAirEnd_ - t);
    if (rising) T = kinAirEnd_ - t;
    T = std::max(T, 0.01);
    // The clip's pose at a part of its air phase. Where the twist goes its own
    // way the arms (and the head) do too, and the arch or bend of the body
    // stays in the plane of the somersault while he turns inside it (tucked,
    // his knees stay in front of him).
    const TwistRun* twist = nullptr;
    const ClipTurns* clipTwist = nullptr;
    const double facing = splitTurn(qr).twist;
    const bool ball = real(cur_) == SkillId::FullInTuck || real(cur_) == SkillId::FullOutTuck || real(cur_) == SkillId::FullFullTuck;
    auto clipPose = [&](double s, double after) {
        Pose q = air->at(s);
        if (!armWay_.empty()) {
            const Pose a = air->at(armAt(s));
            for (int j : kWrapJoints) q[j] = a[j];
        }
        if (real(cur_) == SkillId::Whip) ownWay(q, s, thisTime(), pd("varied", 1.0));
        if (twist && !ball) {
            const double d = facing + twist->at(after) - clipTwist->at(s).twist;
            for (int j : {Lumbar, Thoracic, HipL, HipR}) q[j] = Body::jointAngles(j, rotZ(-d) * Body::jointRotation(j, q[j]) * rotZ(d));
        }
        return q;
    };
    clipAirPlaying_ = true;
    // the clip's own twist: turn of the pelvis about its long axis
    double wantTw = 0;
    if (air->hasRoot())
        for (size_t i = 1; i < air->rootQ.size(); ++i) {
            const Quat d = qconj(air->rootQ[i - 1]) * air->rootQ[i];
            wantTw += 2 * std::atan2(d.z, d.w);
        }
    // A twist decided in the air: the rest of its turns, ending in the
    // direction he lands in.
    const Quat endQ = toFeet ? goal.q : toHands ? c->phases[clipPhase_ + 1].rootQ.front() : qr;
    TwistRun run;
    const ClipTurns turns(*air);
    if (!takeoff && twistPicked_ > 0 && toFeet) {
        const double rate = twistRate(qr, w);
        double left = twistPicked_ * 2 * kPi - (psi_ - psiTakeoff_) - facing0_;
        left += wrapPi(splitTurn(endQ).twist - splitTurn(qr).twist - left);
        run = twistBy_ == TwistBy::Clip ? followTwist(turns, s0, rate, left, T)
            : twistBy_ == TwistBy::Start ? startTwist(rate, left, T, holdT0_ + holdIn_ - t, (armWay_[1].first - s0) / (1 - s0) * T)
                                         : finishTwist(rate, left, T);
        run.to(left);
    }
    twist = run.T > 0 ? &run : nullptr;
    clipTwist = &turns;
    flyPoses(sim_->motor(), t, T, std::max(3, (int)std::ceil((air->samples.size() - 1) * (1 - s0))) + 1,
             [&](double x) { return clipPose(s0 + (1 - s0) * x / T, x); }, toFeet ? &goal : nullptr, takeoff);
    if (takeoff) flyTwist_ = std::fabs(wantTw) > 0.5 * kPi;
    // Somersault to make: the clip's, onto the next pose's angle, less what
    // the timing cost him.
    const Simulator::FlightShape shape = sim_->flightShape(T, std::max(1, (int)std::ceil(T / 0.01)));
    TurnGoal to;
    // (in the air: what he has planned already, or would make with his spin)
    if (!takeoff && flyPlan_.given && !flyPlan_.q.empty()) {
        const double x = std::clamp((t - flyPlan_.t0) / flyPlan_.h, 0.0, flyPlan_.q.size() - 1.0);
        double prev = pitchOf(qr);
        for (size_t k = (size_t)x + 1; k < flyPlan_.q.size(); ++k) { const double th = pitchOf(flyPlan_.q[k]); to.has += wrapPi(th - prev); prev = th; }
        to.has *= T / std::max(0.01, (flyPlan_.q.size() - 1 - x) * flyPlan_.h);
    } else if (!takeoff) to.has = flyTurn(shape, qr, w).som;
    to.som = takeoff ? dTheta : to.has + flyShort_;
    if (toClip) to.som += wrapPi(pitchOf(endQ) - pitchOf(sim_->kinematics()) - to.som);
    to.som -= flyShort_;
    to.tw = wantTw;
    to.count = takeoff;
    to.exact = toClip && (takeoff || !twisting_);   // (a twist of the player's own goes on as it is)
    to.q = Quat::fromAxisAngle({0, 1, 0}, -flyShort_) * endQ;
    to.most = takeoff ? pd("kinWMax", 16.0) : 0;
    to.change = takeoff ? 1e9 : pd("lateSpin", 1.5) * (twistPicked_ <= 0 ? 1.0 : ball ? 1.8 : 1.5);   // in the air the spin can only change a little (more with a twist picked there: facing forward he lands further round, and he opens out of a tuck for it)
    const bool plain = std::fabs(wantTw) < 0.5 * kPi && !flyTwist_ && !twisting_ && qr.toMat()(1, 1) * to.q.toMat()(1, 1) > 0;
    // first guess: the clip's own spin, or what he brings along
    Turn turn;
    if (plain) turn = planeTurn(shape, qr, w, to);
    else if (air->hasRoot() && toFeet && !twisting_ && pd("clipTurn", 1.0) > 0) turn = clipTurn(shape, turns, s0, qr, w, to, twist);
    else if (takeoff && air->hasRoot()) {
        const Vec3 w0 = qr.toMat() * (air->rootQ.front().toMat().transpose() * qAngVel(air->rootQ[0], air->rootQ[1], air->duration / (air->rootQ.size() - 1)));
        turn = solveTurn(shape, qr, w, w0 * (air->duration / T), to);
    }
    // (a twist made late, as in a full-out, can also land square with no twist
    // at all: that counts as a miss too)
    auto wrongCount = [&](const Turn& u) { return takeoff && std::fabs(u.tw - wantTw) > kPi; };
    if (!plain && !turn.given && (turn.path.empty() || turn.off > 0.03 || wrongCount(turn))) {
        Vec3 w0 = w;
        if (takeoff && flyTwist_) { const Vec3 ax = qr.toMat().col(2); w0 += ax * (0.6 * wantTw / T - dot(w, ax)); }
        const Turn other = solveTurn(shape, qr, w, w0, to);
        if (turn.path.empty() || (wrongCount(turn) && !wrongCount(other)) || (wrongCount(turn) == wrongCount(other) && other.off < turn.off)) turn = other;
    }
    // (Picked late he can't turn as far as the pose he aims at, or not as
    // little: he comes down more or less upright than that, so also sooner or
    // later. How much is found by trying.)
    if (!takeoff && toFeet && !rising && pass < 7 && !turn.path.empty()) {
        const Quat end = turn.path.back();
        const double far = wrapPi(pitchOf(end) - pitchOf(to.q)), all = 2 * std::acos(std::min(1.0, std::fabs((end * qconj(to.q)).w)));
        if (std::fabs(far) > 0.015 && all < std::fabs(far) + 0.2) {
            const double slope = last && std::fabs(landAhead_ - last->ahead) > 1e-6 ? (far - last->far) / (landAhead_ - last->ahead) : -3.0;
            const double ahead = std::clamp(landAhead_ - far / std::min(slope, -1.0), pd("aheadLeast", -0.4), pd("aheadFar", 0.9));
            const Reached now{landAhead_, far};
            if (std::fabs(ahead - landAhead_) > 1e-4) { landAhead_ = ahead; planFlight(false, 0, pass + 1, &now); return; }
        }
    }
    // Too little height comes up short (Mads): he can't take off with more
    // somersault momentum than a tumbler of his size makes (L.y about the
    // COM, ~125 kg m2/s; a triple's tuck takeoff less). Where the plan needs
    // more, he flies the somersault that momentum gives and the plan aims at
    // that: he lands square but short, and the landing decides (a step, a
    // fall, or a short contact into the next element). Never so short that
    // the feet are not the first to touch down. (Leaving late, already falling
    // back, he turns more: a late press is low and over-rotated, not short.)
    if (takeoff && pd("LyMax", 125.0) > 0) {
        const Mat3 R0 = qr.toMat(), Iw = R0 * shape.I[0] * R0.transpose();
        const Vec3 L0 = R0 * shape.L[0];
        auto Ly = [&](const Vec3& w2) { return (Iw * w2).y + L0.y; };
        // (a straight full-full leaves with the arms still up and wide: a little more)
        const double can = pd("LyMax", real(cur_) == SkillId::FullFullLayout ? 131.0 : 125.0) * (real(cur_) == SkillId::Whip ? whipQuick_ : 1.0);
        const double most = can * (over ? 1 + pd("lateTurn", 0.35) * missed : 1.0), need = turn.given ? turn.Ly : Ly(turn.w);
        if (need > most && Iw.m[1][1] > 1e-6) {
            Vec3 wc = turn.w;
            wc.y += (most - need) / Iw.m[1][1];
            to.most = std::min(to.most > 0 ? to.most : 1e9, wc.y + 1e-3);
            const double got = turn.given ? to.som * most / need : (plain ? planeTurn(shape, qr, w, to) : flyTurn(shape, qr, wc)).som;
            // (a whip or a handspring is never so short that he can't land it)
            const bool basic = real(cur_) == SkillId::Whip || real(cur_) == SkillId::BackHandspring;
            const double more = std::min(to.som - got, pd("shortMost", basic ? 0.3 : 0.68) - flyShort_);
            if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
                std::fprintf(stderr, "   needs L.y %.0f, has %.0f: %.3f rev short\n", need, most, more / (2 * kPi));
            if (ownTime && pass < 2) { flySlow_ *= std::min(1.2, need / most); planFlight(true, lack, pass + 1); return; }
            if (more > 0.02 && pass < 2) { planFlight(true, lack + more, pass + 1); return; }
        }
    }
    sim_->place(com, qr, vcom, turn.w);
    // (a turn in the plane of the somersault also takes out what he leans aside,
    // which the momentum alone would not do: he follows it as it is)
    flyPlan_ = {t, T / (turn.path.size() - 1), turn.path, turn.given || plain};
    if (!sim_->freeJoints().empty()) flyPlan_.q.clear();
    flyT0_ = t; flyT_ = T; flyS0_ = s0;
    kinAirEnd_ = t + T;
    if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
        std::fprintf(stderr, "%s %s t=%.3f v=(%.2f %.2f) T=%.3f somersault %.3f (want %.3f) twist %.3f (clip %.3f), spin (%.2f %.2f %.2f) was (%.2f %.2f %.2f), %.1f deg off at the end, %d flights tried\n",
                     takeoff ? "kin" : "replanned", skillName(real(cur_)), t, vcom.x, vcom.z, T, turn.som / (2 * kPi), to.som / (2 * kPi), turn.tw / (2 * kPi), wantTw / (2 * kPi),
                     turn.w.x, turn.w.y, turn.w.z, w.x, w.y, w.z, deg(turn.off), turn.flights);
}

// ---------------------------------------------------------------------------
// The takeoff of a salto, by its timing. Mads 2026-12-23: how high he goes comes
// from the speed he has gained over the whips and from the timing that gives him
// the right angle and position. Too late is long and low; too early goes high and
// short, but the rotation dies out. In between there is a sweet spot.
//
// His speed is what there is to spend: it is turned up from along the track, and
// how far depends on where his feet are when he pushes off. Early they are still
// in front of him: he blocks hard, goes up steeply, and the floor stops his
// rotation. Late he has fallen back over them already: he goes off flat.

// The player presses along with the feet coming down, as he sees and hears them:
// on average a little before.
double PassController::beatOff(int n) const {
    if (n <= 0 || n >= (int)params_.size()) return 0;
    const Params& q = params_[n];
    if (const auto b = q.find("beat"); b != q.end()) return b->second - pd("beatBest", -0.03);
    // (or only a grade, from 1 for perfect to 0, and which way he missed)
    const auto g = q.find("punch"), d = q.find("punchDir");
    if (g == q.end()) return 0;
    const double miss = 1 - std::clamp(g->second, 0.0, 1.0);
    return d != q.end() && d->second > 0 ? 0.11 * miss : -0.25 * miss;
}

PassController::Takeoff PassController::takeoffAt(double off) const {
    off *= byLevel("beatCounts", 1.0, 0.55, 0.35) * (1 + pd("abBeat", 0.5) * (1 - able(athlete.technique, 0))) * on("airBeat", 1.0, 0.45);
    const double late = smooth01((off - pd("beatFree", 0.02)) / pd("beatLate", 0.1)), early = smooth01((-off - pd("beatFree", 0.02)) / pd("beatEarly", 0.2));
    Takeoff o;
    o.late = late;
    o.early = early;
    o.keep = 1 - pd("lateLoss", 0.03) * late;
    o.spin = 1 - pd("earlySpin", 0.32) * early;
    o.over = pd("lateOver", 0.2) * late - pd("earlyOver", 0.14) * early;
    o.snap = (1 - smooth01((off - pd("snapFree", 0.02)) / pd("snapOver", 0.035))) * (1 - smooth01((-off - pd("snapFree", 0.02)) / pd("snapOver", 0.035)));
    return o;
}

// ---------------------------------------------------------------------------
// A salto that is decided in the air (SkillId::Salto). Mads 2026-12-23: no key
// says beforehand which one it is. With nothing held he lays out and kills the
// rotation, a single. Tucked, piked or tight he turns faster for as long as the
// key is held: how many somersaults it becomes depends on how long, and on the
// height and the rotation his speed gives him. Letting go is the kick-out. He
// opens and stays open until his feet come down; nothing corrects the rotation
// any more, so how he lands is up to when he let go.

namespace {
// Where the poses of a shape come from: parts of the flights of the clips. He
// goes into it up to `in` and holds it between `in` and `hold`; the kick-out
// goes from `out` to `open`, he stays open up to `reach`, and reaches for the
// floor in the rest.
struct ShapeParts { SkillId clip; double in, hold; SkillId outClip; double out, open, reach; };
const ShapeParts& partsOf(Shape s) {
    static const ShapeParts tuck{SkillId::DoubleBackTuck, 0.38, 0.53, SkillId::DoubleBackTuck, 0.57, 0.77, 0.88};
    static const ShapeParts pike{SkillId::BackPike, 0.47, 0.58, SkillId::BackPike, 0.62, 0.86, 0.90};
    static const ShapeParts tight{SkillId::DoubleLayout, 0.38, 0.62, SkillId::BackLayout, 0.60, 0.77, 0.80};
    return s == Shape::Tuck ? tuck : s == Shape::Pike ? pike : tight;
}
const ClipPhase& airOf(SkillId s) {
    const auto c = clipFor2(-1, s);
    for (const auto& ph : c->phases) if (ph.kind == "air") return ph;
    return c->phases.back();
}
// How far he turns with the momentum L(x) about the cross axis, x seconds from
// now, by each step of the flight; twist(x) is how he is turned about his long
// axis then. No faster than `most` (rad/s).
std::vector<double> turnWith(const Simulator::FlightShape& shape, double most, const std::function<double(double)>& twist, const std::function<double(double)>& L) {
    const size_t n = (shape.I.size() - 1) / 2;
    std::vector<double> th(n + 1, 0.0);
    auto rate = [&](size_t i) {
        const double x = 0.5 * shape.h * i, tw = twist(x), twists = std::fabs(twist(x + 0.005) - tw) / 0.005;
        const Vec3 a{std::sin(tw), std::cos(tw), 0};
        return std::min(most - 0.13 * twists, (L(x) - dot(a, shape.L[i])) / dot(a, shape.I[i] * a));
    };
    double r0 = rate(0);
    for (size_t k = 0; k < n; ++k) {
        const double r2 = rate(2 * k + 2);
        th[k + 1] = th[k] + shape.h / 6 * (r0 + 4 * rate(2 * k + 1) + r2);
        r0 = r2;
    }
    return th;
}
// (2.95 a second, as in the tightest part of the filmed triple. In our own tucks
// 2.75: that fast looked insane to Mads, he is to go higher and turn slower.)
double fastest(Shape s) { return s == Shape::Tuck ? 17.3 : 18.6; }
}  // namespace

// The seconds until his feet are down when he comes down in direction q.
double PassController::fallTime(const LandTarget& goal, const Quat& q) const {
    const auto& st = sim_->state();
    double above = comAbove(sim_->body(), goal.pose, q);
    if (fly_.fall && !fallOver_) above = std::max(above, comAbove(sim_->body(), goal.pose, q, isHand));   // (short, his hands may be down before his feet)
    const double z = goal.comZ + above - comAbove(sim_->body(), goal.pose, goal.q), g = 9.81;
    return std::max(0.01, (st.vcom.z + std::sqrt(std::max(0.0, st.vcom.z * st.vcom.z + 2 * g * (st.com.z - z)))) / g);
}

// The direction from his ankles up to his shoulders, from the vertical (rad, + =
// the head along the track).
static double lineOf(const Body& body, const Pose& pose, const Quat& q) {
    const auto f = body.fk(pose);
    const Vec3 up = q.toMat() * (f.o[UpperArmL] + f.o[UpperArmR] - f.o[FootL] - f.o[FootR]);
    return std::atan2(up.x, up.z);
}

// The momentum he turns with in a shape: what the tucked or the straight double
// of the clips takes in the time that is left, as far as his size can make it.
// (`before`: how long he has turned in a tuck or a pike already, so he is that much further round;
// `twists`: as if the twist key were down.)
double PassController::momentumIn(Shape s, double before, bool twists) const {
    const double left = kinAirEnd_ - sim_->state().t, T = std::max(0.6, left + before);
    const double spin = takeoffAt(reports_.back().beat).spin * able(athlete.rotation, pd("abTurn", 0.88));
    const bool mat = pass_[cur_ + 1] == SkillId::Landing;
    // (on the air track he takes his time, except when he is up long enough for three)
    const double three = mat ? smooth01((kinAirEnd_ - reports_.back().tTakeoff - 1.42) / 0.06) : 0.0, slow = on("airTurn", 1.0, 0.92 + 0.08 * three);
    if (s == Shape::Tight) {
        // What it takes to come round twice when he lets go at the same moment
        // as ever, from what he has turned by now and the momentum he brings: out
        // of a takeoff made for it that is nearly what he left the floor with,
        // pressed only on the way it is more. (The less high he is the less of it
        // he got on the floor; and a second time hardly more than the first.)
        const double F = kinAirEnd_ - reports_.back().tTakeoff, since = F - left, best = pd("tightBest", 0.88) / slow, in = pd("shapeIn", 0.25);
        // (his inertia in the shape and out of it, fitted: he comes down onto the mat piked)
        const double tight = pd("tightI", mat ? 8.6 : 8.4), open = pd("openI", mat ? 8.85 : 9.4), most = pd("tightLMax", 120.0) - 60 * std::max(0.0, 1.07 - F);
        // (from his feet to his shoulders: the pelvis alone runs ahead in an arch
        // and lags in a pike)
        const Pose now = sim_->motor().pose(sim_->state().t);
        const Quat q = sim_->xstate().q;
        LandTarget goal;
        const double to = landTarget(goal) ? 4 * kPi + lineOf(sim_->body(), goal.pose, goal.q) : 4 * kPi;
        const double from = fly_.pitch + wrapPi(lineOf(sim_->body(), now, q) - pitchOf(q));
        const double hold = std::max(0.3, std::min(best, F - 0.25) - since), rest = std::max(0.25, F - std::min(best, F - 0.25));
        // (a flight of 1.1 to 1.3 s takes a little more when he has it from the floor on,
        // and a low one onto the mat: measured)
        const double more = pd("tightMore", 0.013) * smooth01((1.42 - F) / 0.2) * smooth01((F - 1.02) / 0.1) * std::max(0.0, 1 - since / 0.2)
                            + (mat ? pd("tightMoreMat", 0.012) * smooth01((1.25 - F) / 0.15) : 0.0);
        const double L = (1 + more) * (to - from - 0.5 * in * sim_->state().L.y / tight) / ((hold - 0.5 * in) / tight + pd("tightKeep", 0.82) * rest / open);
        return spin * std::clamp(L, 60.0, most);
    }
    // (a little less onto the mat, where he comes down piked: so it takes as long
    // as on the way; with less than about 1.2 s in the air as much more as he has
    // less time)
    const double quick = std::max(slow, on("shapeT", 1.2, 1.25) / T);
    // (out of the takeoff he is folded or tucked at once and needs less of it than
    // when he goes into it later, or with the arms wrapped for a twist)
    const double late = twists || twist_.held ? 1.0 : smooth01((fly_.t0 - reports_.back().tTakeoff) / 0.2);
    if (s == Shape::Pike) return spin * std::min(pd("pikeLMax", 82.0) + 8 * late, quick * (pd("pikeL", mat ? 65.0 : 65.5) * (1 - late) + pd("pikeLateL", mat ? 66.6 : 68.0) * late));
    const double F = kinAirEnd_ - reports_.back().tTakeoff, low = mat ? pd("tuckLow", 1.5) * smooth01((F - 1.16) / 0.08) * (1 - smooth01((F - 1.37) / 0.05)) : 0.0;   // (he pulls tighter there, see below)
    const double tuck = pd("tuckL", mat ? 60.0 - low : 59.2) * (1 - late) + pd("tuckLateL", mat ? 62.3 : 63.5) * late;
    return spin * std::min(pd("tuckLMax", 78.0), tuck * std::pow(quick, pd("tuckQuick", 1.15)));
}

// High enough for one more than the triple tuck and the double straight (0 to 1): only the
// last one, taken off on the beat and at full speed. He goes into the shape with more for it at
// once and then turns evenly: how long he holds it decides how many come out.
// Off a double mini the bed gives him the height, whenever he pressed.
double PassController::highUp() const {
    if (!fly_.last || reports_.empty()) return 0;
    return bed_ >= 0 ? smooth01((kinAirEnd_ - reports_.back().tTakeoff - pd("highFrom", 1.48)) / pd("highOver", 0.08)) : snap_;
}

// ... and how much longer than for a triple tuck he is up then (0 to 1: 0.2 s)
double PassController::longer() const { return reports_.empty() ? 0 : highUp() * smooth01((kinAirEnd_ - reports_.back().tTakeoff - pd("longFrom", 1.48)) / pd("longOver", 0.2)); }

// The longer he holds a tuck the tighter he pulls it, when it is the last one and
// he is up long enough for a triple: how far he has by `since` seconds after he
// went into it (0 to 1). Just high enough for three he needs all he has, and at
// once; higher up he takes his time over it and turns slower.
double PassController::tighter(double since) const {
    if (!fly_.last) return 0;
    const double F = kinAirEnd_ - reports_.back().tTakeoff, high = smooth01((F - pd("tuckEaseT", 1.36)) / pd("tuckEaseOver", 0.12));
    const double ease = pd("tuckEase", 0.88) * high * (1 - longer() * smooth01((since - pd("quadAt", 0.1)) / pd("quadIn", 0.25)));
    return smooth01((F - on("tuckPullT", 1.2, 1.42)) / 0.08) * (1 - ease) * smooth01((since - pd("tuckTighterAt", 0.55)) / (pd("tuckTighter", 0.3) + pd("tuckSlower", 0.35) * high));
}

// ... and so much momentum it brings him (on the way he pulls once more when it is
// too long for a double). A plain tuck begins with less than one with a twist, which has to
// make up for the time the twist takes. High enough for three he pulls most of that in, early,
// and then turns evenly and as quickly as after a full twist. (Without it he turned at 2.30
// against 2.47 somersaults a second: on easy he went on from a twisting triple in the middle of
// the pass, and fell out of nearly every plain one.)
double PassController::pulled(double since) const {
    if (fly_.fromBed) since += pd("quadAt", 0.1) + pd("quadIn", 0.25);   // (that too, what it takes for a quad)
    const double high = fly_.goes > 2 ? 0.0 : highUp();   // (tapped again and again it brings nothing more)
    // (straight he has it from the floor on and then turns evenly, whether two come out of it or
    // three: only the moment he lets go decides. Pressed later on the way he gets no more.)
    if (fly_.shape == Shape::Tight) return (fly_.fromBed ? pd("tightPullBed", 32.0) : pd("tightPull", 37.0)) * high * smooth01(since / pd("tightPullIn", 0.25)) * (1 - smooth01((fly_.t0 - reports_.back().tTakeoff - 0.1) / 0.25));
    if (fly_.shape == Shape::Pike) return pd("pikePull", 12.0) * high * smooth01((since - pd("quadAt", 0.1)) / pd("quadIn", 0.25));
    const double spare = fly_.spares * smooth01((since - pd("spareAt", 0.2)) / pd("spareIn", 0.4));
    return spare + (fly_.last ? pd("tuckPull", 4.0) * tighter(since + 0.1) + high * smooth01((since - pd("quadAt", 0.1)) / pd("quadIn", 0.25)) * ((pd("quadPull", 10.0) + (fly_.fromBed ? pd("quadPullBed", 1.8) : 0.0)) * longer() + (pd("fullPull", 12.0) - pd("fullPullLong", 7.0) * longer() - pd("quadPull", 10.0) * longer()) * wrapAt(twist_, fly_.t0 + since)) : pd("tuckPullOn", 5.0) * smooth01((since - 0.9) / 0.25));
}

// What he gets on top of it in a shape: that, and more when he pulls his arms in for a twist
double PassController::helpAt(double since) const {
    if (fly_.out) return 0;
    const double tapped = fly_.goes > 2 ? 1 - pd("tapHigh", 0.4) * highUp() : 1.0;   // (high up tapping would make a twisting triple of it: that takes a held key)
    return pulled(since) + (fly_.shape == Shape::Tuck ? (pd("twistPullTuck", 22.0) - fly_.makesUp) * tapped : pd("twistPull", 6.0)) * wrapAt(twist_, fly_.t0 + since) + fly_.blend * (1 - smooth01(since / 0.1));
}

// ... on the way there, `since` seconds after he went into the shape or out of it
double PassController::momentumAt(double since) const {
    return fly_.L0 + (fly_.L1 - fly_.L0) * smooth01(since / fly_.in) + helpAt(since);
}

// How far down he can take it for a single: he lays out and kills the rotation.
double PassController::killTo(double L) const { return (fly_.shape == Shape::Tight ? pd("killTight", 0.5) : pd("killMost", 0.5)) * L; }

// What is left of it after the kick-out for k somersaults, `since` seconds after
// he went into the shape. Laying out he lets the arms out wide and slows down
// more than by the shape alone (not out of a triple: there he needs all he has).
double PassController::momentumOut(double L, int k, double since) const {
    // (straight as well, when he has pulled for a third one)
    if (fly_.shape == Shape::Tight) return pd("tightKeep", 0.82) * (k >= 3 ? L : (1 - pd("tightKeepHigh", 0.25) * highUp()) * (L - pulled(since)));
    // (higher up he has longer to open: the slower he turns, the moment to let go stays nearly the same)
    const double F = kinAirEnd_ - reports_.back().tTakeoff, high = smooth01((F - pd("shapeT", 1.2)) / 0.25);
    return k == 2 ? (pd("tuckKeep", 0.8) - pd("tuckKeepHigh", 0.12) * high) * (L - pulled(since)) : L;
}

// ... with the arms in for a twist, as far as `wrap` says: as in the clips of the
// twisting doubles, straight, or tucked not quite so tight; for three twists and
// more (`tight`, 0 to 1) with the hands on the chest and the elbows by the ribs.
// [that one: the wrap of the Worlds film pulled as tight as the figure goes, from
// anim/shapes.py]
static Pose wrapped(Pose q, Shape s, double wrap, double tight = 0) {
    if (wrap <= 0) return q;
    Pose w = s == Shape::Tuck ? airOf(SkillId::FullFullTuck).at(0.45) : airOf(SkillId::FullFullLayout).at(0.4);
    if (s != Shape::Tuck && tight > 0) {
        Pose c = w;
        c[Lumbar] = {0.0175, 0, 0}; c[Thoracic] = {0.0349, 0, 0}; c[Neck] = {-0.0698, 0, 0};
        for (int side = 0; side < 2; ++side) {
            c[side ? ShoulderR : ShoulderL] = {0.2002, 0.2012, -0.5797};
            c[side ? ElbowR : ElbowL] = {2.4122, 0, -0.8965};
            c[side ? WristR : WristL] = {0.5972, 0, 0};
            c[side ? HipR : HipL] = {0.0524, 0, 0};
            c[side ? KneeR : KneeL] = {};
        }
        for (int j = 1; j < kNumSeg; ++j) w[j] = w[j] * (1 - tight) + c[j] * tight;
    }
    for (int j = 1; j < kNumSeg; ++j)
        if (j != AnkleL && j != AnkleR) q[j] = q[j] * (1 - wrap) + w[j] * wrap;
    return q;
}

// A tight pike: the legs straight, the trunk folded in over them with the back a
// little round, the head a forearm's length from the shins, the hands on the
// calves. [GUESS: the only filmed pike is a standing one (hips 99, lower back 31
// degrees); 9 degrees further in the hips, the hands put on the calves with
// anim/shapes.py. All the way in, chest on the thighs, looked wrong to Mads.]
static Pose closedPike(Pose q) {
    q[Lumbar] = {0.4712, 0, 0};
    q[Thoracic] = {0.1745, 0, 0};
    q[Neck] = {-0.1396, 0, 0};
    for (int side = 0; side < 2; ++side) {
        q[side ? HipR : HipL].x = 1.885;
        q[side ? KneeR : KneeL].x = 0.0524;
        q[side ? ShoulderR : ShoulderL] = {0.9617, 0.1431, -0.3368};
        q[side ? ElbowR : ElbowL] = {0.939, 0, -0.4119};
        q[side ? WristR : WristL] = {0.3979, 0, 0};
    }
    return q;
}

// Going for three he pulls his knees apart, as the triple filmed from the end of
// the track is done (2026 Worlds final, replay at 15.3 to 18.5 s: the knees 1.5 to
// 1.7 times the width of his shorts apart, 55 to 60 cm on this body): 56 cm between
// the knees, the feet 28 cm apart, the hands still on the shins, so the elbows go
// out as well. The hips are bent a little less, by as much as keeps the moment of
// inertia what it was: he turns over exactly as with the knees together. The
// numbers are anim/cowboy.py applied to the held tuck (the double's clip at 0.53).
static Pose kneesApart(Pose q, double w) {
    const double out = 0.5074, was = 0.1222;   // the hips out to the side: wide, and in the clips' tuck (rad)
    for (int side = 0; side < 2; ++side) {
        Vec3& hip = q[side ? HipR : HipL];
        const double s = w * std::clamp((out - hip.y) / (out - was), 0.0, 1.0);   // (as far as he is not wide already)
        hip += Vec3{-0.0701, 0.3853, 0.1073} * s;
        q[side ? ShoulderR : ShoulderL] += Vec3{-0.0949, 0.0956, 0.2178} * s;
        q[side ? ElbowR : ElbowL] += Vec3{-0.2322, 0, 0.2839} * s;
        q[side ? WristR : WristL] += Vec3{0.1374, 0, 0} * s;
    }
    return q;
}

Pose PassController::heldPose(double since, double wrap) const {
    const ShapeParts& p = partsOf(fly_.shape);
    const ClipPhase& a = airOf(p.clip);
    const double x = since / a.duration * (fly_.shape == Shape::Pike ? pd("pikeQuick", 1.3) : 1.0), in = std::max(0.0, p.in - fly_.s0), more = p.hold - p.in;
    Pose q = a.at(x < in ? fly_.s0 + x : p.in + more * (1 - std::exp(-(x - in) / (1.3 * more))));
    if (fly_.shape == Shape::Pike) {   // the longer he holds it the further he folds in toward his knees
        const double m = smooth01((since - pd("pikeFoldAt", 0.15)) / pd("pikeFoldIn", 0.4)), arms = smooth01((since - pd("pikeArmsAt", 0.15)) / pd("pikeArmsIn", 0.3));
        const Pose r = closedPike(q), b = a.at(std::min(fly_.s0 + x, pd("pikeArmsTo", 0.31)));
        for (int j = 1; j < kNumSeg; ++j) q[j] = q[j] * (1 - m) + r[j] * m;
        for (int j : {ShoulderL, ElbowL, WristL, ShoulderR, ElbowR, WristR}) q[j] = b[j] * (1 - arms) + r[j] * arms;
    }
    if (fly_.shape == Shape::Tuck) {   // high enough for three he tucks as in the triple: at once, and tighter and tighter
        const double m = tighter(since);
        if (m > 0) {
            const ClipPhase& three = airOf(SkillId::TripleBackTuck);
            const Pose r = three.at(std::min((since + fly_.s0 * a.duration) / three.duration, 0.72));
            for (int j = 1; j < kNumSeg; ++j) q[j] = q[j] * (1 - m) + r[j] * m;
        }
        if (fly_.last) {   // too late for a clean double he is going for three: knees apart
            const double F = kinAirEnd_ - reports_.back().tTakeoff;
            const double w = smooth01((F - pd("tuckPullT", 1.2)) / 0.08) * smooth01((since - pd("tuckWideAt", 0.66) + pd("tuckWideHigh", 0.08) * highUp()) / pd("tuckWideIn", 0.25));
            if (w > 0) q = kneesApart(q, w);
        }
    }
    return wrapped(q, fly_.shape, wrap);
}

// Out of the shape, `since` seconds after he left it (or the floor, where he was
// in none), T being the time from then to the landing. Late out of a shape he
// opens as in the clips of the doubles, early he lays out: as in the layout, with
// the arms down until it is time to reach for the floor.
Pose PassController::openPose(double since, double T, double wrap) const {
    const ClipPhase& lay = airOf(SkillId::BackLayout);
    const double tight = smooth01((twist_.rate - 14) / 8);   // (the faster he twists)
    if (fly_.shape == Shape::Open) return wrapped(lay.at(std::clamp(1 - (T - since) / std::max(T, lay.duration), 0.0, 1.0)), Shape::Open, wrap, tight);
    const Pose b = lay.at(std::clamp(1 - (T - since) / lay.duration, 0.48, 1.0));
    const double m = smooth01((T - pd("layOutFrom", 0.5)) / 0.3);
    if (m >= 1) return wrapped(b, Shape::Open, wrap, tight);
    Pose q;
    if (fly_.shape == Shape::Tight) {
        // the arms stay at his sides, and he pikes a little for the floor
        const ClipPhase& a = airOf(SkillId::DoubleLayout);
        q = a.at(std::clamp(1 - (T - since) / a.duration, 0.6, 1.0));
    } else {
        const ShapeParts& p = partsOf(fly_.shape);
        const ClipPhase& a = airOf(p.outClip);
        double open = (p.open - p.out) * a.duration / pd("kickQuick", 1.15), reach = (1 - p.reach) * a.duration;
        // (let go late he has no time to wait, and goes through it all the faster)
        if (const double all = open + reach + (p.reach - p.open) * a.duration; all > T) { open *= T / all; reach *= T / all; }
        const double at = since < open ? p.out + (p.open - p.out) * since / open
                        : since < T - reach ? p.open + (p.reach - p.open) * (since - open) / (T - reach - open)
                                            : p.reach + (1 - p.reach) * (since - T + reach) / reach;
        q = a.at(at);
        // (his hands let go to the sides and out of the way: in the clip they went down between his shins with them)
        const Pose r = a.at(std::max(at, p.open));
        for (int j : {ShoulderL, ElbowL, WristL, ShoulderR, ElbowR, WristR}) q[j] = r[j];
    }
    for (int j = 1; j < kNumSeg; ++j) q[j] = q[j] * (1 - m) + b[j] * m;
    return wrapped(q, Shape::Open, wrap, tight);
}

// The shape he goes by. He can't twist in a pike: with Shift he snaps out straight
// for it, and folds again when the twist is done.
Shape PassController::wanted() const {
    const bool twists = twist_.held || (twist_.on && sim_->state().t < twist_.end());
    return held_ == Shape::Pike && twists ? Shape::Open : held_;
}

// Another key is down or up, in the air or as he takes off.
void PassController::keysChanged() {
    const Shape s = wanted();
    const double t = sim_->state().t;
    if (decided_ && fly_.fall && kinAirEnd_ - t < pd("shapeLeast", 0.3) && t - fly_.opened >= pd("outTogether", 0.08)) { twist_.key = false; return; }   // (nothing helps him any more)
    const bool first = !fly_.on;
    if (first) {   // (nothing was held so far: he flies as a layout does)
        fly_.on = fly_.out = true;
        fly_.opened = reports_.back().tTakeoff;
    }
    if (s != Shape::Open && (fly_.out || s != fly_.shape) && kinAirEnd_ - sim_->state().t >= pd("shapeLeast", 0.3)) goInto(s);
    else if (s == Shape::Open && !fly_.out) kickOut();
    else if (twist_.key) fly_.out ? kickOut() : flyShape();
    else if (first) fly_.on = fly_.out = false;   // (too late for this one, it is for the next: he flies on as he does)
}

// He goes into a shape: from the floor, from another one, or again.
void PassController::goInto(Shape s) {
    const bool first = fly_.goes == 0;
    const double t = sim_->state().t, had = sim_->state().L.y;
    // Out of a shape, or into it again: his own momentum, without the help he had in it
    // or to land. It comes anew here, so it never adds up, however often he changes.
    // (Straight again he pulls only for what is missing to come round, see momentumIn.)
    const bool other = fly_.shape != Shape::Open && !(s == Shape::Tight && fly_.shape == s) && !(fly_.out && fly_.waits);   // (not when he has only opened for the twist, with the keys still down)
    const double own = !other ? had : fly_.out ? momentumAt(t - fly_.t0) * (1 - fly_.helped) : had - helpAt(t - fly_.t0);
    if (fly_.out || t - fly_.t0 >= pd("outTogether", 0.08)) ++fly_.goes;   // (the two keys of a pike are one)
    takeBack();
    lastShape_ = fly_;
    if (fly_.out) flyAs(SkillId::BackLayout);   // (what it is shows when he opens)
    fly_.out = fly_.waits = false;
    fly_.shape = s;
    twist_.even &= twist_.held && s == Shape::Tight;   // (Up again on the way through a Miller or a Killer: he goes for the somersault once more, and twists on as he does)
    fly_.t0 = t;
    fly_.fromBed = false;
    fly_.L0 = own;
    fly_.helped = fly_.blend = fly_.makesUp = fly_.spares = 0;
    // (what a slip of the finger has cost him he makes up for, but not with the arms in for a twist)
    const double* been = reports_.back().held;
    const double before = been[(int)Shape::Tuck] + been[(int)Shape::Pike], lost = before > 0 ? t - fly_.folded - before : 0;
    if (before == 0) fly_.folded = t;
    // (From the third time on he has nothing to add any more: no more than if he had held it all along)
    fly_.before = fly_.goes > 2 ? t - reports_.back().tTakeoff : before * (1 - smooth01(lost / 0.15));
    fly_.L1 = momentumIn(s, fly_.before);
    if (s == Shape::Tight && fly_.goes > 2) fly_.L1 = std::min(fly_.L1, own);
    if (s == Shape::Tuck && bed_ < 0) {   // (the last salto on the air track comes round as early without it)
        const double part = pd("spareAll", fly_.last ? on("spareLast", 0.6, 0.0) : 0.7);
        const double high = smooth01((kinAirEnd_ - reports_.back().tTakeoff - pd("spareFrom", 1.28)) / 0.06);
        fly_.spares = part * high * (momentumIn(s, fly_.before, true) - fly_.L1);
    }
    if (s == Shape::Tuck && before > 0) fly_.makesUp = std::clamp(fly_.L1 - momentumIn(s, before), 0.0, pd("twistPullTuck", 22.0));
    if (fly_.L1 < fly_.L0) { fly_.L1 += pd("tuckTakes", 0.3) * (fly_.L0 - fly_.L1); fly_.in = 0.12; }   // (out of the straight shape into a tuck: with more momentum than he would get there otherwise)
    else fly_.in = pd("shapeIn", 0.25);
    fly_.blend = had - fly_.L0 - helpAt(0);   // (from the pace he has into the new one)
    // Held as he leaves a trampoline he has it all from the bed, as on film: he turns on as fast as
    // he came out of it, and doesn't hang there first until the momentum is there.
    if (bed_ >= 0 && first && t - reports_.back().tTakeoff < 0.02) {
        fly_.L0 = fly_.L1;
        fly_.blend = 0;
        fly_.fromBed = true;
    } else if (bed_ >= 0 && first) fly_.in = std::min(fly_.in, 0.12);   // (just after it he gets there sooner than off the track)
    if (twist_.held) twist_.key = !twist_.even;   // (another shape, another pace)
    else if (twist_.on && std::fabs(std::remainder(twist_.to, 2 * kPi)) > 1) {   // (a half twist is for landing as he is: from here it takes a whole one)
        twist_.half = false;
        twist_.key = twist_.all = true;
        twist_.with = 0;
    }
    // (he goes into it from where in the clip he is nearest to the pose he has)
    const ShapeParts& p = partsOf(s);
    const ClipPhase& a = airOf(p.clip);
    const Pose now = sim_->motor().pose(t);
    double least = 1e9;
    for (int i = 0; i <= 16; ++i) {
        const double at = 0.5 * p.in * i / 16;
        const Pose q = a.at(at);
        double d = 0;
        for (int j : {Lumbar, HipL, HipR, KneeL, KneeR}) d += dot(q[j] - now[j], q[j] - now[j]);
        if (s != Shape::Pike) for (int j : {ShoulderL, ShoulderR}) d += dot(q[j] - now[j], q[j] - now[j]);   // (by the arms the hips would come in late, and all at once)
        if (d < least) { least = d; fly_.s0 = at; }
    }
    flyShape();
}

// He goes into a shape after all: the pass goes on as it was before he let go.
void PassController::takeBack() {
    if (!decided_) return;
    decided_ = false;
    fly_.fall = 0; fly_.falls = false;
    fly_.ahead = fly_.late = fly_.extra = fly_.from = 0;
    fallOver_ = false;
    flyMiss_ = flyShort_ = 0;
    const size_t n = cur_ + 1;
    const bool same = pass_ == after_.pass && variant_ == after_.variant && free_ == after_.free && overrides_ == after_.overrides;
    if (same) {
        flyAs(before_.variant[cur_]);
        pass_ = before_.pass; variant_ = before_.variant; free_ = before_.free; overrides_ = before_.overrides;
        params_.resize(pass_.size());
    }
    else if (after_.exitKind > 0 && n + 1 < pass_.size() && pass_[n] == SkillId::BackHandspring) {   // (picked since then, for after the handspring he doesn't need any more)
        pass_.erase(pass_.begin() + n); variant_.erase(variant_.begin() + n); free_.erase(free_.begin() + n);
        params_.erase(params_.begin() + n); overrides_.erase(overrides_.begin() + n);
    }
    exitIdx_ = before_.exitIdx; exitKind_ = before_.exitKind;
    for (size_t i = n; i < pass_.size(); ++i) params_[i] = buildParams((int)i, overrides_[i]);
    sim_->setOnLandingMat(pass_[n] == SkillId::Landing);
    LandTarget goal;
    landAhead_ = aheadFor((int)n, sim_->state().vcom.x) + fly_.further;
    if (landTarget(goal)) kinAirEnd_ = sim_->state().t + fallTime(goal, goal.q);   // (short, or falling, he would have come down later)
}

// He lets go of the shape (or it is high time to get his feet under him), or of
// Shift, or that goes down while he is in no shape. With Shift held he goes on
// straight with the arms in: he twists faster, and the somersault slows down.
void PassController::kickOut(bool forced) {
    const double t = sim_->state().t;
    // (What he is on his way to: Shift let go a little later makes no fall of a landing, and no
    // other one of a fall. He has been slowed down or pushed on for it already)
    const bool going = decided_ && t - fly_.opened > 0.002;
    const Outcome plan{(int)std::lround(skillSomersaults(real(cur_))), fly_.late, 0, reports_.back().came, fly_.fall != 0};
    if (going && forced && plan.fall) { twist_.held = false; return; }
    takeBack();
    // (the two keys of a pike never come up at once: for a moment that is a tuck.
    // He lets go of the shape he was in before)
    if (!fly_.out && !lastShape_.out && t - fly_.t0 < pd("outTogether", 0.08)) {
        const double pitch = fly_.pitch;
        const int goes = fly_.goes;
        fly_ = lastShape_;
        fly_.pitch = pitch;
        fly_.goes = goes;
        lastShape_.out = true;
    }
    landAhead_ = aheadFor(cur_ + 1, sim_->state().vcom.x) + fly_.further;
    fly_.due = landTarget(fly_.goal) ? t + fallTime(fly_.goal, fly_.goal.q) : 0;
    const bool was = fly_.out, on = forced && was;   // (on: he never let go of Shift)
    const bool together = t - twist_.last < pd("outTogether", 0.08);
    if (!was && twist_.held) { twist_.with = twist_.to; twist_.last = t; twist_.key = true; twist_.all = forced; }
    else if (!was && twist_.on && together) twist_.key = twist_.all = true;   // (Shift went up just before)
    if (!was) twist_.even = twist_.held && !forced && fly_.shape == Shape::Tight && (twist_.even || t - fly_.t0 >= pd("evenLeast", 0.15));
    if (forced && twist_.held) { twist_.held = false; twist_.key = true; }
    twist_ = planTwist(twist_, t, kinAirEnd_ - t, twistFast(true));
    twist_.held &= twist_.on;   // (no time left to begin with it)
    const bool spins = twist_.held;
    Outcome o;
    if (!was && !spins) o = outcome(t, forced);
    const double since = t - fly_.t0;
    if (!was) fly_.helped = helpAt(since) / std::max(1.0, sim_->state().L.y);
    const double extra = !was && fly_.shape == Shape::Tight ? pulled(since) : 0;   // (he lets go of what he had on top for a third somersault)
    if (!was) fly_.Lheld = std::max(sim_->state().L.y - extra, std::min(fly_.L1, pd("evenMost", 120.0)));
    fly_.L0 = fly_.L1 = sim_->state().L.y;
    fly_.in = 0.2;
    if (!was) { fly_.opened = t; fly_.Lopen = momentumOut(fly_.L0, spins ? 2 : o.k, since); }
    fly_.L1 = std::min(fly_.L0, fly_.Lopen);
    if (!was && spins && fly_.shape == Shape::Tight) { fly_.L1 = (pd("spinKeep", 0.57) - pd("spinKeepHigh", 0.2) * std::min(1.0, 2.5 * longer())) * (fly_.L0 - extra);   // (with more time he slows down more: Up just tapped stays a single)
        fly_.in = pd("spinIn", 0.6); }
    if (!was && twist_.even && fly_.t0 - reports_.back().tTakeoff < 0.1) fly_.straight = offBy(2, kinAirEnd_ - pd("autoOut", 0.18));
    const Law l = twist_.even ? evenLaw(twist_, fly_.L0, {fly_.L1, fly_.in}) : Law{fly_.L1, fly_.in};
    fly_.L1 = l.L1; fly_.in = l.in;
    fly_.t0 = t;
    fly_.out = true;
    fly_.waits = !forced && held_ != Shape::Open;
    // (the last key let go just after the others: that is all one kick-out)
    if (was && !spins && !on && fly_.shape != Shape::Open && t - fly_.opened < pd("outTogether", 0.08)) o = outcome(t);
    else if (was || spins) o = outcomeOpen(twist_, fly_.L0, l);
    if (going && o.fall) o = plan;
    if (on && o.came == 0) o.late = std::max(o.late, 0.9 * window("outLate", 0.09, 0.13, 0.16));
    fly_.late = o.late;
    auto& r = reports_.back();
    r.shape = countsAs(r, fly_.shape);
    const bool tap = !was && r.held[(int)r.shape] < 0.15;
    flyAs(o.k == 1 && tap ? SkillId::BackLayout : shapeAs(o.k == 1 ? r.shape : fly_.shape, o.k));
    // How he comes down. A little off he lands all the same. Further off he
    // is short (feet too far in front of him: a high, wobbly whip follows) or
    // over-rotated (that throws him into a back handspring). Any more is a fall.
    const int n = cur_ + 1;
    const bool mat = pass_[n] == SkillId::Landing, bed = ontoBed();   // (off a trampoline he goes up again all the same)
    const double clean = o.late < 0 ? window("outEarly", 0.07, 0.11, 0.14) : window("outLate", 0.09, 0.13, 0.16), saved = o.late < 0 ? window("outShort", 0.17, 0.26, 0.3) : window("outOver", 0.19, 0.28, 0.32);
    const double off = o.came == 0 ? std::min(1.0, std::fabs(o.late) / clean)
                     : l.lacks > 0 ? std::min(1.0, l.lacks / 0.2)
                                   : std::clamp((std::fabs(o.late) - clean) / (saved - clean), 0.0, 1.0);   // 0 to 1
    r.kickOut = o.late;
    r.came = o.came;
    const auto log = [&](const char* how) {
        if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
            std::fprintf(stderr, "kick-out t=%.3f, %.3f s to go: %s, %+.3f s off, %+.2f rad by himself, %s%s\n", t, kinAirEnd_ - t, skillName(real(cur_)), o.late, o.off, how, spins ? " (Shift held)" : "");
    };
    flyMiss_ = flyShort_ = 0;
    before_ = plans();
    decided_ = true;
    if (!o.fall) {
        const int sign = o.late < 0 ? -1 : 1;
        if (mat) flyShort_ = o.came == 0 ? -0.11 * sign * off : -o.came * (0.13 + 0.2 * off);
        else {
            fly_.ahead = o.came == 0 ? 0.14 * sign * off : 0.12 * o.came * off;
            if (o.came != 0 && !bed) {
                exitIdx_ = cur_; exitKind_ = o.came;
                pass_[n] = variant_[n] = o.came > 0 ? SkillId::BackHandspring : SkillId::Whip;
                free_[n] = 0;
            }
            if (skillSomersaults(real(n)) == 0 && fly_.shape != Shape::Open) overrides_[n]["punch"] = o.came == 0 ? 1 - 0.5 * off : 0.5;
            for (int i = n; i < (int)pass_.size(); ++i) params_[i] = buildParams(i, overrides_[i]);
        }
        log(o.came == 0 ? "clean" : o.came < 0 ? "short" : "over");
        flyShape();
        after_ = plans();
        // (let go late his legs stay in, and he turns further by himself than he was reckoned to: flyShape)
        const double needs = o.came < 0 ? fly_.extra : -fly_.extra, late = 1 - smooth01((kinAirEnd_ - t - 0.3) / 0.15);
        if (o.came == 0 || needs < (o.came < 0 ? pd("spurMost", 3.0) : pd("brakeMost", 5.0)) + 1.5 + 2 * late) {
            // Over-rotated he goes on turning, and comes down leaning back, on the way into
            // the handspring already (as far as that takes no push).
            if (!mat && !bed && o.came > 0) {
                for (double from = this->on("overFrom", 0.6, 0.4);; from -= 0.15) {
                    fly_.from = from > 0.01 ? from : 0.0;
                    flyShape();
                    if (fly_.from == 0 || fly_.extra <= 0) break;
                }
                after_ = plans();
            }
            return;
        }
        // (so late, with so little time left, he can't get his feet under him)
    }
    log("a fall");
    fly_.ahead = 0;
    flyShort_ = 0;
    fly_.fall = o.came;   // (he comes down as the fall begins)
    fallOver_ = o.came > 0;
    if (exitIdx_ == cur_) { exitIdx_ = -1; exitKind_ = 0; }
    if (!mat) {
        pass_.resize(n + 1); variant_.resize(n + 1); free_.resize(n + 1); params_.resize(n + 1); overrides_.resize(n + 1);
        pass_[n] = variant_[n] = SkillId::Landing;
        free_[n] = 0;
        overrides_[n].clear();
        params_[n] = buildParams(n, {});
        sim_->setOnLandingMat(true);
    }
    flyShape();
    after_ = plans();
}

// The twist: its angle (rad since the takeoff) and rate at the time t, as planned.
double PassController::twistAt(const AirTwist& w, double t, double* rate) {
    auto sum = [](double u) { return u * u * u * (1 - 0.5 * u); };   // of smooth01 up to u
    double x = t - w.t0, a = w.from, v = 0;
    if (!w.on) a = 0;
    else if (x <= 0) { v = w.r0; a += w.r0 * x; }
    else if (x < w.in) { v = w.r0 + (w.rate - w.r0) * smooth01(x / w.in); a += w.r0 * x + (w.rate - w.r0) * w.in * sum(x / w.in); }
    else if ((x -= w.in) < w.run) { v = w.rate; a += 0.5 * (w.r0 + w.rate) * w.in + w.rate * x; }
    else if ((x -= w.run) < w.out) { v = w.rate * (1 - smooth01(x / w.out)); a = w.to - w.rate * w.out * (0.5 - x / w.out + sum(x / w.out)); }
    else a = w.to;
    if (rate) *rate = v;
    return a;
}

// How fast he twists (rad/s): in the tight shape about once per somersault, in the
// tuck not much more than that; straight with nothing but Shift held as fast as
// he can, and the more he dares the higher he is up. (Closing and opening again and
// again he doesn't get to that.)
double PassController::twistFast(bool open) const {
    open &= fly_.goes < 3;
    const double F = kinAirEnd_ - reports_.back().tTakeoff, can = able(athlete.rotation, open ? pd("abTwistFast", 0.7) : pd("abTwist", 0.85)) * on("airTurn", 1.0, 0.92);
    if (open) return can * (pd("spinFast", 21.0) + pd("spinFaster", 6.5) * std::clamp((F - 1.08) / 0.24, 0.0, 1.0));
    if (fly_.shape == Shape::Tight) return can * std::max(pd("twistTight", 12.2), 4 * kPi / (F - 0.26));
    return can * pd("twistTuck", 14.5);
}

// Plans the twist anew from t on, with T s to the landing. Held, for as many whole
// turns as he can finish at that pace; let go, to the end of the one he is in, or
// let go at the kick-out as many as he was going to do. The turns are done a little
// before he lands.
PassController::AirTwist PassController::planTwist(AirTwist w, double t, double T, double fast) const {
    const double turn = 2 * kPi;
    const bool key = w.key;
    const bool all = w.all && !w.held;
    w.key = w.all = false;
    if (!key || (!w.held && (!w.on || (w.ends(t) && !all)))) return w;   // (it goes on as planned)
    if (!w.on) {
        w.on = true;
        w.t0 = w.since = t;
        w.in = w.run = w.out = w.to = w.inBy = 0;
        if (!w.off) w.from = w.r0 = 0;
    }
    const AirTwist was = w;
    const double going = w.to;
    double r0 = 0;
    // (straight on after Up in a double: the turns are spread over the time that is
    // left, and done a little earlier, as in the filmed doubles with three twists)
    const double fourth = w.even ? pd("evenFour", 0.92) - pd("evenFourHigh", 0.15) * longer() : 1.0;   // (the fourth one only when it takes less than his fastest, with more time still less: Up let go late stays a Miller)
    const double made = twistAt(w, t, &r0), end = T - std::min(w.even ? pd("evenDone", 0.1) + pd("evenHigh", 0.05) * longer() : pd("twistDone", 0.06), 0.3 * T);
    const bool still = r0 < 1.0;   // he doesn't twist yet
    // (a fast twist slows down only bit by bit when he goes for the somersault again)
    const double out = std::min(0.13, 0.3 * end), in = std::min(still ? pd("twistIn", 0.2) : w.held && r0 > 1.2 * fast ? pd("twistSlows", 0.35) : w.even && w.held ? pd("evenIn", 0.2) : 0.12, 0.35 * end);
    // the rate that takes him to the angle `to` just in time
    auto needs = [&](double to) { return (to - made - 0.5 * r0 * in) / std::max(0.02, end - 0.5 * in - 0.5 * out); };
    double to = turn * std::max(1.0, std::ceil((made + 0.045 * r0) / turn - 1e-6));   // the first turn he can stop at
    if (to < made + 0.1 && still) to += turn;
    if (w.half && made + 0.5 * r0 * out < 0.55 * turn) to = 0.5 * turn;
    // (in a shape a little faster if that makes two of it: Shift often goes down only just after the takeoff)
    const double hurry = fly_.on && !fly_.out && fly_.shape != Shape::Pike ? pd("twistHurry", 1.18) : 1.0;
    const double most = w.off && wanted() != Shape::Open ? (fly_.shape == Shape::Tuck && highUp() > 0 ? 3.0 : 2.0) : pd("twistMost", 4.0);   // (off the floor he gets round quicker: that is no third one in a shape, unless he is tucked and up long enough for a full-full-full)
    if (w.held) while (to < (most - 0.5) * turn && needs(to + turn) <= fast * (to < 1.5 * turn ? hurry : to > 2.5 * turn ? fourth : 1.0)) to += turn;
    if (w.even && w.held && going > to + 0.1 && needs(going) <= pd("evenKeeps", 1.1) * fast) to = going;   // (as many as he was going for)
    if (all && w.with > to + 0.1 && w.with - made < 1.25 * turn && needs(w.with) <= 1.25 * std::max(fast, r0)) to = w.with;
    const bool set = w.off && going == 0;   // (off the floor with it: that is one turn at least)
    const double can = std::max(fast, r0), quickest = still ? std::max(can, std::min(1.25 * can, pd("lateStart", 27.0))) : 1.05 * can;
    if (!set && needs(to) > quickest) {   // no time left for it: he doesn't begin (straight he may still, that goes faster), or it runs out as planned
        w.on = made >= 0.1 || !still;
        return w;
    }
    w.in = in; w.out = out;
    w.t0 = t; w.from = made; w.r0 = r0; w.to = to;
    // As fast as he can, not as slowly as it would do; but no jerk for a rest of a turn
    // (spread evenly: just as fast as it takes, and let go he goes on at the pace he has.
    // Out of a shape with both keys at once: done at four fifths of the flight, as filmed)
    const double left = to - made, pace = std::min(r0, fast), F = kinAirEnd_ - reports_.back().tTakeoff;
    const double filmed = (left - 0.5 * r0 * in) / std::max(0.02, T - pd("twistFifth", 0.2) * F - 0.5 * in - 0.5 * out);
    // (Shift let go in such a double: he opens a little and twists more slowly, down to 0.6 of
    // it, to be done with the last turn at 0.86 of the flight or nearly, as filmed)
    const double easy = std::clamp((left - 0.5 * r0 * in) / std::max(0.02, T - pd("evenLast", 0.14) * F - 0.5 * in - 0.5 * out), pd("evenEase", 0.6) * pace, pace);
    const double quick = std::max(needs(to), w.even ? (w.held ? 0.0 : easy) : w.held ? 0.85 * fast : all && held_ == Shape::Open ? std::clamp(filmed, pace, std::max(pace, 0.75 * fast)) : std::max(0.75 * fast, pace));
    w.rate = quick;
    w.run = (left - 0.5 * (r0 + quick) * w.in - 0.5 * quick * w.out) / quick;
    if (w.run < 0) {   // (nearly there: he turns more slowly from now on, or just lets it run out)
        w.run = 0;
        w.rate = (left - 0.5 * r0 * w.in) / (0.5 * (w.in + w.out));
        if (w.rate < 0) { w.in = 0; w.rate = r0; w.out = 2 * left / r0; }
        w.ease = 0;
    }
    else w.ease = w.even && !w.held && pace > 0 ? std::max(0.0, 1 - quick / pace) : 0.0;
    // (as many turns as before, and only less time to slow down in: he stays with what he was doing)
    if (going > 0 && std::fabs(w.to - going) < 0.1 && w.out < was.out - 0.005 && was.end() < t + T - 0.02) return was;
    return w;
}

double PassController::wrapAt(const AirTwist& w, double t) const {
    if (!w.on) return 0;
    return (w.inBy + (1 - w.inBy) * smooth01((t - w.since) / pd("wrapIn", 0.18))) * (1 - w.ease * smooth01((t - w.t0) / std::max(0.12, w.in))) * (1 - smooth01((t - (w.end() - w.out - 0.02)) / pd("wrapOut", 0.2)));
}

// Shift let go now was only a tap, before the mat and in a single: a half twist, facing forward.
bool PassController::tapped(double t) const {
    return twist_.from == 0 && t - twist_.since < pd("holdTap", 0.13) && pass_[cur_ + 1] == SkillId::Landing && held_ == Shape::Open && (!fly_.on || (fly_.out && skillSomersaults(real(cur_)) == 1));
}

// Shift goes down or is let go.
void PassController::airTwist(bool down) {
    AirTwist& w = twist_;
    const double t = sim_->state().t, left = kinAirEnd_ - t;
    if (w.held == down || (down && left < pd("twistLeast", 0.2))) return;
    if (down) {
        AirTwist n = w;
        if (n.on && n.ends(t)) { n.inBy = wrapAt(w, t); n.since = t; }   // (the arms come in again from where they are by now)
        n.held = n.key = true;
        const bool open = !fly_.on || fly_.out || fly_.shape == Shape::Pike;
        if (open && planTwist(n, t, left, twistFast(true)).to <= w.to) return;   // (no time for another turn)
        w = n;
        if (fly_.on && !fly_.out && (fly_.shape == Shape::Tuck || fly_.shape == Shape::Pike) && t - fly_.t0 < 0.15) {   // (whichever finger was first)
            fly_.L1 = std::max(fly_.L1, momentumIn(fly_.shape, fly_.before));
            fly_.spares = 0;
        }
    } else {
        const bool shape = fly_.on && !fly_.out;
        if (shape) { w.with = w.to; w.last = t; }
        else { w.all = t - w.last < pd("outTogether", 0.08); w.even &= !w.all; }   // (whichever finger was first)
        w.half = tapped(t);
        w.held = false;
        if (w.ends(t)) {   // (it runs out already; but with a fall ahead the last key let go with the others is all one kick-out)
            if (decided_ && fly_.fall && t - fly_.opened < pd("outTogether", 0.08)) kickOut();
            return;
        }
        w.key = true;
    }
    keysChanged();
}

// The element with its twist: how many turns, and how many of them in the first
// somersault. (More than there are elements for: the one that comes nearest.)
SkillId PassController::twisted(SkillId id, double first) const {
    const double n = twist_.on ? twist_.to / (2 * kPi) : 0.0, som = skillSomersaults(id);
    if (n < 0.25 || som >= 3) return id;
    if (som == 1) return n < 0.75 ? SkillId::HalfTwist : n < 1.5 ? SkillId::FullTwist : SkillId::DoubleFull;
    const bool tight = fly_.shape == Shape::Tight, in = first >= 0.5;
    if (n < 1.5) return tight ? (in ? SkillId::FullInLayout : SkillId::FullOutLayout) : in ? SkillId::FullInTuck : SkillId::FullOutTuck;
    return tight ? (n < 2.5 ? SkillId::FullFullLayout : SkillId::Miller) : SkillId::FullFullTuck;
}

std::string saltoName(const SkillReport& r) {
    if (r.id == SkillId::FrontSalto) return frontName(std::max(1, (int)std::lround(r.somersault)), (int)std::lround(2 * r.twist), r.shape);
    const int som = std::max(1, (int)std::lround(skillSomersaults(r.id)));
    const double half = std::round(std::fabs(r.twist) * 2) / 2, first = std::round(r.twistFirst);
    const int n = (int)std::lround(half);
    const Shape s = countsAs(r, som > 1 ? r.shape : Shape::Open);   // (let go of after a tap it was none)
    const std::string how = s == Shape::Tuck ? " (tuck)" : s == Shape::Pike ? " (pike)" : som > 1 ? " (straight)" : "";
    if (som == 1) {
        if (half == 0.5) return "Half twist";
        if (n == 0) return s == Shape::Tuck ? "Back tuck" : s == Shape::Pike ? "Back pike" : "Back layout";
        static const char* fulls[] = {"Full twist", "Double full", "Triple full", "Quad full"};
        return fulls[std::min(n, 4) - 1] + (s == Shape::Tuck && n == 1 ? how : std::string());
    }
    if (som == 2) {
        if (n == 0) return s == Shape::Tuck ? "Double back tuck" : s == Shape::Pike ? "Double back pike" : "Double layout";
        if (n == 1) return (first >= 1 ? "Full-in" : "Full-out") + how;
        if (n == 2) return (first >= 2 ? "Double full-in" : first < 1 ? "Double full-out" : "Full-full") + how;
        return (n == 3 ? "Miller" : "Killer") + (s == Shape::Tuck || s == Shape::Pike ? how : std::string());
    }
    if (som == 3 && n == 3 && first == 1) return "Full-full-full" + how;   // (one in each)
    static const char* more[] = {"", ", full twist", ", double full", ", triple full", ", quad full"};
    return std::string(som == 3 ? "Triple " : "Quadruple ") + (s == Shape::Pike ? "back pike" : s == Shape::Tuck ? "back tuck" : "layout") + more[std::min(n, 4)];
}

// How far round he comes down out of the shape from the moment t1 on, T1 seconds
// before the landing: with the momentum L now and four ways it goes on.
PassController::Lands PassController::comesRound(Simulator& s2, const LandTarget& goal, double t1, double T1, double pitch, double opened, const AirTwist& w, double L, const Law (&to)[4]) const {
    s2.setTime(t1);
    flyPoses(s2.motor(), t1, T1, std::max(4, (int)std::ceil(T1 / 0.025) + 1), [&](double y) { return openPose(t1 + y - opened, t1 + T1 - opened, wrapAt(w, t1 + y)); }, &goal, false);
    const auto shape = s2.flightShape(T1, std::max(2, (int)std::ceil(T1 / 0.03)));
    const double faces = splitTurn(goal.q).twist;
    Lands r;
    for (int i = 0; i < 4; ++i)
        r.by[i] = pitch + turnWith(shape, fastest(fly_.shape), [&](double y) { return faces + twistAt(w, t1 + y); }, [&](double y) { return L + (to[i].L1 - L) * smooth01(y / to[i].in); }).back();
    return r;
}

// Plans the rest of such a flight from here: the poses of the shape he is in, or
// open, and how he turns with them.
void PassController::flyShape() {
    LandTarget goal;
    const double t = sim_->state().t;
    const Vec3 vcom = sim_->state().vcom;
    const Quat qr = sim_->xstate().q;
    landAhead_ = fly_.fall ? 0.0 : aheadFor(cur_ + 1, vcom.x) + fly_.further + (fly_.out ? fly_.ahead : 0.0);
    if (!landTarget(goal)) return;
    if (fly_.fall && !fallOver_) for (int j : {ShoulderL, ShoulderR}) goal.pose[j].x += std::max(0.0, flyShort_);   // (as much further down with his head, he reaches for the floor all the same)
    const Quat endQ = Quat::fromAxisAngle({0, 1, 0}, -flyShort_) * goal.q;
    const double T = fallTime(goal, endQ), t0 = fly_.t0, opened = fly_.opened;
    twist_ = planTwist(twist_, t, T, twistFast(fly_.out));
    const AirTwist w = twist_;
    clipAirPlaying_ = flyToClip_ = true;
    const int n = std::max(4, (int)std::ceil(T / 0.0125) + 1);
    if (fly_.out) {
        // Let go late he has no time to open all the way and to bend again for the
        // floor: legs and back go from the shape straight to how he lands. So it is
        // in the triple as filmed: 0.30 s before the landing the knees go from 124
        // to 23 degrees and are never straight, quicker at first (power 0.8).
        const Pose now = sim_->motor().pose(t);
        const double late = 1 - smooth01((T - 0.3) / 0.15);
        flyPoses(sim_->motor(), t, T, n, [&](double x) {
            Pose q = openPose(t + x - opened, t + T - opened, wrapAt(w, t + x));
            const double u = smooth01(std::pow(x / T, 0.8));
            for (int j = 1; j < kNumSeg; ++j)
                if (j < Neck || j > WristR) q[j] += (now[j] + (goal.pose[j] - now[j]) * u - q[j]) * late;
            return q;
        }, &goal, false);
    }
    else flyPoses(sim_->motor(), t, T, n, [&](double x) { return heldPose(t + x - t0, wrapAt(w, t + x)); }, &goal, false);
    const auto shape = sim_->flightShape(T, std::max(1, (int)std::ceil(T / 0.01)));
    // the way he turns: the somersault as worked out; what he leans or faces
    // aside goes over into the direction he comes down in; twisting he leans
    // to the side as far as it takes to twist with the momentum he has
    const Turned a = splitTurn(qr), b = splitTurn(endQ);
    const double aside = wrapPi(a.twist - b.twist - twistAt(w, t) + w.to);
    auto fades = [&](double x) { return 1 - smooth01(x / T); };
    auto turn = [&](double x) { return b.twist + twistAt(w, t + x) - w.to + aside * fades(x); };
    const double leans = std::min(pd("twistLean", 0.3), 0.9 * w.rate / std::max(20.0, momentumAt(t + 0.5 * T - t0)));
    auto tilt = [&](double x) { return -leans * wrapAt(w, t + x); };
    std::vector<double> turned = turnWith(shape, fastest(fly_.shape), turn, [&](double x) { return momentumAt(t + x - t0); });
    if (fly_.out) {
        // What is still missing to the direction he comes down in, or too much
        // of it, goes evenly into the time that is left.
        const double want = pitchOf(endQ) + 2 * kPi * skillSomersaults(real(cur_)) - fly_.pitch;
        const std::vector<double> none = turnWith(shape, 1e9, turn, [](double) { return 0.0; }), one = turnWith(shape, 1e9, turn, [](double x) { return smooth01(x / 0.15); });
        const double by = one.back() - none.back(), more = (want - turned.back()) / by;
        if (fly_.fall && !fly_.falls) {
            // Too far off to land: he comes down as the fall begins only as far as
            // he gets there by himself, and shorter or further round if not.
            const double kill = skillSomersaults(real(cur_)) == 1 ? std::min(0.0, killTo(fly_.L0) - fly_.L1) : 0.0;
            fly_.falls = true;
            flyShort_ = std::clamp((more - std::clamp(more, kill, 0.0)) * by, -pd("fallMore", 0.7), pd("fallLess", 0.3));
            flyShape();
            return;
        }
        fly_.extra = more * by / T;
        if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
            std::fprintf(stderr, "   T=%.3f: %.3f rev to go, turns %.3f by itself, momentum %.1f to %.1f and %+.1f (%+.1f rad/s)%s\n", T, want / (2 * kPi), turned.back() / (2 * kPi), fly_.L0, fly_.L1, more, fly_.extra, fly_.fall ? " to a fall" : "");
        if (momentumAt(t + T - t0) + more > 0) for (size_t i = 0; i < turned.size(); ++i) turned[i] += more * (one[i] - none[i]);
        else {
            // (so far over that he would turn back at the end: he stops at once instead,
            // and comes in with what is left)
            auto stops = [&](double L) { return turnWith(shape, 1e9, turn, [&](double x) { const double u = smooth01(x / 0.1); return momentumAt(t + x - t0) * (1 - u) + L * u; }); };
            const std::vector<double> a = stops(0), b = stops(1);
            const double L = (want - a.back()) / (b.back() - a.back());
            for (size_t i = 0; i < turned.size(); ++i) turned[i] = a[i] + L * (b[i] - a[i]);
        }
    } else findKickOut(goal, T, turned);
    const double lean0 = a.lean - tilt(0), h = T / (turned.size() - 1);
    std::vector<Quat> path;
    double first = fly_.pitch >= 2 * kPi ? reports_.back().twistFirst : w.to / (2 * kPi);   // the twists he has made after one somersault
    for (size_t i = 0; i < turned.size(); ++i) {
        const double x = h * i;
        path.push_back(joinTurn({a.som + turned[i], b.lean + (lean0 - b.lean) * fades(x) + tilt(x), turn(x)}));
        if (fly_.pitch + turned[i] < 2 * kPi) first = twistAt(w, t + x) / (2 * kPi);
    }
    if (fly_.out && w.on) {
        const SkillId id = twisted(shapeAs(fly_.shape, std::max(1, (int)std::lround(skillSomersaults(real(cur_))))), first);
        if (id != real(cur_)) { flyAs(id); flyShape(); return; }   // (it may land in another pose)
    }
    flyPlan_ = {t, h, std::move(path), true};
    flyT0_ = t; flyT_ = T;
    flyS0_ = fly_.out ? partsOf(fly_.shape).out : 0;
    kinAirEnd_ = t + T;
    if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_ && w.on)
        std::fprintf(stderr, "   twist %.2f turns so far, to %.1f at %.1f rad/s, done %.3f s from now (%.3f s to the landing), %.2f of them after one somersault\n", twistAt(w, t) / (2 * kPi), w.to / (2 * kPi), w.rate, w.end() - t, T, first);
}

// Without a shape, as Shift goes down or is let go, or out of a shape with Shift
// still held: he comes round as he is, turning on straight with the arms in or
// open. He helps that along a good deal, to land what he is doing.
// Up let go first with Shift still down: he goes on straight with the arms in, and
// the somersault slows down only as far as it takes to come round twice, soon and
// then no more, instead of all at the end. `other` when two are out of reach.
// It takes a flight that is good for a double straight, and a little more for each
// twist after the second. A tumbler who hasn't got that and has held Up from the
// floor on goes for it all the same, and comes down short.
PassController::Law PassController::evenLaw(const AirTwist& w, double L, const Law& other) const {
    if (fly_.due <= 0) return other;
    const double t = sim_->state().t, in = std::min(pd("evenSpinIn", 0.3), 0.5 * std::max(0.02, fly_.due - t)), lo = pd("spinKeep", 0.57) * fly_.Lheld, hi = fly_.Lheld * able(athlete.rotation, pd("abEven", 0.9));
    Simulator s2 = *sim_;
    const Law laws[4] = {{lo, in}, {hi, in}, {hi, in}, {hi, in}};
    const Lands a = comesRound(s2, fly_.goal, t, fly_.due - t, fly_.pitch, fly_.opened, w, L, laws);
    const double want = pitchOf(fly_.goal.q) + 4 * kPi, f = (want - a.by[0]) / std::max(1e-3, a.by[1] - a.by[0]);
    const double least = std::clamp(std::min({athlete.speed, athlete.strength, athlete.rotation, athlete.technique}), 0.0, 1.0);
    if (a.by[1] < want - pd("evenShort", 0.5) - (fly_.straight < 9 ? pd("evenTry", 2.0) * (1 - least) : 0.0)) return other;
    const double lacks = pd("evenTwist", 0.2) * std::max(0.0, w.to / (2 * kPi) - 2) - fly_.straight - window("outAngle", 0.2, 0.3, 0.35);
    return {lo + (hi - lo) * std::clamp(f, 0.0, 1.0), in, std::max(0.0, lacks)};
}

PassController::Outcome PassController::outcomeOpen(const AirTwist& w, double L, const Law& law) const {
    if (fly_.shape == Shape::Open || fly_.due <= 0) return {};   // (nothing but Shift since the takeoff: that is always a single)
    const double t = sim_->state().t, T = fly_.due - t, g = pitchOf(fly_.goal.q), tol = window("openClean", 0.7, 1.05, 1.2) * std::min(1.0, T / 0.2);   // (in the last moment no more than there is time for)
    Simulator s2 = *sim_;
    const Law laws[4] = {law, {killTo(L), 0.2}, law, law};
    const Lands a = comesRound(s2, fly_.goal, t, T, fly_.pitch, fly_.opened, w, L, laws);
    if (law.lacks > 0) return {2, 0, a.by[0] - g - 4 * kPi, -1, law.lacks > pd("evenFall", 0.7)};   // (that has nothing to do with the moment he let go)
    const int all = mostRounds(a.by[0] - g - 4 * kPi);
    auto off = [&](int k) {   // (for a single he can kill the rotation)
        const double by = a.by[0] - g - 2 * kPi * k;
        return k > 1 || by < 0 ? by : std::max(0.0, a.by[1] - g - 2 * kPi);
    };
    // (as if he had let go so much too early or too late)
    auto late = [&](int k) { const double by = off(k); return by / tol * (by < 0 ? window("outEarly", 0.07, 0.11, 0.14) : window("outLate", 0.09, 0.13, 0.16)); };
    Outcome o;
    double least = 1e9;
    for (int k = 1; k <= all; ++k) {
        const double by = off(k), much = std::fabs(by) + (k == 1 ? 0.2 : 0.0);
        if (std::fabs(by) <= tol && much < least) { o = {k, late(k), by, 0, false}; least = much; }
    }
    if (least < 1e8) return o;
    return landsAs(all, std::max(0.05, T - 0.05), pd("spurMost", 3.0), pd("brakeMost", 5.0), off, late, [](int) { return true; });
}

// When to let go of everything to come down as he should after one to four
// somersaults: how far round he would land is worked out for a kick-out at
// several moments from now on. turned: how he turns while he holds the shape,
// over the T seconds to the landing.
void PassController::findKickOut(const LandTarget& goal, double T, const std::vector<double>& turned) {
    const double t = sim_->state().t, last = T - 0.12, g = pitchOf(goal.q);
    constexpr int N = Fly::kTries - 1;
    Simulator s2 = *sim_;
    for (int i = N; i >= 0; --i) {   // (from the end: each plan replaces what comes after it)
        const double x = last * i / N, T1 = T - x, L = momentumAt(t + x - fly_.t0), since = t + x - fly_.t0;
        AirTwist w = twist_;   // (Shift goes up with the rest)
        if (w.held) { w.held = false; w.key = w.all = true; w.with = w.to; w = planTwist(w, t + x, T1, twistFast(true)); }
        const double u = x / T * (turned.size() - 1);
        const size_t k = std::min(turned.size() - 2, (size_t)u);
        const double here = fly_.pitch + turned[k] + (turned[k + 1] - turned[k]) * (u - k);
        // (for a single he may kill the rotation, as far as that: lands[1])
        const Law laws[4] = {{killTo(L), 0.2}, {momentumOut(L, 2, since), 0.2}, {momentumOut(L, 3, since), 0.2}, {momentumOut(L, 4, since), 0.2}};
        const Lands a = comesRound(s2, goal, t + x, T1, here, t + x, w, L, laws);
        fly_.at[i] = t + x;
        for (int k = 1; k <= 4; ++k) fly_.lands[k][i] = (a.by[k - 1] - g) / (2 * kPi);
        fly_.lands[0][i] = fly_.lands[3][i];
    }
    for (int k = 1; k <= 4; ++k) {
        const double *v = fly_.lands[k], *at = fly_.at;
        int i = 0;
        while (i < N - 1 && v[i + 1] < k) ++i;
        const double slope = std::max(0.3, (v[i + 1] - v[i]) / (at[i + 1] - at[i]));
        fly_.best[k] = at[i] + (k - v[i]) / slope;
    }
    if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_) {
        std::fprintf(stderr, "shape %d t=%.3f, T=%.3f, momentum %.1f to %.1f: let go at %.3f %.3f %.3f s from now; lands", (int)fly_.shape, t, T, fly_.L0, fly_.L1, fly_.best[1] - t, fly_.best[2] - t, fly_.best[3] - t);
        for (double x : fly_.lands[3]) std::fprintf(stderr, " %.2f", x);
        std::fprintf(stderr, "\n");
    }
}

void PassController::setTechniqueOverrides(const std::map<std::string, Params>& o) {
    tlTech.clear();
    for (auto& e : o) {
        Params m;
        auto i = kTuned.find(e.first);
        if (i != kTuned.end()) m = i->second;
        for (auto& kv : e.second) m[kv.first] = kv.second;
        tlTech[e.first] = m;
    }
    tlTechOn = !o.empty();
    tlGuides.clear();
}

void PassController::warmGuides() {
    const SkillId all[] = {SkillId::BackHandspring, SkillId::Whip, SkillId::BackTuck, SkillId::BackLayout,
                           SkillId::FullTwist, SkillId::DoubleFull, SkillId::DoubleBackTuck};
    Body body;
    for (SkillId prev : {SkillId::RoundOff, SkillId::BackHandspring, SkillId::Whip})
        for (SkillId c : all) {
            Simulator sim(body);
            PassController pc(sim, {prev, c});
            for (int i = 0; i < 2; ++i) {
                const std::string key = pc.guideKey(i);
                { std::lock_guard<std::mutex> g(gGuideMu); if (guides(false).count(key)) continue; }
                auto r = GuideBuilder::build(pc, i);
                std::lock_guard<std::mutex> g(gGuideMu);
                guides(false)[key] = r;
            }
        }
}

void PassController::clearGuide() {
    sim_->guideForce = nullptr;
    sim_->guideTorque = nullptr;
}

// The way of a whip: over his feet on the floor, then the flight. He comes down
// a little lower than he left, before a salto more so: the feet reach further
// out in front of him. (Measured in passes: within 0.1 m.)
static constexpr double kWhipFloor = 0.65, kWhipFloorOutOfSalto = 0.48;
static double whipDrop(bool intoSalto) { return intoSalto ? 0.21 : 0.06; }
double PassController::whipReach(double vx, double vz, bool intoSalto) {
    return kWhipFloor + vx * (vz + std::sqrt(vz * vz + 2 * 9.81 * whipDrop(intoSalto))) / 9.81;
}

double PassController::whipUp(double vx, double vz) {
    whipQuick_ = 1;
    aimOnCourse();
    auto salto = [&](int k) { return k >= 0 && k < (int)pass_.size() && skillSomersaults(real(k)) >= 1; };
    auto floor = [&](int k) { return salto(k - 1) ? kWhipFloorOutOfSalto : kWhipFloor; };
    auto reach = [&](int k, double v, double up) { return whipReach(v, up, k + 1 == aim_.n || salto(k + 1)) + floor(k) - kWhipFloor; };
    const double mine = reach(cur_, vx, vz);
    double want = pd("reach", 0.0);
    if (want <= 0) {
        const double x0 = reports_.back().xStart + kFeetAhead;
        if (cur_ >= aim_.n && offEdge(x0 + mine) == 0) return vz;
        // where he would come down for that element if nothing was changed: whip
        // after whip a little faster, up to the top speed
        double x = reports_.back().xStart + mine, v = vx;
        for (int k = cur_ + 1; k < aim_.n; ++k) {
            v = salto(k) ? 5.65 : std::min(7.2 * whipTop(), 0.9 * v + 0.81 + byLevel("levelVx", 0.0, 0.1, 0.24) - whipLoss(false));
            x += salto(k) ? 4.0 : reach(k, v, 1.82);
        }
        // (never more than an eighth of his way: a slow whip is a short one already)
        const double off = cur_ >= aim_.n ? 0.0 : x < aim_.x0 ? aim_.x0 - x : x > aim_.x1 ? aim_.x1 - x : 0.0, most = std::min(aim_.most, mine / 8);
        const double all = most * (aim_.n - cur_);
        aimMiss_ = off > all ? all - off : off < -all ? -all - off : 0.0;
        want = off == 0 ? mine : mine + std::clamp(off / (aim_.n - cur_), -most, most);
        const double edge = cur_ + 1 == aim_.n ? 0.0 : offEdge(x0 + want);
        if (off == 0 && edge == 0) return vz;
        want += edge;
    }
    want = std::clamp(want, mine - 0.45, mine + 0.45);
    const double T = std::max(0.25, (want - floor(cur_)) / vx);
    whipQuick_ = std::max(1.0, (mine - floor(cur_)) / vx / T);
    return 0.5 * 9.81 * T - whipDrop(cur_ + 1 == aim_.n || salto(cur_ + 1)) / T;
}

// The rhythm of the whips. In the Worlds final the athletes take 0.56 s from one
// landing to the next, 0.45 s of it in the air, and 0.62 s for the first one out of
// a double (17 whips of four passes, 2026). The way along the track is planned with
// the usual speed up (`whipUp`). Then he goes up faster than that and covers the
// same way in the longer flight, so more slowly along. What counts for the next
// skill is the speed of the plan (`pace`, `speedCarried`). A personal style
// ("whipHeight", 0.8 to 1.3) makes low or high whips of them in the same way.
void PassController::whipStyle(double& vx, double& vz) {
    const double g = 9.81, usual = 1.82;
    if (overrides_[cur_].count("guideVz")) return;   // (he has been told how high)
    const int n = cur_ + 1;
    const double drop = whipDrop(n == aim_.n || (n < (int)pass_.size() && skillSomersaults(real(n)) >= 1));
    const double fell = cur_ > 0 ? std::clamp((-reports_[cur_ - 1].vLandVert - 2.6) / 3.4, 0.0, 1.0) : 0.0;   // (out of a double: 1)
    // (On the air track as from the rods, but higher out of a double: 0.37 to 0.61 s, mean 0.47, in the air
    // and 0.49 to 0.83 after one, 7 whips of four passes counted at 24 frames a second, 2025. Towards a
    // trampoline higher: about 0.5 to 0.65 s before a double mini, same film.)
    const double air = trampolineAhead(sim_->state().com.x) ? on("airWhip", 1.0, 1.2) : 1 + on("airWhipOut", 0.0, 0.2) * fell;
    const double h = (pd("whipFilm", 1.14) + pd("whipFilmOut", 0.12) * fell) * std::clamp(pd("whipHeight", 1.0), 0.8, 1.3) * air;
    auto flight = [&](double up) { return (up + std::sqrt(up * up + 2 * g * drop)) / g; };
    const double up = vz + (h - 1) * std::min(vz, usual);   // (one out of a bad landing is high already)
    pace_ = flight(vz) / flight(up);
    whipQuick_ = std::max(whipQuick_, whipQuick_ * pace_);
    vx *= pace_;
    vz = up;
}

double PassController::speedCarried() const {
    double pace = pace_;
    // (on the floor from the one to the other)
    if (const size_t n = reports_.size(); n > 1 && reports_[n - 1].tTakeoff <= 0) pace = reports_[n - 2].pace + (pace_ - reports_[n - 2].pace) * std::clamp((sim_->state().t - tContactStart_) / 0.1, 0.0, 1.0);
    return sim_->state().vcom.x / pace;
}

void PassController::installGuide(bool hands) {
    clearGuide();
    if (!hands) pace_ = 1;
    if (!guided || std::getenv("TUMBLE_NOGUIDE") || (recordIdx_ >= 0 && cur_ >= recordIdx_) || id() == SkillId::Landing) return;
    if (cur_ == 0 && id() != SkillId::RoundOff) return;   // isolated element tests start from start* values
    const std::string key = guideKey(cur_);
    // with technique overrides (tuner), only references whose run uses an
    // overridden technique are recorded per thread; the rest are shared
    bool own = false;
    if (tlTechOn) {
        std::vector<SkillId> ref;
        if (cur_ == 0) ref = {pass_[0]};
        else { ref = canonTo(pass_[cur_ - 1]); ref.push_back(pass_[cur_]); }
        if (cur_ + 1 < (int)pass_.size() && pass_[cur_ + 1] != SkillId::Landing) ref.push_back(pass_[cur_ + 1]);
        for (size_t i = 0; i < ref.size() && !own; ++i) {
            if (tlTech.count(skillName(ref[i]))) own = true;
            if (i > 0 && tlTech.count(std::string(skillName(ref[i - 1])) + "__" + skillName(ref[i]))) own = true;
        }
    }
    std::shared_ptr<GuideRec> rec;
    bool have = false;
    if (!hands && clipDrivesFeet(cur_) && params_[cur_].count("guideVx") && params_[cur_].count("guideVz") && params_[cur_].count("nomSpeedIn")) {
        // a contact played from its clip only needs its takeoff speed: no
        // reference contact to simulate first (that takes a second)
        have = true;
        rec = std::make_shared<GuideRec>();
        rec->t = {0.0, 0.1};
        rec->v = {sim_->state().vcom, {p("guideVx"), 0, p("guideVz")}};
        rec->L = {sim_->state().L, sim_->state().L};
    }
    if (!have) {
        std::lock_guard<std::mutex> g(gGuideMu);
        auto it = guides(own).find(key);
        if (it != guides(own).end()) { have = true; rec = hands ? it->second.second : it->second.first; }
    }
    if (!have) {
        auto r = GuideBuilder::build(*this, cur_);
        std::lock_guard<std::mutex> g(gGuideMu);
        guides(own)[key] = r;
        rec = hands ? r.second : r.first;
    }
    if (std::getenv("TUMBLE_GUIDE_DEBUG") && !inRollout_ && recordIdx_ < 0)
        std::fprintf(stderr, "guide %s %s: %s (%zu samples)\n", key.c_str(), hands ? "hands" : "feet", rec ? "on" : "none", rec ? rec->t.size() : 0);
    if (!rec) return;
    const double t0 = sim_->state().t;
    const Body* body = &sim_->body();
    const double mass = body->totalMass(), g = 9.81;
    // Optional takeoff targets for this contact (guideVz, guideLy): the
    // reference is shifted, growing linearly over the contact, so it ends at
    // the target instead of the nominal takeoff (helps saltos the tuned
    // technique can't launch high enough; capped like the rest).
    // "punch" q (game: timing grade of the player's press on this contact,
    // 1 perfect .. 0 poor; absent = 1 and no speed budget). Mads 2026-12-22:
    // horizontal speed is the budget and timing converts it.
    //  - Whips/handsprings: the speed carried in is kept (the guidance no
    //    longer evens it out), a well-timed one adds ~0.08 m/s, a badly timed
    //    one loses up to ~0.2 m/s; vz x (1 + 0.04 (q - 0.75)).
    //  - Saltos: takeoff vz x (0.85 + 0.15 q), and more with more speed
    //    carried in; a badly timed takeoff keeps more horizontal speed (long,
    //    low salto down the mat). Somersault momentum is kept, so a low salto
    //    is short on rotation and harder to land.
    // (round-off: the targets apply to the hand contact, the push-off)
    const bool tgtContact = id() == SkillId::RoundOff ? hands : !hands;
    if (tgtContact && (params_[cur_].count("guideVz") || params_[cur_].count("guideLy") || params_[cur_].count("guideVx") ||
                   params_[cur_].count("punch"))) {
        auto r2 = std::make_shared<GuideRec>(*rec);
        const double T = r2->t.back();
        const SkillId sk = pass_[cur_];
        const bool saltoNow = sk == SkillId::BackTuck || sk == SkillId::BackLayout || sk == SkillId::FullTwist ||
                              sk == SkillId::DoubleFull || sk == SkillId::DoubleBackTuck;
        const bool graded = params_[cur_].count("punch") > 0;
        // (decided in the air: see takeoffAt)
        const double q = graded && !isFree(cur_) ? std::clamp(p("punch"), 0.0, 1.0) : 1.0;
        double vx0 = hands ? sim_->state().vcom.x : vxArrive_;
        const double vx0ref = pd("nomSpeedIn", r2->v.front().x);   // speed this technique is tuned to arrive with
        // (Off his hands into a salto he blocks with the feet far in front and
        // keeps less speed than into a whip. Picked too late for that he comes
        // in faster, and goes no higher for it.)
        if (!hands && skillSomersaults(real(cur_)) >= 1 && cur_ > 0 && pass_[cur_ - 1] == SkillId::BackHandspring && handsKeep_ > 0)
            if (const auto before = clipOf(cur_ - 1)) vx0 *= std::min(1.0, overHands(sim_->body(), *before) / handsKeep_);
        const double ds = graded ? vx0 - vx0ref : 0.0;   // speed carried in beyond the reference
        double vxEnd = params_[cur_].count("guideVx") ? p("guideVx") : r2->v.back().x;
        double vzEnd = params_[cur_].count("guideVz") ? p("guideVz") : r2->v.back().z;
        double LyEnd = params_[cur_].count("guideLy") ? p("guideLy") : r2->L.back().y;
        if (saltoNow) {
            const double gz = pd("gradeVz", 0.25), gs = pd("gradeSpeedVz", 2.0);
            // speed carried in sets the height (floored: a slow run-in still
            // gives a landable salto), and the press timing scales it on top
            // in every case (Visual QA: early in a pass the floor hid it), so a
            // badly timed big skill can come up short (the L.y cap)
            // (the floor rises a little with speed above gradeFloorVx, so every
            // whip still adds height for skills that sit on the floor, QA)
            const double rawF = std::min(1.0 + gs * ds / std::max(1.0, vx0ref), pd("gradeVzMax", 1.12)), floorF = pd("gradeMinVz", 0.80);
            const double lowVx = pd("gradeFloorVx", 5.9);
            const double slowF = ds < 0 ? 1.0 + pd("gradeSlowVz", gs) * ds / std::max(1.0, vx0ref) : 0.0;   // (slower than that he loses less height)
            const double speedF = std::max({rawF, slowF, floorF + std::max(0.0, vx0 - lowVx) * gs * pd("gradeSoftFloor", 0.35) / std::max(1.0, vx0ref)});
            const double fz = pd("gradeTimingOnTop", 1.0) > 0 ? speedF * (1.0 - gz + gz * q)
                                                               : std::max(pd("gradeMinVz", 0.80), (1.0 - gz + gz * q) * std::clamp(1.0 + gs * ds / std::max(1.0, vx0ref), 0.8, pd("gradeVzMax", 1.12)));
            vzEnd *= fz;
            // top end eased (QA: 6 whips gave a double 1 m above the elite
            // data): takeoff speed above vzSoft counts only vzSoftK of itself
            if (vzEnd > pd("vzSoft", 4.9)) vzEnd = pd("vzSoft", 4.9) + (vzEnd - pd("vzSoft", 4.9)) * pd("vzSoftK", 0.5);
            vzEnd *= pd("vzMore", 1.0);
            double full = 0;   // what his speed and his strength give him, however difficult it is set
            if (isFree(cur_)) {   // (what he has beyond a very high one counts half)
                full = vzEnd * able(athlete.strength, pd("abHigh", 0.88));
                vzEnd = full * byLevel("levelVz", 1.0, 1.03, 1.06);
                vzEnd = std::min(pd("vzMost", 7.35), vzEnd - 0.5 * std::max(0.0, vzEnd - pd("vzHigh", 6.8)));
            }
            // a lower salto has less time: it leaves with a little more
            // somersault momentum, so it is short on rotation (harder to
            // land) but still landable with the Coach landing
            LyEnd *= 1.0 + pd("lowLyComp", 0.7) * (1.0 - fz);
            vxEnd += pd("saltoCarryVx", 0.4) * ds + (graded ? pd("gradeVx", 0.25) * (1.0 - q) * std::max(0.0, vx0) : 0.0);
            if (isFree(cur_)) {
                const Takeoff o = takeoffAt(beatOff(cur_));
                // (from the vertical: late up to so flat, early so steep)
                const double v = o.keep * std::hypot(vxEnd, vzEnd), best = std::atan2(vxEnd, vzEnd);
                const double up = best + 0.9 * o.late * std::max(0.0, pd("lateFlat", 0.7) - best) - o.early * std::clamp(best - pd("earlySteep", 0.17), 0.0, 0.2);
                // At full speed and pressed on the beat the last one goes a little higher still, just
                // high enough for a triple straight. [GUESS: a game's height, no tumbler on film is up for so long]
                const bool top = bed_ < 0 && surface != Surface::AirTrack && cur_ + 1 < (int)pass_.size() && pass_[cur_ + 1] == SkillId::Landing;
                snap_ = top ? o.snap * smooth01((full - pd("vzTopFrom", 7.05)) / 0.2) : 0.0;
                const double more = pd("vzTop", 0.3) * snap_;
                vxEnd = v * std::sin(up);
                vzEnd = v * std::cos(up) + more;
                if (surface == Surface::AirTrack) {   // (as far as from the track, in the longer time)
                    const double high = vzEnd + pd("airHigh", 0.25) * std::max(0.0, pd("airMost", 7.4) - vzEnd);
                    pace_ = vzEnd / high;
                    vxEnd *= pace_;
                    vzEnd = high;
                }
                if (bed_ >= 0) { pace_ = 1; offTrampoline(o, vxEnd, vzEnd); }
                ontoTrampoline(vxEnd, vzEnd);
            }
        } else if (graded) {
            // 60% of the extra speed is carried, so a series settles at about
            // +0.2 m/s (all perfect) .. -0.4 m/s (all early/late) of nominal
            vzEnd *= 1.0 + 0.04 * (q - 0.75);
            // (made easier he gathers speed in fewer whips, and gets more of it back after a salto)
            const bool out = cur_ > 0 && skillSomersaults(real(cur_ - 1)) >= 1;
            const double gift = byLevel("levelVx", 0.0, 0.1, 0.24) * (out ? 2.5 : 1.0) - whipLoss(out);
            vxEnd = std::clamp(vxEnd + pd("whipCarry", 0.6) * ds + pd("whipBonus", 0.6) * (q - pd("whipBonusQ0", 0.75)) + gift, pd("whipVxMin", 3.6), std::max(pd("whipVxMin", 3.6), pd("whipVxMax", 5.3) * whipTop()));
        }
        if (!hands && real(cur_) == SkillId::Whip) {
            vzEnd = whipUp(vxEnd, vzEnd);
            whipStyle(vxEnd, vzEnd);
        }
        const double dvx = vxEnd - r2->v.back().x;
        const double dvz = vzEnd - r2->v.back().z;
        const double dLy = LyEnd - r2->L.back().y;
        for (size_t i = 0; i < r2->t.size(); ++i) {
            const double a = r2->t[i] / T;
            r2->v[i].x += dvx * a;
            r2->v[i].z += dvz * a;
            r2->L[i].y += dLy * a;
        }
        rec = r2;
    }
    // Non-twisting elements: the reference itself may carry a little twist
    // or cartwheel momentum (its own approach differs from this pass); with
    // a strong guide that was copied into the salto (double back landed
    // twisted). Guide those components to zero instead (opt-in per technique,
    // guideZeroLxz: the handspring links rely on their reference's values).
    {
        const SkillId sk2 = pass_[cur_];
        if (sk2 != SkillId::FullTwist && sk2 != SkillId::DoubleFull && sk2 != SkillId::RoundOff && pd("guideZeroLxz", 0.0) > 0) {
            auto r3 = std::make_shared<GuideRec>(*rec);
            for (auto& l : r3->L) { l.x = 0; l.z = 0; }
            rec = r3;
        }
    }
    if (!hands || id() == SkillId::RoundOff) { guideEndOk_ = true; guideEndV_ = rec->v.back(); guideEndL_ = rec->L.back(); }
    const double kv = pd("guideKv", 20.0), kw = pd("guideKw", 20.0);
    const double capF = pd("guideCap", 0.35) * mass * g, cop = pd("guideCop", 0.12);
    // force: COM velocity follows the nominal contact (capped, only while
    // loaded); torque: angular momentum follows it, within what a centre of
    // pressure shift of +-cop under the contact force could give
    // With takeoff targets the guidance aims at the end state: the gain rises
    // as the takeoff nears (deadbeat), and past the nominal contact length it
    // keeps pulling toward the end state.
    const bool endpoint = tgtContact && (params_[cur_].count("guideVz") || params_[cur_].count("guideVx") || params_[cur_].count("guideLy") || params_[cur_].count("punch"));
    const double Tref = rec->t.back();
    sim_->guideForce = [=](const State& st, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
        Vec3 vr, Lr, v;
        const double tr = st.t - t0;
        if (!sampleRec(*rec, endpoint ? std::min(tr, Tref) : tr, vr, Lr)) return {};
        double N = 0; for (auto& f : F) N += std::max(0.0, f.z);
        if (N <= 1.0) return {};
        bodyMomentum(*body, k, v);
        const double gain = endpoint ? std::max(kv, 1.0 / std::max(Tref - tr, 0.03)) : kv;
        Vec3 f = (vr - v) * (mass * gain);
        const double n = norm(f);
        if (n > capF) f = f * (capF / n);
        return f;
    };
    sim_->guideTorque = [=](const State& st, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
        Vec3 vr, Lr, v;
        const double tr = st.t - t0;
        if (!sampleRec(*rec, endpoint ? std::min(tr, Tref) : tr, vr, Lr)) return {};
        double N = 0; for (auto& f : F) N += std::max(0.0, f.z);
        if (N <= 1.0) return {};
        const Vec3 L = bodyMomentum(*body, k, v);
        const double gain = endpoint ? std::max(kw, 1.0 / std::max(Tref - tr, 0.03)) : kw;
        Vec3 tq = (Lr - L) * gain;
        const double n = norm(tq), cap = N * cop;
        if (n > cap) tq = tq * (cap / n);
        return tq;
    };
}

double PassController::wristSupport() {
    // Hand support: the wrist is extended (dorsiflexed, negative) ~70 deg so the
    // palm lies on the floor with the fingers along it, pointing the way the
    // body travels (in line with the forearm the 19 cm hand dug its fingers
    // 14-17 cm into the floor; visual QA A5/L6). With the arms leaning back
    // over the hands at contact, fingers pointing back toward the feet would
    // need >110 deg of extension. [GUESS: finger direction; wrist extension
    // 60-90 deg is the usual range in hand support]
    return -1.2;
}

SkillId PassController::id() const { return pass_[cur_]; }

double PassController::pd(const char* key, double def) const {
    auto it = params_[cur_].find(key);
    return it == params_[cur_].end() ? def : it->second;
}

double PassController::wayTo(int n, const Athlete& a, double level, Surface on) {
    Body body;
    Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.athlete = a;
    pc.surface = on;
    pc.reset(kRoundOffRunSpeed);
    const auto k = sim.kinematics();
    double hands = 1e9;
    for (size_t j = 0; j < k.cp.size(); ++j) if (isHand(body.contacts()[j].seg)) hands = std::min(hands, k.cp[j].x);
    for (int planned = 0; !pc.finished() && sim.state().t < 30 && (int)pc.reports().size() <= n; pc.step(1.0 / 1200))
        if (planned <= pc.currentSkill() && planned < n) {
            Params p{{"punch", 1.0}, {"level", level}};
            if (++planned == n) p["beat"] = -0.03;
            pc.setElement(planned, planned == n ? SkillId::Salto : SkillId::Whip, p);
        }
    return ((int)pc.reports().size() > n ? pc.reports()[n].xStart : sim.state().com.x) - hands;
}

// What he lacks next to the best: how much less fast his whips get, and the speed he loses
// in each of them, more in the first one out of a salto.
double PassController::styleNow() const { return std::clamp(athlete.style + pd("abStyle", 0.06) * ownDraw(thisTime(), 99), 0.0, 1.0); }
double PassController::whipTop() const { return able(athlete.speed, pd("abTop", 0.925)); }
double PassController::whipLoss(bool outOfSalto) const { return (1 - able(athlete.technique, 0)) * (outOfSalto ? pd("abLossOut", 0.5) : pd("abLoss", 0.12)); }

double PassController::byLevel(const char* key, double hard, double medium, double easy) const {
    const double level = pd("level", 2);
    return pd(key, level < 0.5 ? easy : level < 1.5 ? medium : hard);
}

double PassController::p(const char* key) const {
    auto it = params_[cur_].find(key);
    if (it == params_[cur_].end()) throw std::runtime_error(std::string("missing param ") + key + " for " + skillName(id()));
    return it->second;
}

namespace {
void traceEvent(const Simulator& sim, const char* what, const char* skill, bool rollout) {
    static const bool on = std::getenv("TUMBLE_TRACE") || std::getenv("TUMBLE_TRACE2");
    if (!on || rollout) return;
    const auto k = sim.kinematics();
    const auto& st = sim.state();
    const Vec3 ly = k.R[Pelvis].col(1), z = k.R[Pelvis].col(2);
    const Vec3 ax = normalized(k.origin[Head] - k.origin[Pelvis]);
    const Vec3 hip = (k.origin[ThighL] + k.origin[ThighR]) * 0.5, ank = (k.origin[FootL] + k.origin[FootR]) * 0.5;
    const Vec3 hd = k.origin[Head] - k.origin[Pelvis];
    {
        double xf = 0; int nf = 0;
        const auto& cps = sim.body().contacts();
        for (size_t j = 0; j < cps.size(); ++j) if (cps[j].seg == FootL || cps[j].seg == FootR) { xf += k.cp[j].x; ++nf; }
        if (nf) std::fprintf(stderr, "dx=%5.2f ", st.com.x - xf / nf);
    }
    std::fprintf(stderr, "leg=%4.0f trunk=%4.0f hipflex=%4.0f knee=%4.0f ank=%4.0f ", deg(std::atan2(ank.x - hip.x, hip.z - ank.z)), deg(std::atan2(hd.x, hd.z)),
                 deg(sim.jointAngle(HipL, 0)), deg(sim.jointAngle(KneeL, 0)), deg(sim.jointAngle(AnkleL, 0)));
    {
        double fz = 0, fx = 0;
        for (auto& c : sim.contacts()) { fz += c.force.z; fx += c.force.x; }
        const auto& fj = sim.freeJoints(); const auto& tq = sim.muscleTorques();
        double tk = 0, th = 0, ta = 0;
        for (size_t i = 0; i < fj.size() && i < tq.size(); ++i) {
            if (fj[i] == KneeL) tk = tq[i];
            if (fj[i] == HipL) th = tq[i];
            if (fj[i] == AnkleL) ta = tq[i];
        }
        double qce = 0;
        for (size_t i = 0; i < fj.size(); ++i) if (fj[i] == AnkleL && i < sim.xstate().qce.size()) qce = sim.xstate().qce[i];
        std::fprintf(stderr, "F=(%5.0f %5.0f) tH=%5.0f tK=%5.0f tA=%5.0f qceA=%5.2f E=%6.0f sM=%.3f ", fx, fz, th, tk, ta, qce, sim.totalEnergy(), sim.xstate().sMat);
    }
    std::fprintf(stderr, "EV %-14s %-16s t=%.3f v=(%.2f %.2f %.2f) L=(%.1f %.1f %.1f) wtw=%.1f yaw=%.0f roll=%.0f lean=%.2f com=%.2f\n",
                 what, skill, st.t, st.vcom.x, st.vcom.y, st.vcom.z, st.L.x, st.L.y, st.L.z,
                 dot(k.omegaRoot, ax), std::atan2(ly.x, -ly.y) * 57.2958, std::asin(std::clamp(ax.y, -1.0, 1.0)) * 57.2958,
                 std::atan2(z.x, z.z), st.com.z);
}
}  // namespace

void PassController::reset(double approachSpeed) {
    approachSpeed_ = approachSpeed *= runPace();
    clearGuide();
    reports_.clear();
    pendingInputs_.clear();
    loads_.reset();
    cur_ = 0;
    finished_ = crashed_ = falling_ = fallOver_ = handsFirst_ = false;
    crashReason_.clear();
    exitIdx_ = asWhip_ = -1; exitKind_ = 0;
    feet_ = {};
    for (int sh : {ShoulderL, ShoulderR}) sim_->setJointFree(sh, false);
    tNextBalance_ = tNextFlat_ = tNextSpot_ = 0;
    sim_->muscles().resetGains();
    sim_->setOnLandingMat(pass_[0] == SkillId::Landing);
    sim_->setTime(0);
    sim_->extTorque = nullptr;
    sim_->extForce = nullptr;
    playing_ = fronting_ = frontBack_ = liftAir_ = false;
    playT0_ = playX_ = playIn_ = 0;
    lift_ = 0; liftDown_ = -1; bed_ = holdBed_ = toBed_ = -1; bedHold_ = 0;
    edgeAt_ = driftV_ = 0; feetTo_ = kNowhere;
    matSunk_ = matDeep_ = fallV_ = 0; matT0_ = -1;
    if (real(0) == SkillId::FrontSalto) { frontStart(); if (fronting_) return; }
    if (pass_[0] == SkillId::RoundOff && (recordIdx_ >= 0 ? tlRefRoMotion : pd("roMotion", 1.0)) > 0) {
        playStart(approachSpeed);
        return;
    }
    if (pass_[0] == SkillId::RoundOff && pd("roLunge", 0.0) > 0) {
        // Round-off from the lunge (QA v9 from 2026 Worlds video; Mads: "front
        // knee bends, back leg swings up, arms and upper body twist into the
        // hand placement"). Starts at the first (left) hand touchdown: front
        // (left) foot still on the floor with the knee bent and straightening,
        // trunk ~25 deg below horizontal, a quarter turn under way, back leg
        // swinging up behind, right hand still coming down. The front foot
        // leaves ~0.08 s later; the half turn is made on the hands (~0.3 s
        // support); legs pass in a wide split and join before the push-off.
        // Hand-over state for the game's run-up/lunge (2026-12-22).
        Pose entry;
        entry[Lumbar] = {0.1, 0, 0};
        entry[Thoracic] = {0.1, 0, 0};
        entry[Neck] = {-0.3, 0, 0};   // looking at the hands
        entry[HipL] = {pd("lungeFrontHip", 1.5), 0, 0};
        entry[KneeL] = {pd("lungeFrontKnee", 0.45), 0, 0};
        entry[AnkleL] = {-0.1, 0, 0};
        entry[HipR] = {pd("lungeBackHip", 0.2), 0, 0};
        entry[AnkleR] = {0.6, 0, 0};
        setBoth(entry, WristL, WristR, {wristSupport(), 0, 0});
        const double pitch = pd("lungePitch", 1.8), tw = pd("lungeTwist", 0.7);
        const Quat q = Quat::fromAxisAngle({0, 1, 0}, pitch) * Quat::fromAxisAngle({0, 0, 1}, tw);
        // arms reach ahead of straight-down by lungeReach (left) and further
        // (right hand still coming down); the front knee bend is solved so the
        // left hand and the left foot are both on the floor
        const double flex = pitch + 0.2 + pd("lungeReach", 0.3);
        entry[ShoulderL] = {flex, 0.1, 0};
        entry[ShoulderR] = {flex + pd("lungeArmLag", 0.4), 0.1, 0};
        auto gap = [&](double knee) {
            Pose e = entry;
            e[KneeL] = {knee, 0, 0};
            sim_->motor() = MotorProgram(e, 0);
            sim_->placeOnGround(0, q, {0, 0, 0}, {0, 0, 0});
            const auto k = sim_->kinematics();
            const auto& cpl = sim_->body().contacts();
            double hz = 1e9, fz = 1e9;
            for (size_t j = 0; j < cpl.size(); ++j) {
                if (cpl[j].seg == HandL) hz = std::min(hz, k.cp[j].z);
                if (cpl[j].seg == FootL) fz = std::min(fz, k.cp[j].z);
            }
            return hz - fz;   // decreases as the knee bends (hips drop toward the hand)
        };
        double lo = 0.0, hi = 2.2;
        for (int it = 0; it < 30; ++it) { const double mid = 0.5 * (lo + hi); (gap(mid) > 0 ? lo : hi) = mid; }
        const double kneeL = 0.5 * (lo + hi);
        entry[KneeL] = {kneeL, 0, 0};
        sim_->motor() = MotorProgram(entry, 0);
        auto& m = sim_->motor();
        // front leg pushes (knee and ankle extend), back leg drives up into the split
        m.moveDof(KneeL, 0, 0.0, 0.0, pd("lungePushTime", 0.10));
        m.moveDof(AnkleL, 0, 0.7, 0.0, pd("lungePushTime", 0.10));
        m.moveDof(HipR, 0, -pd("splitBack", 1.3), 0.0, pd("splitTime", 0.18));
        m.moveDof(HipL, 0, pd("splitFront", 1.2), 0.04, pd("splitTime", 0.18));
        m.moveDof(Neck, 0, 0.0, 0.1, 0.15);
        sim_->placeOnGround(0, q, {0, 0, 0}, {0, 0, 0});
        const Vec3 longAxis = q.toMat().col(2);
        sim_->place(sim_->state().com, q, {pd("lungeVx", approachSpeed * 0.9), 0, pd("lungeVz", 0.0)},
                    Vec3{0, pd("lungeOmega", 8.0), 0} + longAxis * pd("lungeTwistRate", 4.0));
        sim_->shift({0, 0, 0.0005});
        if (std::getenv("TUMBLE_RO_DEBUG")) {
            const auto k = sim_->kinematics();
            const auto& cpl = sim_->body().contacts();
            std::fprintf(stderr, "lunge flex %.2f knee %.2f gap %.3f\n", flex, kneeL, gap(kneeL));
            for (size_t j = 0; j < cpl.size(); ++j) std::fprintf(stderr, "  cp seg %d z %.3f\n", cpl[j].seg, k.cp[j].z);
        }
        phase_ = Phase::PreContact;
    } else if (pass_[0] == SkillId::RoundOff) {
        // The simulation starts at the instant the hands reach the floor in the
        // round-off: body inverted past horizontal, legs split, arms overhead,
        // moving and rotating forward. The run-up/hurdle/lunge is not simulated
        // [LIMITATION]; entry values are technique parameters (GUESS within the
        // range implied by a <= 7 m/s approach, King & Yeadon 2004).
        Pose entry;
        // arms vertical under the shoulders at hand contact
        setBoth(entry, ShoulderL, ShoulderR, {std::min(p("entryAngle"), 3.4), 0.05, 0});
        entry[HipL] = {p("entrySplit") * 0.5, 0, 0};
        entry[HipR] = {-p("entrySplit") * 0.5, 0, 0};
        entry[AnkleL] = {0.6, 0, 0};
        entry[AnkleR] = {0.6, 0, 0};
        setBoth(entry, WristL, WristR, {wristSupport(), 0, 0});
        sim_->motor() = MotorProgram(entry, 0);
        // Body already part-way through the round-off's half turn (it starts in
        // the lunge, before the hands touch): entryTwist about the long axis,
        // still turning at entryTwistRate. Sideways body = cartwheel phase.
        Quat q = Quat::fromAxisAngle({0, 1, 0}, p("entryAngle")) * Quat::fromAxisAngle({0, 0, 1}, p("entryTwist"));
        sim_->placeOnGround(0, q, {approachSpeed, 0, 0}, {0, 0, 0});
        // Entry rotation and vertical speed of the COM (technique/entry parameters).
        const Vec3 longAxis = q.toMat().col(2);
        sim_->place(sim_->state().com, q, {approachSpeed, 0, p("entryVz")},
                   Vec3{0, p("entryOmega"), 0} + longAxis * p("entryTwistRate"));
        sim_->shift({0, 0, 0.002});
        phase_ = Phase::PreContact;
    } else {
        // Start just before foot touchdown, facing -x and moving +x (backward),
        // in the state a round-off typically delivers (start* parameters of
        // the first skill; used for isolated tests and tuning).
        Pose st = pass_[0] == SkillId::Landing ? makePose(0.15, 1.6, p("tdHip"), p("tdKnee"), 0.3)   // landing tests
                                                : entryPose();
        // Optional start shape (e.g. the piked, chest-down round-off snap-down
        // landing measured from competition video): hip/knee flexion, arms.
        {
            const auto& pr = params_[0];
            auto has = [&](const char* k) { return pr.find(k) != pr.end(); };
            if (has("startHip")) for (int h : {HipL, HipR}) st[h] = {pr.at("startHip"), 0, 0};
            if (has("startKnee")) for (int kk : {KneeL, KneeR}) st[kk] = {pr.at("startKnee"), 0, 0};
            if (has("startArms")) setBoth(st, ShoulderL, ShoulderR, {pr.at("startArms"), 0.1, 0});
        }
        sim_->motor() = MotorProgram(st, 0);
        Quat q = Quat::fromAxisAngle({0, 1, 0}, p("startLean")) * Quat::fromAxisAngle({0, 0, 1}, kPi);
        sim_->placeOnGround(0, q, {approachSpeed, 0, p("startVz")}, {0, p("startOmega"), 0});
        sim_->shift({0, 0, p("startDrop")});
        phase_ = Phase::PreContact;
    }
    auto k = sim_->kinematics();
    prevAxis_ = k.origin[Head] - k.origin[Pelvis];
    theta_ = std::atan2(prevAxis_.x, prevAxis_.z);
    psi_ = 0;
}

void PassController::updateAngles() {
    const auto k = sim_->kinematics();
    const Vec3 a = k.origin[Head] - k.origin[Pelvis];
    // somersault: signed angle change in the x-z plane about +y
    const double a0 = std::atan2(prevAxis_.x, prevAxis_.z), a1 = std::atan2(a.x, a.z);
    double d = a1 - a0;
    while (d > kPi) d -= 2 * kPi;
    while (d < -kPi) d += 2 * kPi;
    theta_ += d;
    prevAxis_ = a;
    // twist: angular velocity of the pelvis about the trunk long axis
    const Vec3 ax = normalized(a);
    psi_ += dot(k.omegaRoot, ax) * 0;  // integrated in step() with dt
}

void PassController::updateTwist(double dt) {
    // The turn itself, seen from the plane of the somersault, not the spin about
    // the long axis summed up: that reads up to 0.4 twists too much on a
    // full-full, where the axis leans. (With the axis across the track there is
    // no such angle: then the spin.)
    const auto k = sim_->kinematics();
    const double now = splitTurn(sim_->xstate().q).twist;
    if (std::fabs(k.R[Pelvis].col(2).y) < 0.95 && psiOk_) psi_ += wrapPi(now - turn_);
    else psi_ += dot(k.omegaRoot, normalized(k.origin[Head] - k.origin[Pelvis])) * dt;
    turn_ = now;
    psiOk_ = std::fabs(k.R[Pelvis].col(2).y) < 0.95;
}

void PassController::closeSkillLoads() {
    if (reports_.empty()) return;
    auto& r = reports_.back();
    r.peakMoment = loads_.peak();
    r.strengthRatio = loads_.worstRatio(strength_, &r.worstJoint);
    loads_.clearPeak();
}

void PassController::beginSkill(int idx) {
    clipAirPlaying_ = false;
    const int fall = fly_.fall;
    const double from = beginsAt(idx);
    fly_ = {};
    decided_ = false;
    fly_.fall = fall;   // (the landing begins with it)
    fly_.from = from;   // (and the handspring)
    twist_ = {};
    closeSkillLoads();
    // Down far too short for what was to come next: the pass ends here, with
    // the fall.
    if (idx > 0 && pass_[idx] != SkillId::Landing && clipDrivesFeet(idx) && fallClip()) {
        if (handsFirst_ || std::fabs(flyShort_) > pd("fallShort", 0.6)) {   // (not: turned for a landing, and then picked to go on)
            pass_.resize(idx + 1); variant_.resize(idx + 1); free_.resize(idx + 1); params_.resize(idx + 1); overrides_.resize(idx + 1);
            pass_[idx] = variant_[idx] = SkillId::Landing;
            free_[idx] = 0;
            overrides_[idx].clear();
            params_[idx] = buildParams(idx, {});
        }
    }
    cur_ = idx;
    bed_ = -1;
    // the last element lands on the landing mat at the end of the track
    sim_->setOnLandingMat(pass_[idx] == SkillId::Landing);
    SkillReport r;
    r.id = real(cur_);
    r.free = isFree(cur_);
    r.tStart = sim_->state().t;
    r.xStart = sim_->state().com.x;
    r.style = styleNow();
    reports_.push_back(r);
    tucked_ = opened_ = twisting_ = unwrapped_ = false;
    hold_ = Hold::None; twistPicked_ = 0; twistBy_ = TwistBy::Clip; armWay_.clear();
    twistTarget_ = 0;
    twistHeld_ = twistReleased_ = false;
    if (twistSettle_) { sim_->extTorque = nullptr; twistSettle_ = false; }
    peakGrf_ = 0;
    tContactStart_ = sim_->state().t;
    phase_ = Phase::FeetContact;
    onFeetTouchdown();
    vxArrive_ = sim_->state().vcom.x / pace_;
    pace_ = 1;
    if (isFree(cur_)) {
        flyAs(shapeSkill(held_, shift_));   // (what he holds by now is how he takes off)
        if (cur_ > 0 && skillSomersaults(real(cur_ - 1)) >= 1) params_[cur_] = buildParams(cur_, overrides_[cur_]);   // (how high he has come down from is known only now)
    }
    startContact(0);
}

// The feet contact of the current element, from its clip or simulated. since:
// how long he is on the floor already, when another element is picked just
// after the touchdown.
void PassController::startContact(double since) {
    guideEndOk_ = false;
    onTrampoline();
    {   // clip mode (kinematic contact) ahead: its takeoff targets are the
        // technique's "kin.X" keys (the fully simulated mode keeps X)
        auto c = clipOf(cur_);
        bool rootFeet = false;
        if (c) for (auto& ph : c->phases) if (ph.kind == "feet") { rootFeet = ph.hasRoot(); break; }
        if (rootFeet && cur_ > 0 && recordIdx_ < 0 && pd("clipKin", 1.0) > 0) {
            std::vector<std::pair<std::string, double>> kin;
            for (auto& kv : params_[cur_]) if (kv.first.rfind("kin.", 0) == 0) kin.push_back({kv.first.substr(4), kv.second});
            for (auto& kv : kin) params_[cur_][kv.first] = kv.second;
        }
    }
    installGuide(false);
    clipPhase_ = -1;
    kin_ = false;
    if (id() == SkillId::Landing && clipDrivesFeet(cur_)) {
        // The landing on the mat is the traced one while he comes down close
        // to its first pose. Too far short of it he goes down on hands and
        // knees, too far past it he sits down; anything else is simulated.
        double over = 0;
        const double off = landOff(clipOf(cur_)->phases.front(), &over);
        if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
            std::fprintf(stderr, "touchdown t=%.3f (planned %.3f), %.1f deg off, COM %.3f high\n", sim_->state().t, kinAirEnd_, deg(off), sim_->state().com.z);
        if (off > pd("landMost", 0.35) || handsFirst_ || fly_.fall) {
            if (!fly_.fall) fallOver_ = !handsFirst_ && over > 0;
            falling_ = canFall();
            if (!falling_) { clipEnter("", 0); return; }
        }
        sim_->extTorque = nullptr;   // (what onFeetTouchdown set up for a simulated one)
        sim_->muscles().resetGains();
    }
    clipEnter("feet", 0);
    if (clipPhase_ >= 0 && cur_ > 0 && recordIdx_ < 0 && pd("clipKin", 1.0) > 0) kinStart(since);
}

void PassController::onFeetTouchdown() {
    traceEvent(*sim_, "feet-down", skillName(id()), inRollout_);
    if (adaptive && autopilot && !inRollout_ && !(guided && pass_[0] == SkillId::RoundOff)) adaptContact(false);
    auto& m = sim_->motor();
    const double t = sim_->state().t;
    switch (id()) {
        case SkillId::RoundOff: break;  // starts on the hands, see reset()
        case SkillId::BackHandspring:
        case SkillId::Whip:
        case SkillId::BackTuck:
        case SkillId::DoubleBackTuck:
        case SkillId::BackLayout:
        case SkillId::FullTwist:
        case SkillId::DoubleFull: {
            const bool arched = id() == SkillId::BackHandspring || id() == SkillId::Whip;
            // legs: brief absorption then extension (track rebound), toes point
            for (int k : {KneeL, KneeR}) {
                m.moveDof(k, 0, p("kneeAbs"), t, 0.04);
                m.moveDof(k, 0, 0.0, t + p("tExt"), p("extTime"));
            }
            for (int a : {AnkleL, AnkleR}) m.moveDof(a, 0, 0.75, t + p("tExt") + 0.03, p("extTime"));
            for (int h : {HipL, HipR}) m.moveDof(h, 0, p("hipExt"), t, arched ? 0.09 : 0.1);
            const double spine = arched ? p("archSpine") : p("leanSpine");
            m.moveDof(Lumbar, 0, spine * 0.6, t, 0.1);
            m.moveDof(Thoracic, 0, spine * 0.4, t, 0.1);
            m.moveDof(Neck, 0, arched ? -0.4 : 0.0, t, 0.1);
            for (int s : {ShoulderL, ShoulderR}) {
                m.moveDof(s, 0, p("armSwing"), t, p("armTime"));
                m.moveDof(s, 1, 0.05, t, p("armTime"));
            }
            for (int e : {ElbowL, ElbowR}) m.moveDof(e, 0, 0.0, t, 0.08);
            if (id() == SkillId::FullTwist || id() == SkillId::DoubleFull) {
                // Contact twist (Yeadon 1993 part II): the feet push the track
                // tangentially to start some twist before takeoff. Modelled as
                // a yaw torque about the long axis, limited by foot friction
                // (mu * N * 0.08 m effective lever) and by contactTwist (N m).
                const double tq = p("contactTwist");
                sim_->extTorque = [this, tq](const State&, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
                    return steerTorque(k, F, true, tq);
                };
            } else {
                sim_->extTorque = [this](const State&, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
                    return steerTorque(k, F, false, 0.0);
                };
            }
            break;
        }
        case SkillId::Landing: {
            tLanding_ = t;
            absorbed_ = false;
            if (autopilot && p("assist") > 0) installLandingAssist();
            if (p("absorbDepth") > 0) {
                // Planned absorption [APPROXIMATION of landing technique]: the
                // athlete flexes knees and hips so the hips sink by about
                // absorbDepth while the downward speed is taken out, a
                // roughly even deceleration over T = 2 D / v. The knees are
                // already flexing at touchdown (pre-landing flexion,
                // absorbPre of the rate that matches the fall), so the legs
                // do not hit the mat as stiff struts. Muscles keep normal
                // stiffness and follow the plan within their strength.
                const auto k = sim_->kinematics();
                const double vz = std::max(1.0, -sim_->state().vcom.z);
                const double D = p("absorbDepth");
                const double T = std::clamp(2.0 * D / vz, 0.12, 0.5);
                absorbT_ = T;
                for (int side = 0; side < 2; ++side) {
                    const int th = side ? ThighR : ThighL, sh = side ? ShankR : ShankL, ft = side ? FootR : FootL;
                    const double a = norm(k.origin[sh] - k.origin[th]), b = norm(k.origin[ft] - k.origin[sh]);
                    const int kj = side ? KneeR : KneeL, hj = side ? HipR : HipL;
                    const double q = sim_->jointAngle(kj, 0);
                    const double l0 = std::sqrt(a * a + b * b + 2 * a * b * std::cos(q));
                    const double l1 = std::max(0.25, l0 - D);
                    const double c1 = std::clamp((l1 * l1 - a * a - b * b) / (2 * a * b), -1.0, 1.0);
                    const double kEnd = std::min(std::acos(c1), p("absorbKnee"));
                    const double dldk = a * b * std::sin(std::max(q, 0.2)) / l0;
                    const double rate = p("absorbPre") * vz / dldk;
                    sim_->motor().restartDof(kj, 0, t, q, rate, T);
                    sim_->motor().moveDof(kj, 0, kEnd, t, T);
                    const double qh = sim_->jointAngle(hj, 0);
                    sim_->motor().restartDof(hj, 0, t, qh, p("absorbPre") * (p("absorbHip") - qh) * 1.5 / T, T);
                    sim_->motor().moveDof(hj, 0, p("absorbHip"), t, T);
                }
                // arms come forward and down, hands toward the knees (video:
                // hands near the knees in the squat, then rise); trunk bends
                // forward over the thighs
                for (int s2 : {ShoulderL, ShoulderR}) m.moveDof(s2, 0, p("armsFwd"), t, T);
                for (int e : {ElbowL, ElbowR}) m.moveDof(e, 0, 0.3, t, T);
                m.moveDof(Neck, 0, 0.3, t, T);
                m.moveDof(Lumbar, 0, 0.6 * pd("absorbSpine", 0.3), t, T);
                m.moveDof(Thoracic, 0, 0.4 * pd("absorbSpine", 0.3), t, T);
                for (int j : {HipL, HipR, KneeL, KneeR}) {
                    sim_->muscles().kpScale[j] = p("landStiff");
                    sim_->muscles().kdScale[j] = p("landDamp");
                }
                for (int j : {AnkleL, AnkleR}) sim_->muscles().kdScale[j] = p("landAnkleDamp");
                break;
            }
            absorbT_ = 0;
            Pose land = makePose(0.3, p("armsFwd"), p("absorbHip"), p("absorbKnee"), -0.2);
            m.moveTo(land, t, p("absorbTime"));
            // yielding legs: low stiffness, high damping (eccentric absorption)
            // Absorption phase: legs act as dampers (little spring-back), until
            // the downward speed is gone; then they hold the squat (see
            // landingBalance).
            for (int j : {HipL, HipR, KneeL, KneeR}) {
                sim_->muscles().kpScale[j] = p("landStiff");
                sim_->muscles().kdScale[j] = p("landDamp");
            }
            // ankles keep their stiffness (no slam into the end stop) but damp more
            for (int j : {AnkleL, AnkleR}) sim_->muscles().kdScale[j] = p("landAnkleDamp");
            break;
        }
        default: break;   // the others come from clips
    }
}

void PassController::onTakeoff() {
    if (id() == SkillId::BackHandspring || id() == SkillId::RoundOff) clipEnter("air", 0);
    else
    {   // clip: air phase stretched to the predicted flight (COM back to
        // about its takeoff height less clipLandDz)
        const auto& st0 = sim_->state();
        const double vz = st0.vcom.z, dz = pd("clipLandDz", 0.05);
        clipEnter("air", (vz + std::sqrt(std::max(0.0, vz * vz + 2 * 9.81 * dz))) / 9.81);
    }
    traceEvent(*sim_, "feet-off", skillName(id()), inRollout_);
    clearGuide();
    spotHave_ = false;
    auto& m = sim_->motor();
    const double t = sim_->state().t;
    auto& r = reports_.back();
    const bool handSkill = id() == SkillId::BackHandspring || id() == SkillId::RoundOff;
    r.tFeetOff = t;
    {
        const auto k = sim_->kinematics();
        const Vec3 z = k.R[Pelvis].col(2);
        r.leanFeetOff = std::atan2(z.x, z.z);
        const Vec3 hip = (k.origin[ThighL] + k.origin[ThighR]) * 0.5;
        const Vec3 ank = (k.origin[FootL] + k.origin[FootR]) * 0.5;
        r.legFeetOff = deg(std::atan2(ank.x - hip.x, hip.z - ank.z));
        r.hipFeetOff = deg(0.5 * (sim_->jointAngle(HipL, 0) + sim_->jointAngle(HipR, 0)));
        r.vFeetOff = sim_->state().vcom;
    }
    if (!handSkill) sim_->extTorque = nullptr;
    if (!handSkill) {
        r.tTakeoff = t;
        r.beat = isFree(cur_) ? beatOff(cur_) : 0;
        r.contactTime = t - tContactStart_;
        r.peakGrf = peakGrf_;
        r.vTakeoff = sim_->state().vcom;
        r.pace = pace_;
        r.LTakeoff = sim_->state().L;
        r.comTakeoff = sim_->state().com.z;
        thetaTakeoff_ = theta_;
        psiTakeoff_ = psi_;
        facing0_ = wrapPi(splitTurn(sim_->xstate().q).twist - kPi);
    }
    switch (id()) {
        case SkillId::BackHandspring: {
            // first flight: keep arched, reach back for the floor
            // (arms thrown past vertical and the upper back and head extended
            // reach the floor earlier: reachShoulder, reachArch)
            Pose reach = m.pose(t);
            setBoth(reach, ShoulderL, ShoulderR, {pd("reachShoulder", kPi), 0.1, 0});
            for (int h : {HipL, HipR}) reach[h] = {p("hipExt") * 0.6, 0, 0};
            for (int k : {KneeL, KneeR}) reach[k] = {0.05, 0, 0};
            reach[Thoracic][0] += pd("reachArch", 0.0);
            reach[Neck][0] = std::min(reach[Neck][0], -0.4 + pd("reachArch", 0.0));
            setBoth(reach, WristL, WristR, {wristSupport(), 0, 0});  // hands flat on the floor
            // forearm turn as the hand support was tuned with (0; the
            // forearm-turn joint came later, 2026-12-22)
            reach[ElbowL].z = pd("supportForearm", 0.0); reach[ElbowR].z = pd("supportForearm", 0.0);
            m.moveTo(reach, t, 0.08);
            phase_ = Phase::Flight1;
            return;
        }
        case SkillId::RoundOff:
            phase_ = Phase::Flight1;
            return;
        case SkillId::Whip: {
            // straight, slightly arched plank with the arms by the head (QA v8: the
            // deep back-bend and the early pike read as too quick)
            Pose fl = makePose(pd("whipArch", -0.15), kPi, pd("whipHip", -0.1), 0.05, 0.6);
            fl[Neck] = {-0.5, 0, 0};   // head thrown back, looking for the floor behind
            m.moveTo(fl, t, 0.1);
            break;
        }
        case SkillId::BackTuck:
        case SkillId::DoubleBackTuck: {
            Pose tk = tuckPose();
            m.moveTo(tk, t + p("tTuck"), p("tuckTime"));
            break;
        }
        case SkillId::BackLayout:
        case SkillId::FullTwist:
        case SkillId::DoubleFull: {
            Pose lay = makePose(p("flightArch"), kPi, 0.0, 0.0, 0.6);
            m.moveTo(lay, t, 0.1);
            // arms come down to the sides in a plain layout (common technique)
            if (p("twists") == 0) {
                for (int s : {ShoulderL, ShoulderR}) m.moveDof(s, 1, kPi, t + 0.12, 0.25);
                (void)p("armsDown");
            }
            break;
        }
        default: break;
    }
    phase_ = Phase::Flight;
    tPhase_ = t;
    if (pass_[cur_ + 1] == SkillId::Landing) sim_->setOnLandingMat(true);
    applyPendingInputs();
}

void PassController::applyPendingInputs() {
    auto pend = std::move(pendingInputs_);
    pendingInputs_.clear();
    for (Input in : pend) input(in);
}

Vec3 PassController::steerTorque(const Kinematics& k, const std::vector<Vec3>& F, bool twisting, double contactTwist) const {
    // Steering in support [APPROXIMATION]. A tumbler keeps the pass straight
    // by turning the hips/shoulders against the floor and pushing harder with
    // one foot or hand. That is modelled as a torque on the body, PD on the
    // heading (twist about the long axis, so the body faces back down the
    // track) and on the roll (long axis tipped out of the sagittal plane),
    // limited by what the contacts can transmit: twist <= mu N r, roll <= N r,
    // with r = 0.15 m for the hands (shoulder-width placement) and 0.08 m for
    // the feet (half foot width). Zero in flight (N = 0). Only with the
    // autopilot; a skill with contact twist keeps its own twist torque.
    if (!autopilot) {
        if (!twisting) return {};
    }
    const auto& cps = sim_->body().contacts();
    double Nh = 0, Nf = 0;
    for (size_t j = 0; j < F.size() && j < cps.size(); ++j) {
        if (F[j].z <= 0) continue;
        if (isHand(cps[j].seg)) Nh += F[j].z; else Nf += F[j].z;
    }
    const double N = Nh + Nf;
    if (N <= 0) return {};
    const double r = (Nh * 0.15 + Nf * 0.08) / N;
    const Vec3 ax = normalized(k.origin[Head] - k.origin[Pelvis]);
    const Vec3 w = k.omegaRoot;
    Vec3 tau;
    // twist: pelvis lateral axis toward -y (facing back down the track)
    double twistTau = twisting ? contactTwist : 0.0;
    if (!twisting && autopilot) {
        const Vec3 ly = k.R[Pelvis].col(1);
        Vec3 ld = Vec3{0, -1, 0} - ax * dot(Vec3{0, -1, 0}, ax);
        if (norm(ld) > 0.2) {
            ld = normalized(ld);
            const double e = std::atan2(dot(cross(ly, ld), ax), dot(ly, ld));
            const double I = dot(ax, k.inertia * ax);
            twistTau = I * (p("steerKp") * e - p("steerKd") * dot(w, ax));
        }
    }
    const double tLim = sim_->track().mu * N * r;
    tau += ax * std::clamp(twistTau, -tLim, tLim);
    // roll: bring the long axis back into the x-z plane (not for twisting
    // takeoffs, whose contact twist deliberately tilts the body)
    if (autopilot && !twisting) {
        Vec3 u = cross(ax, Vec3{0, 1, 0});
        if (norm(u) > 0.2) {
            u = normalized(u);
            const double e = std::asin(std::clamp(ax.y, -1.0, 1.0));
            const double I = dot(u, k.inertia * u);
            const double rollTau = -I * (p("steerKp") * e + p("steerKd") * dot(w, u));
            const double rLim = N * r;
            tau += u * std::clamp(rollTau, -rLim, rLim);
        }
    }
    return tau;
}

void PassController::onHandTouchdown() {
    kinAir_ = false;
    clipAirPlaying_ = false;
    clipEnter("hands", 0);
    traceEvent(*sim_, "hands-down", skillName(id()), inRollout_);
    if (clipDrivesHands() && clipPhase_ > 0) {   // the whole hand contact is the clip's
        const auto k = sim_->kinematics();
        const Vec3 z = k.R[Pelvis].col(2);
        auto& r = reports_.back();
        phase_ = Phase::HandContact;
        tPhase_ = sim_->state().t;
        r.preHandFlight = tPhase_ - r.tFeetOff;
        r.leanHands = std::atan2(z.x, z.z);
        r.comHands = sim_->state().com.z;
        snapPending_ = false;
        kinStart();
        return;
    }
    if (adaptive && autopilot && !inRollout_ && !(guided && pass_[0] == SkillId::RoundOff)) adaptContact(true);
    auto& m = sim_->motor();
    const double t = sim_->state().t;
    phase_ = Phase::HandContact;
    tPhase_ = t;
    // Arms carry the body during support: shoulder flexion becomes
    // torque-driven (strength-limited) while the hands are down.
    for (int sh : {ShoulderL, ShoulderR}) sim_->setJointFree(sh, true);
    if (reports_.back().tFeetOff > 0) reports_.back().preHandFlight = t - reports_.back().tFeetOff;
    {
        const auto k = sim_->kinematics();
        const Vec3 z = k.R[Pelvis].col(2);
        reports_.back().leanHands = std::atan2(z.x, z.z);
        reports_.back().comHands = sim_->state().com.z;
    }
    // Snap-down / repulsion: legs whip down (hip flexion), shoulders push.
    Pose snap = m.pose(t);
    for (int h : {HipL, HipR}) snap[h] = {p("snapHip"), 0, 0};
    for (int k : {KneeL, KneeR}) snap[k] = {0.0, 0, 0};
    for (int a : {AnkleL, AnkleR}) snap[a] = {0.4, 0, 0};
    snap[Lumbar] = {0.15, 0, 0};
    snap[Thoracic] = {0.1, 0, 0};
    snap[Neck] = {0.2, 0, 0};   // head comes back in as the legs snap down
    // Handspring with feedback (autopilot): the snap starts when the hips
    // pass over the hands (COM snapX m beyond the hand midpoint in the
    // direction of travel), so a fast or slow arrival on the hands is
    // answered with an early or late snap; see step(). Otherwise it starts
    // at touchdown as before.
    snapPending_ = id() == SkillId::BackHandspring && autopilot && p("snapFb") > 0;
    if (!snapPending_) {
        m.moveTo(snap, t, p("snapTime"), &kLegs);
        m.moveTo(snap, t, p("snapTime"), &kSpine);
    }
    // Shoulders: during support the arms are kept near vertical under the
    // shoulders (reactive technique, see step()), offset by shoulderPush.
    if (id() != SkillId::RoundOff && autopilot)
        sim_->extTorque = [this](const State&, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
            return steerTorque(k, F, false, 0.0);
        };
    if (id() == SkillId::RoundOff) {
        // Legs join and the body makes its half turn over the hands. The turn is
        // produced by a yaw torque from the hands, limited by friction
        // (approximation of the real hand-placement mechanics; see README).
        const double t0 = t;
        const double entryTwist = p("entryTwist");
            yawTorqueOn_ = true;
            yawStart_ = psi_;
            yawTarget_ = psi_ + kPi;
            const double halfTurnTime = p("halfTurnTime");
            const double tauMax = p("yawTorqueMax");
            // Feedback on the heading (pelvis lateral axis toward -y, i.e.
            // facing back down the track) and on the twist rate: the hands
            // finish the half turn and brake it, limited by friction
            // (support points ~0.3 m apart: torque <= mu N 0.15) and yawTorqueMax.
            (void)halfTurnTime; (void)t0; (void)entryTwist;
            const double kp = p("roKp"), kd = p("roKd"), roYawMin = pd("roYawMin", 0.0);
            sim_->extTorque = [this, tauMax, kp, kd, roYawMin](const State&, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
                if (!yawTorqueOn_) return {};
                const Vec3 ax = normalized(k.origin[Head] - k.origin[Pelvis]);
                const Vec3 ly = k.R[Pelvis].col(1);
                Vec3 ld = Vec3{0, -1, 0} - ax * dot(Vec3{0, -1, 0}, ax);
                if (norm(ld) < 0.2) return {};
                ld = normalized(ld);
                const double e = std::atan2(dot(cross(ly, ld), ax), dot(ly, ld));
                const double Izz = dot(ax, k.inertia * ax);
                double tau = Izz * (kp * e - kd * dot(k.omegaRoot, ax));
                double N = 0;
                for (const auto& f : F) N += f.z;
                // lunge entry: the turn on the hands comes from the hand placement
                // sequence (one hand, then the other: a wide base), which the
                // point contacts don't capture; allow at least roYawMin N m while
                // loaded [APPROXIMATION, Mads OK'd bending realism for the look]
                const double lim = N > 50 ? std::max(std::min(tauMax, sim_->track().mu * N * 0.15), roYawMin) : 0.0;
                if (std::getenv("TUMBLE_RO_DEBUG")) std::fprintf(stderr, "ro steer e=%.2f w=%.2f tau=%.0f lim=%.0f Izz=%.2f\n", e, dot(k.omegaRoot, ax), tau, lim, Izz);
                return ax * std::clamp(tau, -lim, lim);
            };
        // legs join overhead into an arch, then snap down (hip flexion, hollow)
        Pose join = m.pose(t);
        join[HipL] = {p("archHip"), 0, 0};
        join[HipR] = {p("archHip"), 0, 0};
        join[KneeL] = {0, 0, 0};
        join[KneeR] = {0, 0, 0};
        join[Lumbar] = {p("archSpine") * 0.6, 0, 0};
        join[Thoracic] = {p("archSpine") * 0.4, 0, 0};
        const double jd = pd("joinDelay", 0.0);   // lunge entry: wide split first, legs join late
        if (jd > 0) {
            for (int h : {HipL, HipR}) m.moveDof(h, 0, p("archHip"), t + jd, p("joinTime"));
            for (int kk : {KneeL, KneeR}) m.moveDof(kk, 0, 0.0, t + jd, p("joinTime"));
            m.moveDof(Lumbar, 0, p("archSpine") * 0.6, t + jd, p("joinTime"));
            m.moveDof(Thoracic, 0, p("archSpine") * 0.4, t + jd, p("joinTime"));
        } else {
            m.moveTo(join, t, p("joinTime"), &kLegs);
            m.moveTo(join, t, p("joinTime"), &kSpine);
        }
        for (int h : {HipL, HipR}) m.moveDof(h, 0, p("snapHip"), t + jd + p("snapDelay"), p("snapTime"));
        m.moveDof(Lumbar, 0, 0.15, t + jd + p("snapDelay"), p("snapTime"));
        m.moveDof(Thoracic, 0, 0.1, t + jd + p("snapDelay"), p("snapTime"));
    }
    installGuide(true);
}

void PassController::onHandTakeoff() {
    {   // clip: air phase stretched to the predicted flight (COM back to
        // about its takeoff height less clipLandDz)
        const auto& st0 = sim_->state();
        const double vz = st0.vcom.z, dz = pd("clipLandDz", 0.05);
        clipEnter("air", (vz + std::sqrt(std::max(0.0, vz * vz + 2 * 9.81 * dz))) / 9.81);
    }
    traceEvent(*sim_, "hands-off", skillName(id()), inRollout_);
    clearGuide();
    for (int sh : {ShoulderL, ShoulderR}) sim_->setJointFree(sh, false);
    auto& m = sim_->motor();
    const double t = sim_->state().t;
    for (int w : {WristL, WristR}) m.moveDof(w, 0, 0.0, t, 0.12);
    auto& r = reports_.back();
    r.tTakeoff = t;
    r.vTakeoff = sim_->state().vcom;
    r.LTakeoff = sim_->state().L;
    r.comTakeoff = sim_->state().com.z;
    r.contactTime = t - tPhase_;
    thetaTakeoff_ = theta_;
    psiTakeoff_ = psi_;
    phase_ = Phase::Flight;
    tPhase_ = t;
    pendingInputs_.clear();   // no tuck or twist in a handspring's snap-down
    if (pass_[cur_ + 1] == SkillId::Landing) sim_->setOnLandingMat(true);
    // prepare for the next touchdown: into the posture the next element's
    // technique starts from (or legs slightly flexed, arms forward-up, before
    // the final landing)
    // snapNext*: the snap-down posture into the next element (defaults =
    // entryPose(), the posture each element's technique was tuned from)
    const Pose land = pass_[cur_ + 1] == SkillId::Landing
                          ? makePose(0.15, p("landShoulder"), p("landHip"), p("landKnee"), 0.3)
                          : makePose(pd("snapNextSpine", 0.2), pd("snapNextArms", 2.6), pd("snapNextHip", 0.5), pd("snapNextKnee", 0.2), 0.3);
    m.moveTo(land, t + 0.02, pd("snapNextTime", 0.15));
}

void PassController::input(Input in) {
    auto& m = sim_->motor();
    const double t = sim_->state().t;
    if (in == Input::TwistHold || in == Input::TwistRelease) shift_ = in == Input::TwistHold;
    if (fronting_) { if (in == Input::TwistHold || in == Input::TwistRelease) front_.twist(shift_); return; }
    if (isFree(cur_)) {   // (decided in the air, see hold(); what is held as he takes off counts from then on)
        if (in != Input::TwistHold && in != Input::TwistRelease) return;
        if (phase_ == Phase::Flight && kinAir_ && clipAirPlaying_ && flyToClip_) airTwist(shift_);
        else keysOnFloor(0);
        return;
    }
    if (playing_) return;   // (nothing to shape in the round-off)
    if (phase_ != Phase::Flight) {
        // pressed before takeoff (contact, or the first flight and hand
        // support of a handspring): applied as soon as the final flight starts
        if (in == Input::Tuck || in == Input::Twist || in == Input::TwistHold || in == Input::TwistRelease) pendingInputs_.push_back(in);
        return;
    }
    const SkillId sk = real(cur_);
    if ((in == Input::TwistHold || in == Input::Twist || in == Input::TwistRelease || in == Input::Unwrap) && twistFamily(sk) &&
        flyToClip_ && clipAirPlaying_ && pd("holdTwist", 1.0) > 0) { holdTwist(in); return; }
    if (in == Input::Tuck && flyToClip_ && (sk == SkillId::BackTuck || sk == SkillId::DoubleBackTuck || sk == SkillId::FullFullTuck || sk == SkillId::TripleBackTuck))
        return;   // he tucks already, as planned
    if ((in == Input::Twist || in == Input::TwistHold || in == Input::TwistRelease) && flyToClip_ && clipAirPlaying_) {
        twistTarget_ = skillTwists(sk);   // he twists already (or not at all), as planned
        return;
    }
    if (in != Input::Push) { flyPlan_.q.clear(); flyToClip_ = false; }   // from here on he turns as his new shape makes him, and the autopilot opens
    switch (in) {
        case Input::Tuck:
            if (!tucked_) { tucked_ = true; m.moveTo(tuckPose(), t, p("tuckTime")); }
            break;
        case Input::Open: {
            if (opened_) break;
            opened_ = true;
            applyOpen(m, t);
            if (twisting_) unwrapped_ = true;
            break;
        }
        case Input::Twist: {
            if (twisting_) break;
            twisting_ = true;
            // Asymmetric arm action (Yeadon 1993): the left arm comes down first
            // (tilts the body), then the right arm follows. Both fold in front of
            // the chest, forearms crossed (the twist wrap tumblers use), which
            // keeps the longitudinal inertia low. Wrap angles: grid search for
            // hands crossed ~19 cm in front of the shoulder line, elbows outside
            // the trunk (flex 0.20, abd 0.35, rot -0.90, elbow 2.25 rad).
            const double lag[2] = {0.0, p("armLagTime")};
            const int sh[2] = {ShoulderL, ShoulderR}, el[2] = {ElbowL, ElbowR};
            for (int i = 0; i < 2; ++i) {
                m.moveDof(sh[i], 0, 0.20, t + lag[i], p("wrapTime"));
                m.moveDof(sh[i], 1, 0.35, t + lag[i], p("wrapTime"));
                m.moveDof(sh[i], 2, -0.90, t + lag[i], p("wrapTime"));
                m.moveDof(el[i], 0, 2.25, t + lag[i], p("wrapTime"));
            }
            // lateral spine bend toward the dropped arm adds tilt [technique]
            m.moveDof(Lumbar, 1, 0.12, t, 0.12);
            break;
        }
        case Input::Push: break;
        case Input::TwistHold:
            twistHeld_ = true; twistReleased_ = false;
            input(Input::Twist);
            break;
        case Input::TwistRelease: {
            if (!twisting_ || unwrapped_) { twistHeld_ = false; break; }
            twistHeld_ = false;
            if (!twistSnap) { unwrapArms(t); break; }
            // Coach: the nearest half turn at or past what the unwrap would
            // finish now; if the landing comes first, the most that is reachable
            double reach, lead, done, tl;
            twistReach(reach, lead, done, tl);
            double tgt = std::max(0.5, std::ceil((done + lead) * 2.0 - 1e-6) / 2.0);
            if (tgt > reach + 0.25) tgt = std::max(0.5, std::round(reach * 2.0) / 2.0);
            twistTarget_ = tgt;
            twistReleased_ = true;
            installTwistSettle();
            break;
        }
        case Input::Unwrap:
            if (twisting_ && !unwrapped_) unwrapArms(t);
            twistHeld_ = false;
            break;
    }
}

void PassController::flightUpdate() {
    if (!autopilot) return;
    // big skills fly their clip's shape (tuck, open, twist); the player's
    // inputs still act on top of it
    if (clipAirPlaying_ && real(cur_) != pass_[cur_] && !(pd("bigSpot", 0) > 0 && pass_[cur_ + 1] == SkillId::Landing)) return;
    // (a flight planned into the next element's first pose opens by itself; the
    // autopilot only starts and stops the twist there)
    const bool open = !flyToClip_;
    const double t = sim_->state().t;
    const double rot = theta_ - thetaTakeoff_;
    {
        // Spotting the floor: a salto that has not opened yet opens when the
        // floor is about 0.12 s away, so the legs are flexed at touchdown (a
        // straight-legged landing cannot absorb and bounces off).
        const SkillId sk = id();
        const bool salto = sk == SkillId::BackLayout || sk == SkillId::FullTwist || sk == SkillId::DoubleFull ||
                           sk == SkillId::BackTuck || sk == SkillId::DoubleBackTuck;
        const auto& st = sim_->state();
        if (salto && open && !opened_ && pass_[cur_ + 1] == SkillId::Landing && p("spot") > 0 && !inRollout_) {
            // predictive spotting before the final landing: open as soon as
            // opening now gives the target angular momentum about the feet
            const double nSom = (sk == SkillId::DoubleBackTuck ? 2.0 : 1.0);
            const bool twistDone = !(sk == SkillId::FullTwist || sk == SkillId::DoubleFull) || unwrapped_;
            if (twistDone && rot > (nSom - 0.6) * 2 * kPi && t >= tNextSpot_) {
                tNextSpot_ = t + 0.01;
                // Two levers: when to open, and where the arms go (overhead slows
                // the rotation, forward speeds it up). Predict both extremes.
                // target belongs to the landing technique (next element)
                const double target = params_[cur_ + 1].at("landH");
                const double armUp = kPi, armFwd = 1.4;
                const double hUp = predictLandingH(true, armUp), hFwd = predictLandingH(true, armFwd);
                double d;            // best achievable error if we open now
                double arms = armFwd;
                if (target <= hUp) { d = hUp - target; arms = armUp; }
                else if (target >= hFwd) { d = hFwd - target; arms = armFwd; }
                else { d = 0; arms = armUp + (armFwd - armUp) * (target - hUp) / (hFwd - hUp); }
                if (std::getenv("TUMBLE_DEBUG"))
                    std::fprintf(stderr, "spot t=%.3f rot=%.2f H(up)=%.1f H(fwd)=%.1f err=%.1f\n", t, rot / (2 * kPi), hUp, hFwd, d);
                const bool crossed = spotHave_ && ((d >= 0) != (spotPrev_ >= 0));
                const bool worse = spotHave_ && std::fabs(d) > std::fabs(spotPrev_) + 0.5;
                if (d == 0 || crossed || worse) {
                    opened_ = true;
                    flyPlan_.q.clear();
                    applyOpen(sim_->motor(), t, arms);
                    if (twisting_) unwrapped_ = true;
                }
                spotPrev_ = d; spotHave_ = true;
            }
            if (!opened_ && st.vcom.z < 0 && (st.com.z - 1.0) / -st.vcom.z < 0.12) input(Input::Open);  // backup
        } else if (salto && open && !opened_ && st.vcom.z < 0 && (st.com.z - 1.0) / -st.vcom.z < 0.12) input(Input::Open);
    }
    switch (id()) {
        case SkillId::Whip:
            // the clip's air phase has its own snap-down (a moveTo here would
            // drop it and freeze the flight)
            if (clipAirPlaying_) break;
            if (!opened_ && theta_ - thetaTakeoff_ > 0 && rot > p("snapAngle") - kPi) {
                opened_ = true;
                Pose snap = pass_[cur_ + 1] == SkillId::Landing
                                ? makePose(0.1, p("landShoulder"), 0.45, p("landKnee"), 0.3)
                                : makePose(pd("snapNextSpine", 0.2), pd("snapNextArms", 2.6), pd("snapNextHip", 0.5), pd("snapNextKnee", 0.2), 0.3);
                snap[Neck] = {0.25, 0, 0};   // head comes back in with the snap-down
                sim_->motor().moveTo(snap, t, p("snapTime"));
            }
            break;
        case SkillId::BackTuck:
        case SkillId::DoubleBackTuck:
            if (open && !opened_ && rot > p("openAngle")) input(Input::Open);
            break;
        case SkillId::BackLayout:
        case SkillId::FullTwist:
        case SkillId::DoubleFull: {
            const double twists = p("twists");
            if (twists > 0 && !twisting_ && !flyTwist_ && t - tPhase_ > p("twistStart")) input(Input::Twist);   // (some clips bring the twist)
            if (twists > 0 && twisting_ && !unwrapped_ && !twistHeld_ && !twistReleased_ && (psi_ - psiTakeoff_) > twists * 2 * kPi - p("unwrapLead") * 2 * kPi * 0.5) {
                // unwrap before twist completes
                unwrapArms(t);
            }
            if (open && !opened_ && rot > p("pikeAngle")) input(Input::Open);
            break;
        }
        default: break;
    }
}

bool PassController::tooLateToChoose() const {
    // The current element shapes its takeoff and snap-down for what follows
    // (its "prev." keys and the guided contact). Once its feet have left the
    // track that can no longer be carried out: a later choice gave a double
    // back without rotation, or a salto out of a handspring landing on the
    // hands (2026-12-22). Refuse it; the pass goes on as chosen.
    // The round-off's reference motion lands the same whatever follows, so
    // there the choice stays open until the feet are down.
    // An element played from its clip can take any end: its flight is aimed at
    // whatever comes next, until the touchdown.
    if (playing_ || fronting_ || kin_ || (kinAir_ && clipAirPlaying_)) return false;
    return phase_ == Phase::Flight1 || phase_ == Phase::HandContact || phase_ == Phase::Flight;
}

void PassController::unwrapArms(double t) {
    // open the wrap: arms forward and up (as elite tumblers do; QA A7: arms
    // flung out sideways looked wrong), elbows straight. Arms away from the
    // long axis stop the twist either way.
    auto& m = sim_->motor();
    flyPlan_.q.clear();
    for (int s : {ShoulderL, ShoulderR}) {
        m.moveDof(s, 0, pd("unwrapFlex", 1.9), t, 0.12); m.moveDof(s, 1, pd("unwrapAbd", 0.35), t, 0.12); m.moveDof(s, 2, 0.0, t, 0.12);
    }
    for (int e : {ElbowL, ElbowR}) m.moveDof(e, 0, 0.0, t, 0.12);
    m.moveDof(Lumbar, 1, 0.0, t, 0.12);
    unwrapped_ = true;
}

// The current element goes on as this one.
void PassController::flyAs(SkillId v) {
    if (v == real(cur_)) return;
    // (a badly timed takeoff costs more in a harder element)
    const double miss = flyMiss_ * (gradeRot(v) / gradeRot(real(cur_)) - 1);
    flyMiss_ += miss; flyShort_ += miss;
    variant_[cur_] = v; pass_[cur_] = baseSkill(v);
    params_[cur_] = buildParams(cur_, overrides_[cur_]);
    if (!reports_.empty()) reports_.back().id = v;
    flyTwist_ = skillTwists(v) > 0;
}

// The fastest twist in the flight as it is planned (rad/s).
double PassController::planSpin() const {
    double most = 0;
    for (size_t k = 1; k < flyPlan_.q.size(); ++k)
        most = std::max(most, std::fabs(wrapPi(splitTurn(flyPlan_.q[k]).twist - splitTurn(flyPlan_.q[k - 1]).twist)) / flyPlan_.h);
    return most;
}

// Where in the clip the arms are when the rest of him is at s.
double PassController::armAt(double s) const {
    if (armWay_.empty()) return s;
    if (s <= armWay_.front().first) return armWay_.front().second;
    for (size_t i = 1; i < armWay_.size(); ++i)
        if (s < armWay_[i].first) {
            const auto &a = armWay_[i - 1], &b = armWay_[i];
            return a.second + (b.second - a.second) * (s - a.first) / (b.first - a.first);
        }
    return armWay_.back().second;
}

// The twists he ends up with if Shift is let go now: the next number he can
// still open for, half turns in a single and whole ones in a double. (Just one
// half only where it was tapped, a half ends the pass.)
double PassController::twistNow() const {
    const double T = flyT0_ + flyT_ - sim_->state().t, made = psi_ - psiTakeoff_ + facing0_;
    const double rate = twistRate(sim_->xstate().q, sim_->xstate().w0);
    const bool tap = sim_->state().t - holdT0_ < pd("holdTap", 0.13);
    for (const auto& b : twistFamily(real(cur_))->by) {
        const double n = b.first;
        if (n > (tap ? holdLeast_ : std::max(1.0, holdLeast_)) - 0.1 && n < holdMost_ - 0.1 && canFinish(rate, n * 2 * kPi - made, T)) return n;
    }
    return holdMost_;
}

// Hold-to-twist (Mads: holding Shift starts the twist, it goes on while held).
// The layout, 1/2, 1/1, 1 1/2 and double full are one athlete with the same
// takeoff and flight in the videos, and so are the double straight, full-in,
// full-out, full-full and Miller. While Shift is held he flies the one with
// the most twists (or, pressed later in the air, into as many whole twists as
// there is time for); let go, the arms open and the twist runs out on the next
// number he can make, never fewer than were picked at the takeoff. A half or
// 1 1/2 lands facing forward and ends the pass.
void PassController::holdTwist(Input in) {
    const double t = sim_->state().t, T = flyT0_ + flyT_ - t, s = flyS0_ + (1 - flyS0_) * std::clamp((t - flyT0_) / flyT_, 0.0, 1.0);
    if (T < 0.05 || pd("holdTwist", 1.0) <= 0) return;
    const TwistFamily& family = *twistFamily(real(cur_));
    if (in == Input::TwistHold || in == Input::Twist) {
        if (hold_ != Hold::None) return;   // once in a salto
        const double rate = twistRate(sim_->xstate().q, sim_->xstate().w0), made = psi_ - psiTakeoff_ + facing0_, has = skillTwists(real(cur_));
        const double in = armsIn(T), open = std::max(in, T - 0.45);
        const SkillId was = real(cur_);
        const bool late = s > family.lateFrom;
        bool atOnce = false;
        double n = family.by.back().first;
        for (; n > has + 0.6; --n) {
            const double left = n * 2 * kPi - made;
            if (std::fabs(left) > pd("holdSpin", kTwistMost) * T) continue;   // not even at full speed all the way
            flyAs(family.with(n, late));
            // (as good as from the takeoff: along with the clip)
            atOnce = s < 0.1 && followTwist(ClipTurns(clipOf(cur_)->phases[clipPhase_]), s, rate, left, T).most <= pd("clipSpin", kClipTwistMost);
            if (atOnce || startTwist(rate, left, T, in, open).most <= pd("holdSpin", kTwistMost)) break;
        }
        if (n < has + 0.6) { flyAs(was); return; }   // no time for another whole twist: Shift is for the next element then
        hold_ = Hold::On; twistHeld_ = true;
        holdLeast_ = std::max(family.by[1].first, has); holdMost_ = n; holdT0_ = t; holdIn_ = in; holdLate_ = late;
        const Wrap w = wrapOf(real(cur_));
        if (!atOnce) armWay_ = {{s, w.in}, {s + (1 - s) * open / T, w.out}, {1, 1}};
        pickTwist(n, atOnce ? TwistBy::Clip : TwistBy::Start, atOnce ? 0.15 : in);
        return;
    }
    if (hold_ != Hold::On) return;
    hold_ = Hold::Off; twistHeld_ = false; twistReleased_ = true;
    const double n = twistTarget_ = twistNow();
    flyAs(family.with(n, holdLate_));
    // As in that clip where he is about there; else the arms open now (or a
    // little later, if they are not in yet) and wait up there for the landing.
    const double rate = twistRate(sim_->xstate().q, sim_->xstate().w0), left = n * 2 * kPi - (psi_ - psiTakeoff_) - facing0_;
    const auto c = clipOf(cur_);
    const ClipTurns turns(c->phases[clipPhase_]);
    const double all = turns.at(1).twist - turns.at(s).twist, f = all > 0.1 ? left / all : 0.0;
    const double own = f * (turns.at(s + 0.01).twist - turns.at(s).twist) / 0.01 * (1 - s) / T;
    const bool along = s < 0.98 && f > 0.8 && f < 1.25 && std::fabs(rate - own) < 6;
    const bool in2 = t - holdT0_ >= 0.8 * holdIn_;
    const Wrap w = wrapOf(real(cur_));
    const double up = 0.865;   // (0.15 s before the landing the arms are up)
    armWay_.clear();
    if (!along) {
        if (!in2 && w.out > s + 0.1) armWay_ = {{s, w.in}, {w.out, w.out}, {1, 1}};
        else if (s + up - w.out < up - 0.02) armWay_ = {{s, w.out}, {s + up - w.out, up}, {up, up}, {1, 1}};
        else armWay_ = {{s, w.out}, {1, 1}};
    }
    if (std::getenv("TUMBLE_KIN_DEBUG") && !inRollout_)
        std::fprintf(stderr, "hold-to-twist: let go after %.2f turns at %.1f rad/s, %.2f s to go: %s, %s\n", (psi_ - psiTakeoff_) / (2 * kPi), rate, T, skillName(real(cur_)), along ? "as in the clip" : in2 ? "opens now" : "arms in first");
    pickTwist(n, along ? TwistBy::Clip : TwistBy::Finish, in2 ? 0.12 : 0.2);
}

// Fly on into n twists.
void PassController::pickTwist(double n, TwistBy by, double armBlend) {
    twistPicked_ = n;
    twistBy_ = by;
    armBlend_ = armBlend;
    const bool ends = std::fmod(n + 1e-9, 1.0) > 0.25 && hold_ == Hold::Off;   // he lands facing forward
    if (!(ends && cur_ + 1 < (int)variant_.size() && variant_[cur_ + 1] != SkillId::Landing && setElement(cur_ + 1, SkillId::Landing))) planFlight(false);
    armBlend_ = 0.1;
}

void PassController::twistReach(double& reach, double& lead, double& done, double& tl) const {
    const auto& st = sim_->state();
    const auto k = sim_->kinematics();
    const Vec3 ax = normalized(k.origin[Head] - k.origin[Pelvis]);
    const double rate = dot(k.omegaRoot, ax);                 // twist rate (rad/s)
    // time until the COM is back at touchdown height (~1.0 m)
    const double g = 9.81, dz = st.com.z - 1.0;
    tl = (st.vcom.z + std::sqrt(std::max(0.0, st.vcom.z * st.vcom.z + 2 * g * dz))) / g;
    done = std::fabs(psi_ - psiTakeoff_) / (2 * kPi);
    // the unwrap takes ~0.15 s and roughly halves the remaining twist
    lead = std::fabs(rate) * 0.075 / (2 * kPi);   // twist still made during the unwrap
    reach = done + std::fabs(rate) * std::max(0.0, tl - 0.15) / (2 * kPi) + lead;
}

void PassController::installTwistSettle() {
    // Coach twist assist [GAMEPLAY ASSIST, not physics; Mads OK'd snapping
    // twists to half turns]: after the release a capped torque about the long
    // axis settles the twist on twistTarget_ by the landing.
    const double sgn = (psi_ - psiTakeoff_) >= 0 ? 1.0 : -1.0;
    const double tgt = twistTarget_, kp = pd("twistSettleKp", 60.0), kd = pd("twistSettleKd", 15.0), cap = pd("twistSettleMax", 40.0);
    sim_->extTorque = [this, sgn, tgt, kp, kd, cap](const State&, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
        for (auto& f : F) if (f.z > 1.0) return {};   // flight only
        const Vec3 ax = normalized(k.origin[Head] - k.origin[Pelvis]);
        const double I = dot(ax, k.inertia * ax);
        const double err = sgn * tgt * 2 * kPi - (psi_ - psiTakeoff_);
        const double rate = dot(k.omegaRoot, ax);
        const double tau = std::clamp(I * (kp * err - kd * rate), -cap, cap);
        return ax * tau;
    };
    twistSettle_ = true;
}

void PassController::twistSnapUpdate() {
    if (hold_ == Hold::On && phase_ == Phase::Flight) {
        // (held until the arms open for the most he can do: nothing left to pick)
        const double s = flyS0_ + (1 - flyS0_) * std::clamp((sim_->state().t - flyT0_) / flyT_, 0.0, 1.0);
        twistTarget_ = twistNow();
        if (armAt(s) >= wrapOf(real(cur_)).out) { hold_ = Hold::Off; twistHeld_ = false; twistReleased_ = true; twistTarget_ = holdMost_; }
        return;
    }
    // Twist assist (game "Coach" level): once the player has started a twist,
    // pick the nearest half turn the twist can still reach before the landing
    // and unwrap the arms at the right moment for it. Only the timing of the
    // arm action is automatic; flight stays torque-free (physics).
    // With TwistHold the arms stay wrapped while held and the target is set
    // at TwistRelease.
    if (!twistSnap || !twisting_ || unwrapped_ || phase_ != Phase::Flight) return;
    double reach, lead, done, tl;
    twistReach(reach, lead, done, tl);
    const double t = sim_->state().t;
    if (twistHeld_) {
        twistTarget_ = std::max(0.5, std::ceil((done + lead) * 2.0 - 1e-6) / 2.0);   // where a release now would end
        if (tl < 0.2) {   // landing close: release for the player
            twistHeld_ = false; twistReleased_ = true;
            // held to the end: never less than a release would have given
            // so far, and the element's own twist count when it is in reach
            // (Coach settles the rest: double full held to the end = 2)
            const double nominal = skillTwists(real(cur_));
            twistTarget_ = std::max(twistTarget_, std::max(0.5, std::round(reach * 2.0) / 2.0));
            if (nominal > 0 && reach > nominal - pd("twistNominalReach", 0.6)) twistTarget_ = std::max(twistTarget_, nominal);
            installTwistSettle();
            unwrapArms(t);
        }
        return;
    }
    if (!twistReleased_) {
        twistTarget_ = std::max(0.5, std::round(reach * 2.0) / 2.0);
        const double nominal = skillTwists(real(cur_));   // autopilot: the element's own count when in reach
        if (nominal > 0 && std::fabs(reach - nominal) < pd("twistNominalReach", 0.6)) twistTarget_ = nominal;
    }
    if (done >= twistTarget_ - lead || tl < 0.2) {
        unwrapArms(t);
        if (!twistSettle_) installTwistSettle();
    }
}

Frame PassController::captureFrame() const {
    Frame f;
    const auto k = sim_->kinematics();
    f.t = sim_->state().t;
    for (int i = 0; i < kNumSeg; ++i) {
        f.origin[i] = k.origin[i];
        f.distal[i] = k.origin[i] + k.R[i] * sim_->body().segments()[i].distal;
    }
    f.com = sim_->state().com;
    for (auto& c : sim_->contacts()) f.grf.push_back(c.force);
    f.skill = cur_;
    return f;
}

// ---------------------------------------------------------------------------
// Round-off from its reference motion: the whole body follows roundOffMotion()
// from the first hand touching to the feet landing, and the physics continues
// from there with the motion's pose, speeds and angular momentum.

void PassController::playStart(double approachSpeed) {
    playRate_ = std::clamp(approachSpeed / kRoundOffRunSpeed, 0.85, 1.1);
    playing_ = true;
    roundOffMotion().drive(*sim_, 0.0, 1e-4, playRate_);
    const auto k = sim_->kinematics();
    prevAxis_ = k.origin[Head] - k.origin[Pelvis];
    theta_ = std::atan2(prevAxis_.x, prevAxis_.z);
    psi_ = 0;
    SkillReport r;
    r.id = real(cur_);
    r.style = styleNow();
    r.comHands = sim_->state().com.z;
    const Vec3 z = k.R[Pelvis].col(2);
    r.leanHands = std::atan2(z.x, z.z);
    reports_.push_back(r);
    tucked_ = opened_ = twisting_ = unwrapped_ = false;
    hold_ = Hold::None; twistPicked_ = 0; twistBy_ = TwistBy::Clip; armWay_.clear();
    twistTarget_ = 0;
    clipPhase_ = -1;
    kin_ = false;
    phase_ = Phase::HandContact;
    tPhase_ = tContactStart_ = 0;
}

void PassController::playStep(double dt) {
    const RefMotion& m = roundOffMotion();
    const double t = sim_->state().t + dt;
    const double T = m.event("handsOff") / playRate_, on = t - playT0_;   // (on: since the hands went down)
    const double give = -handsGive(on / T), gives = -(handsGive(on / T + 1e-4) - handsGive(on / T)) / (1e-4 * T);
    if (cur_ == 0) m.drive(*sim_, t, dt, playRate_, give, gives);
    else {   // (out of a front salto: later and further down the pass)
        MotionState s = m.at(on * playRate_);
        for (int j = 1; j < kNumSeg; ++j) s.ad[j] = s.ad[j] * playRate_;
        s.p += Vec3{playX_, 0, give};
        s.v = s.v * playRate_ + Vec3{0, 0, gives};
        s.w = s.w * playRate_;
        drive(s, t, dt);
    }
    updateAngles();
    const auto k = sim_->kinematics();
    psi_ += dot(k.omegaRoot, normalized(k.origin[Head] - k.origin[Pelvis])) * dt;
    auto& r = reports_.back();
    if (phase_ == Phase::HandContact && on * playRate_ >= m.event("handsOff")) {
        r.tTakeoff = t;
        r.vTakeoff = sim_->state().vcom;
        r.LTakeoff = sim_->state().L;
        r.comTakeoff = sim_->state().com.z;
        r.contactTime = on;
        thetaTakeoff_ = theta_;
        psiTakeoff_ = psi_;
        phase_ = Phase::Flight;
        tPhase_ = t;
    }
    if (phase_ == Phase::Flight) r.peakCom = std::max(r.peakCom, sim_->state().com.z);
    if (on * playRate_ < m.t1() - 1e-9) return;   // its last frame: the next element's clip starts in it
    // Feet down: physics from here. A contact played from a clip starts from the
    // body as it is. A simulated one needs the lowest point just into the floor
    // so the contact holds (the toes are 2-3 cm into the track by now).
    playing_ = false;
    if (!clipDrivesFeet(cur_ + 1)) {
        double zmin = 1e9;
        for (const auto& c : k.cp) zmin = std::min(zmin, c.z);
        sim_->shift({0, 0, -zmin - 5e-4});
    }
    tLastContact_ = t;
    onFlightLanded();
}

// The final flight of the current element ends with the feet on the floor.
void PassController::onFlightLanded() {
    auto& r = reports_.back();
    const double t = sim_->state().t;
    r.flightTime = t - r.tTakeoff;
    r.somersault = (theta_ - thetaTakeoff_) / (2 * kPi);
    r.twist = (psi_ - psiTakeoff_) / (2 * kPi);
    r.vLandVert = sim_->state().vcom.z;
    r.vLandHoriz = sim_->state().vcom.x;
    const auto k = sim_->kinematics();
    {
        const Vec3 z = k.R[Pelvis].col(2);
        r.leanLand = std::atan2(z.x, z.z);
        r.omegaLand = k.omegaRoot.y;
        const Vec3 ly = k.R[Pelvis].col(1);
        const Vec3 ax = normalized(k.origin[Head] - k.origin[Pelvis]);
        r.yawLand = deg(std::atan2(ly.x, -ly.y));
        r.twistRateLand = dot(k.omegaRoot, ax);
        r.rollLand = deg(std::asin(std::clamp(ax.y, -1.0, 1.0)));
        {
            const Vec3 hip = (k.origin[ThighL] + k.origin[ThighR]) * 0.5;
            const Vec3 ank = (k.origin[FootL] + k.origin[FootR]) * 0.5;
            r.legLand = deg(std::atan2(ank.x - hip.x, hip.z - ank.z));
            r.hipLand = deg(0.5 * (sim_->jointAngle(HipL, 0) + sim_->jointAngle(HipR, 0)));
            r.comLand = sim_->state().com.z;
        }
    }
    const Vec3 a = k.origin[Head] - k.origin[Pelvis];
    r.trunkAngleLand = deg(std::atan2(a.x, a.z));
    const Vec3 fwd = k.R[Pelvis].col(0);
    r.facingLand = deg(std::atan2(fwd.y, fwd.x));
    // Twist as a count: the whole turns he made, and the rest from where he
    // faces now (he took off facing back down the track; not the direction over
    // the floor, that turns round when he comes down with the trunk past level).
    {
        const double rest = wrapPi(splitTurn(sim_->xstate().q).twist - kPi) / (2 * kPi);
        const double tw = r.twist;
        const double sg = tw >= 0 ? 1.0 : -1.0;
        const double frac = sg * rest >= 0 ? sg * rest : sg * (rest + (rest < 0 ? 1.0 : -1.0)) ;
        r.twist = sg * (std::floor(std::fabs(tw) - std::fabs(frac) + 0.5) + std::fabs(frac));
    }
    if (r.id == SkillId::FrontSalto) r.twist = 0.5 * front_.halves();   // (he took off facing forward)
    r.landedOnFeet = true;
    sim_->extTorque = nullptr;
    beginSkill(cur_ + 1);
}

bool PassController::flyingFree() const {
    if ((phase_ != Phase::Flight && phase_ != Phase::Flight1) || !kinAir_ || !sim_->freeJoints().empty()) return false;
    if (sim_->extTorque || sim_->extForce || sim_->guideForce || sim_->guideTorque) return false;
    // (the feet or hands he left the floor with may still be on it)
    const auto& r = reports_.back();
    const double t = sim_->state().t, off = phase_ == Phase::Flight1 ? r.tFeetOff : r.tTakeoff;
    return !sim_->inContact() || t - off < 0.03 || (sim_->state().vcom.z > 0 && t < kinAirEnd_ - 0.03);
}

bool PassController::settling() const {
    return crashed_ && !falling_ && pd("fallTime", 1.5) > 0 && (tFall_ < 0 || sim_->state().t - tFall_ < pd("fallTime", 1.5));
}

// ---------------------------------------------------------------------------
// The feet that are drawn.
//
// The clips take off and land with the sole flat on the floor. So he left the floor for a
// tuck with flat feet, which pointed 0.07 s later, and on the way down he pulled his toes
// up, 20 to 35 degrees up from a right angle at the ankle, while he was still in the air;
// that is what one saw. In the film (25 pictures a second: the last whip, the double tuck
// after it and its landing) he goes off over his toes and the feet are pointed a picture
// later; they hang until the toes touch, with the sole 65 to 80 degrees to the floor, and
// are flat a picture later. Gymnasts landing on mats do the same (Cardiff Met 2025,
// PMC12660871: "plantarflexed initial contact"). To do it in the simulator would change
// when he is down, and with it every flight and every moment to press a key: so only
// shown() has it.

// How steeply the sole may slope at most, s seconds from when a flat foot would touch (rad, toes up +).
static double soleDown(double s) {
    constexpr double kEarly = 0.014, kFlat = 0.040;   // the toes are down that much sooner, the heel that much later
    const double u = std::max(0.0, (kFlat - s) / (kFlat + kEarly));
    return -rad(70) * std::pow(u, 1.3);
}

void PassController::feetDown(double dt) {
    const double t = sim_->state().t;
    const bool mine = id() != SkillId::RoundOff;   // (what he does in the round-off is left as it is)
    const bool air = mine && phase_ == Phase::Flight && kinAir_, leaves = air && !feet_.air;
    if (leaves) feet_.off = t;
    if (air) feet_.down = kinAirEnd_;
    else if (feet_.air) feet_.down = std::min(feet_.down, t);   // (now and then he is down a little sooner than planned)
    feet_.air = air;
    const double s = t - feet_.down, w = partOf((s + 0.30) / 0.10) * partOf((t - feet_.off) / 0.05) * (1 - partOf((s - 0.035) / 0.03));
    // Pointed from the takeoff to the landing, over the hands as well: "in all positions ...
    // the feet and toes pointed" (FIG 2025-2028, 13.3; 0.1 off for it, 19.2.1.2). The clip of
    // the handspring has them at a right angle there, as the club gymnast it was traced from.
    const bool up = air || (mine && (phase_ == Phase::Flight1 || phase_ == Phase::HandContact));
    feet_.point = up ? std::min(1.0, feet_.point + dt / 0.04) : 0.0;
    const auto k = sim_->kinematics();
    for (int f : {0, 1}) {
        const Mat3& S = k.R[f ? ShankR : ShankL];
        const Vec3 toes = S.transpose() * k.R[f ? FootR : FootL].col(0);
        const double x = std::atan2(toes.z, toes.x);   // toes up +, 0 at a right angle to the shank
        // As far as an ankle bends with his weight on it: 36.5 degrees, standard deviation 4.5
        // (Howe and others, weight-bearing lunge test, insight.cumbria.ac.uk/5050).
        const double kFree = rad(30), kMost = rad(45), kPointed = -rad(48);   // (pointed as in the clips of the saltos [GUESS: by eye 25 to 60 degrees on film, and the rule book wants them pointed])
        double y = x > kFree ? kMost - (kMost - kFree) * std::exp(-(x - kFree) / (kMost - kFree)) : x;
        if (up) y += partOf(feet_.point) * (std::min(y, kPointed) - y);
        if (air) feet_.hang[f] = leaves ? y : std::min(feet_.hang[f], y);
        if (w > 0) {   // as they hung, until the floor turns them up
            auto soft = [](double a, double b, double sign) { return 0.5 * (a + b + sign * std::sqrt((a - b) * (a - b) + rad(8) * rad(8))); };
            const double level = std::atan2(-S.col(0).z, S.col(2).z);   // the ankle with the sole level
            y += w * (soft(y, soft(level + soleDown(s), feet_.hang[f], 1), -1) - y);
        }
        // (no foot turns faster than this when he is suddenly down, or to come down, at another time)
        if (mine && feet_.seen) y = std::clamp(y, feet_.ankle[f] - 36 * dt, feet_.ankle[f] + 36 * dt);
        if (!mine) y = x;
        feet_.ankle[f] = y; feet_.turn[f] = x - y;
    }
    feet_.seen = true;
}

Kinematics PassController::shown() const {
    Kinematics k = sim_->kinematics();
    const auto& cps = sim_->body().contacts();
    for (int f : {0, 1}) {
        const int foot = f ? FootR : FootL;
        const Mat3 turn = Quat::fromAxisAngle(k.R[f ? ShankR : ShankL].col(1), feet_.turn[f]).toMat();
        k.R[foot] = turn * k.R[foot];
        k.segCom[foot] = k.origin[foot] + turn * (k.segCom[foot] - k.origin[foot]);
        for (size_t j = 0; j < cps.size(); ++j)
            if (cps[j].seg == foot) k.cp[j] = k.origin[foot] + turn * (k.cp[j] - k.origin[foot]);
    }
    return k;
}

void PassController::advance(double dt) {
    if (finished_) {
        // after a fall he goes limp for a while (Visual QA: a crash froze him
        // in place): the joints give way to a crumpled pose and the body
        // falls under gravity on its contacts. finished_ stays set for the game.
        // (a landing that came down short has its own fall, played already)
        if (!crashed_ || falling_ || pd("fallTime", 1.5) <= 0) return;
        const double t = sim_->state().t;
        if (tFall_ < 0) {
            tFall_ = t;
            // (what the report lost when the fall cut the flight short)
            auto& r = reports_.back();
            if (r.flightTime <= 0 && r.tTakeoff > 0) {
                r.flightTime = t - r.tTakeoff;
                r.somersault = (theta_ - thetaTakeoff_) / (2 * kPi);
                r.twist = (psi_ - psiTakeoff_) / (2 * kPi);
            }
            sim_->extForce = sim_->extTorque = sim_->guideForce = sim_->guideTorque = nullptr;
            Pose slump = sim_->motor().pose(t);
            for (int h : {HipL, HipR}) slump[h][0] = std::max(slump[h][0], 1.1);
            for (int k : {KneeL, KneeR}) slump[k][0] = std::max(slump[k][0], 1.6);
            slump[Lumbar][0] = 0.35; slump[Neck][0] = 0.3;
            for (int e : {ElbowL, ElbowR}) slump[e][0] = std::max(slump[e][0], 0.6);
            sim_->motor().setPose(sim_->motor().pose(t), Pose{}, t);
            sim_->motor().moveTo(slump, t, 0.45);
        }
        if (t - tFall_ < pd("fallTime", 1.5)) {
            // A rag-doll of sorts: the trunk and head have no contacts in the
            // model, so the body is moved as one piece under gravity, held
            // above the floor by its lowest point, and tips over that point;
            // the joints go to the crumpled pose meanwhile.
            kin_ = false;
            const auto& st = sim_->state();
            Vec3 com = st.com, v = st.vcom, w = sim_->xstate().w0;
            Quat q = sim_->xstate().q;
            v.z -= 9.81 * dt;
            w = w * std::exp(-2.0 * dt);
            q = (q + q.derivWorld(w) * dt).normalized();
            com += v * dt;
            sim_->place(com, q, v, w);
            sim_->stepKinematic(0.0, sim_->xstate().p0, sim_->xstate().v0, q, w);
            const auto k = sim_->kinematics();
            const auto& segs = sim_->body().segments();
            Vec3 low{0, 0, 1e9};
            for (int i = 0; i < kNumSeg; ++i)
                for (const Vec3& pnt : {k.origin[i], k.origin[i] + k.R[i] * segs[i].distal})
                    if (pnt.z < low.z) low = pnt;
            if (low.z < 0) {
                com.z -= low.z;
                if (v.z < 0) v.z = 0;
                v.x *= std::exp(-6.0 * dt); v.y *= std::exp(-6.0 * dt);
                // tip over the point it rests on (a pendulum about it)
                const Vec3 arm = com - Vec3{low.x, low.y, 0};
                const double r2 = std::max(0.05, dot(arm, arm));
                w += cross(arm, Vec3{0, 0, -9.81}) * (dt / r2);
                w = w * std::exp(-3.0 * dt);
                sim_->place(com, q, v, w);
            }
            sim_->stepKinematic(dt, sim_->xstate().p0, sim_->xstate().v0, sim_->xstate().q, sim_->xstate().w0);
        }
        return;
    }
    if (fronting_) { frontStep(dt); return; }
    if (playing_ && sim_->state().t + dt < playT0_ - 1e-9) { playInStep(dt); return; }
    if (playing_) { playStep(dt); return; }
    if (kin_) kinStep(dt);
    else if (flyingFree()) sim_->stepFlight(dt, true, &flyPlan_);
    else sim_->step(dt);
    loads_.update(*sim_, dt);
    updateAngles();
    updateTwist(dt);
    const double t = sim_->state().t;
    const auto& cps = sim_->body().contacts();
    const auto& cs = sim_->contacts();
    bool feet = false, hands = false;
    double fz = 0;
    for (size_t j = 0; j < cps.size(); ++j) {
        if (!cs[j].active) continue;
        if (isFoot(cps[j].seg)) feet = true;
        if (isHand(cps[j].seg)) hands = true;
        fz += cs[j].force.z;
    }
    if (feet || hands) tLastContact_ = t;
    if (recordIdx_ == cur_ && recFeet_ && (phase_ == Phase::FeetContact || phase_ == Phase::HandContact)) {
        auto& r = phase_ == Phase::FeetContact ? *recFeet_ : *recHands_;
        Vec3 v;
        const Vec3 L = bodyMomentum(sim_->body(), sim_->kinematics(), v);
        r.t.push_back(t - (phase_ == Phase::FeetContact ? tContactStart_ : tPhase_));
        r.v.push_back(v);
        r.L.push_back(L);
    }
    if (!clipAirPlaying_) {   // (a clip's air phase sets the legs itself: planFlight rolled it out so)
        // legs squeezed together off the feet (flight, hand support), stance
        // width on the feet, knees free to part in the tuck (hands on shins)
        // (a clip has its own)
        const double add = (!feet && !(tucked_ && !opened_)) ? kLegsTogether : 0.0;
        auto& mo = sim_->motor();
        if (!kin_ && !clipAirPlaying_) for (int h : {HipL, HipR})
            if (std::fabs(mo.goal(h, 1) - add) > 1e-9) mo.moveDof(h, 1, add, t, 0.12);
    }
    if (!inRollout_ && std::getenv("TUMBLE_TRACE2") && std::fmod(t + 1e-9, std::getenv("TUMBLE_TICK") ? atof(std::getenv("TUMBLE_TICK")) : 0.01) < dt)
        traceEvent(*sim_, feet ? (hands ? "tick F+H" : "tick F") : (hands ? "tick H" : "tick air"), skillName(id()), false);
    const double noContactFor = t - tLastContact_;

    // crash detection: head or pelvis hits the floor
    if (!falling_) {
        const auto k = sim_->kinematics();
        const Vec3 headTop = k.origin[Head] + k.R[Head] * sim_->body().segments()[Head].distal;
        if (headTop.z < 0.0 || k.origin[Pelvis].z < 0.1) {
            crashed_ = true;
            crashReason_ = headTop.z < 0 ? "head hit the floor" : "fell on the seat/back";
            finished_ = true;
            phase_ = Phase::Done;
            return;
        }
    }

    clipFollow(t);
    // TUMBLE_CLIP_RECORD=path:idx writes element idx's actual joint angles as
    // a tumble-clip/1 table (to check the follow mode reproduces a motion)
    if (const char* rec = std::getenv("TUMBLE_CLIP_RECORD"); rec && !inRollout_ && recordIdx_ < 0) {
        struct RecS { double t; Vec3 p; Quat q; Pose a; };
        static std::vector<std::pair<std::string, std::vector<RecS>>> ph;
        static bool written = false;
        const std::string spec = rec; const auto colon = spec.rfind(':');
        const int idx = std::atoi(spec.substr(colon + 1).c_str());
        const char* kind = phase_ == Phase::FeetContact ? "feet" : phase_ == Phase::HandContact ? "hands" :
                           (phase_ == Phase::Flight || phase_ == Phase::Flight1) ? "air" : nullptr;
        if (cur_ == idx && kind) {
            if (ph.empty() || ph.back().first != kind) ph.push_back({kind, {}});
            Pose q;
            for (int j = 1; j < kNumSeg; ++j) for (int c = 0; c < 3; ++c) q[j][c] = sim_->jointAngle(j, c);
            ph.back().second.push_back({t, sim_->xstate().p0, sim_->xstate().q, q});
        } else if (cur_ > idx && !written && !ph.empty()) {
            written = true;
            if (FILE* f = std::fopen(spec.substr(0, colon).c_str(), "w")) {
                std::fprintf(f, "tumble-clip/2 %s\n", skillName(pass_[idx]));
                for (auto& p : ph) {
                    const int n = 33; const auto& v = p.second;
                    std::fprintf(f, "phase %s %.5f %d\n", p.first.c_str(), v.back().t - v.front().t, n);
                    for (int i = 0; i < n; ++i) {
                        const auto& r = v[std::min(v.size() - 1, (size_t)std::lround(i * (v.size() - 1) / double(n - 1)))];
                        const auto& q = r.a;
                        std::fprintf(f, "%.6f %.6f %.6f %.6f %.6f %.6f %.6f ", r.p.x, r.p.y, r.p.z, r.q.w, r.q.x, r.q.y, r.q.z);
                        for (int j = 0; j < kNumSeg; ++j) std::fprintf(f, "%.6f %.6f %.6f ", q[j][0], q[j][1], q[j][2]);
                        std::fprintf(f, "\n");
                    }
                }
                std::fclose(f);
            }
        }
    }
    if (const size_t nx = size_t(cur_ + (phase_ == Phase::PreContact ? 0 : 1)); autopilot && nx < pass_.size() && pass_[nx] == SkillId::Landing &&
        (phase_ == Phase::PreContact || (phase_ == Phase::Flight && opened_)) && sim_->state().vcom.z < 0)
        footFlatten();
    switch (phase_) {
        case Phase::PreContact:
            if (hands && id() == SkillId::RoundOff) {
                beginSkill(0);
                tContactStart_ = t;
                onHandTouchdown();
            } else if (feet) beginSkill(0);
            break;
        case Phase::FeetContact:
            peakGrf_ = std::max(peakGrf_, fz);
            if (hands && (id() == SkillId::RoundOff)) { onHandTouchdown(); break; }
            if (id() == SkillId::Landing) {
                if (kin_ || finished_) break;   // played from the clip: kinStep ends it
                if (hands) {
                    // hands on the mat = a fall in competition (FIG deduction), not a landing
                    crashed_ = true; crashReason_ = "hands touched the landing mat"; finished_ = true;
                    break;
                }
                if (t - tLanding_ > p("landHold")) {
                    finished_ = true; phase_ = Phase::Done;
                    const auto k = sim_->kinematics();
                    double xmin = 1e9, xmax = -1e9;
                    const auto& cpl = sim_->body().contacts();
                    for (size_t j = 0; j < cpl.size(); ++j)
                        if (isFoot(cpl[j].seg)) { xmin = std::min(xmin, k.cp[j].x); xmax = std::max(xmax, k.cp[j].x); }
                    auto& r = reports_.back();
                    r.comOverFeet = sim_->state().com.x - 0.5 * (xmin + xmax);
                    // stuck: COM projection inside the foot length and low speed
                    r.stuck = std::fabs(r.comOverFeet) < 0.5 * (xmax - xmin) && norm(sim_->state().vcom) < 0.4;
                }
                // a small hop off the mat is survivable (deduction), a real rebound is not
                else if (noContactFor > 0.2) { crashed_ = true; crashReason_ = "bounced off on landing"; finished_ = true; }
                break;
            }
            if (!kin_ && !feet && !hands && noContactFor > 0.003) onTakeoff();
            break;
        case Phase::Flight1:
            // (a clip's hand contact starts with the fingertips; the engine's contact point is the palm)
            if (hands || (kinAir_ && t >= kinAirEnd_ && clipDrivesHands())) onHandTouchdown();
            else if (feet && !(kinAir_ && (t - reports_.back().tFeetOff < 0.03 || sim_->state().vcom.z > 0))) {
                crashed_ = true; crashReason_ = "landed on feet without hand support"; finished_ = true;
            }
            break;
        case Phase::HandContact: {
            if (kin_) break;
            // keep the support arms near vertical: shoulder flexion that points
            // the arm straight down given the current thorax orientation
            const auto k = sim_->kinematics();
            const Mat3& Rt = k.R[Thorax];
            double f = std::atan2(-Rt(2, 0), Rt(2, 2)) + p("shoulderPush");
            if (id() == SkillId::BackHandspring && autopilot && p("snapFb") > 0) {
                // Block: the shoulders push harder the faster the body still
                // falls onto the hands (pushK rad per m/s of downward speed).
                f += p("pushK") * std::min(0.0, sim_->state().vcom.z);
                if (snapPending_) {
                    const auto& cpl = sim_->body().contacts();
                    const auto& csl = sim_->contacts();
                    double hx = 0; int nh = 0;
                    for (size_t j = 0; j < cpl.size(); ++j)
                        if (isHand(cpl[j].seg) && csl[j].active) { hx += k.cp[j].x; ++nh; }
                    if (nh) hx /= nh;
                    if ((nh && sim_->state().com.x - hx > p("snapX")) || t - tPhase_ > 0.15) {
                        snapPending_ = false;
                        Pose snap = sim_->motor().pose(t);
                        for (int h : {HipL, HipR}) snap[h] = {p("snapHip"), 0, 0};
                        for (int kk : {KneeL, KneeR}) snap[kk] = {0.0, 0, 0};
                        for (int a : {AnkleL, AnkleR}) snap[a] = {0.4, 0, 0};
                        snap[Lumbar] = {0.15, 0, 0};
                        snap[Thoracic] = {0.1, 0, 0};
                        snap[Neck] = {0.2, 0, 0};
                        sim_->motor().moveTo(snap, t, p("snapTime"), &kLegs);
                        sim_->motor().moveTo(snap, t, p("snapTime"), &kSpine);
                    }
                }
            }
            while (f < 0) f += 2 * kPi;
            while (f > 2 * kPi) f -= 2 * kPi;
            f = std::clamp(f, 0.3, 3.6);
            for (int sh : {ShoulderL, ShoulderR}) sim_->motor().moveDof(sh, 0, f, t, 0.03);
        }
            if (!hands && noContactFor > 0.003) onHandTakeoff();
            if (!hands && feet && id() != SkillId::RoundOff) {
                // feet reached the floor while still on hands: treat as takeoff+landing
                onHandTakeoff();
            }
            break;
        case Phase::Flight: {
            if (sim_->extTorque && !hands) { yawTorqueOn_ = false; }
            fly_.pitch += wrapPi(pitchOf(sim_->xstate().q) - fly_.pitch);
            if (isFree(cur_)) {
                reports_.back().held[fly_.on && !fly_.out ? (int)fly_.shape : 0] += dt;
                if (twist_.on && fly_.pitch < 2 * kPi) reports_.back().twistFirst = twistAt(twist_, t) / (2 * kPi);
            }
            if (fly_.on) {   // (high time to open; never let go of Shift; the twist is done and a pike is still held)
                if (fly_.out ? twist_.held && twist_.ends(t) : highTime(t)) kickOut(true);
                else if (fly_.waits && !twist_.held && t >= twist_.end() && kinAirEnd_ - t >= pd("shapeLeast", 0.3)) keysChanged();
            }
            flightUpdate();
            twistSnapUpdate();
            auto& r = reports_.back();
            r.peakCom = std::max(r.peakCom, sim_->state().com.z);
            if (!opened_) {
                // tilt (Yeadon 1993), measured until the athlete opens for landing: angle between the body's long axis and
                // the plane perpendicular to the angular momentum vector
                const auto k = sim_->kinematics();
                const Vec3 ax = normalized(k.origin[Head] - k.origin[Pelvis]);
                const Vec3 Ln = normalized(sim_->state().L);
                r.maxTilt = std::max(r.maxTilt, std::fabs(deg(std::asin(std::clamp(dot(ax, Ln), -1.0, 1.0)))));
            }
            if (hands && !feet && !(kinAir_ && t - r.tTakeoff < 0.05)) {   // (the hands leave from on the floor)
                if (kinAir_ && canFall()) { handsFirst_ = true; kinAir_ = false; onFlightLanded(); break; }
                crashed_ = true; crashReason_ = "landed on hands"; finished_ = true; break;
            }
            // (after a kinematic takeoff the feet leave from on the floor:
            // ignore the floor for the first 30 ms)
            // (and a planned landing may come before the top of a handspring's low second flight)
            if (feet && !(kinAir_ && (t - r.tTakeoff < 0.03 || (sim_->state().vcom.z > 0 && t < kinAirEnd_ - 0.03)))) {
                kinAir_ = false;
                onFlightLanded();
            }
            break;
        }
        case Phase::Done: break;
    }
    if (id() == SkillId::Landing && phase_ == Phase::FeetContact && !kin_ && autopilot && t >= tNextBalance_) landingBalance();
    if (id() == SkillId::Landing && phase_ == Phase::FeetContact && !kin_ && t - tLanding_ > 0.25) {
        const auto k = sim_->kinematics();
        if (sim_->state().com.z < 0.35) { crashed_ = true; crashReason_ = "collapsed on landing"; finished_ = true; }
    }
}

void PassController::applyOpen(MotorProgram& m, double t, double arms) const {
    // Open out of the tuck / pike / twist. Before the final landing the body
    // opens into the landing posture (hips and knees bent so the legs can
    // absorb); between elements into the skill's own landing pose.
    const bool final = pass_[cur_ + 1] == SkillId::Landing;
    const Params& lp = params_[cur_ + 1];
    const double hip = final ? lp.at("tdHip") : p("landHip");
    const double knee = final ? lp.at("tdKnee") : p("landKnee");
    Pose land = makePose(0.15, arms >= 0 ? arms : p("landShoulder"), hip, knee, 0.3);
    land[Neck] = {final ? 0.3 : 0.1, 0, 0};   // head comes forward, eyes find the landing
    const double dur = params_[cur_].count("openTime") ? p("openTime") : 0.14;
    m.moveTo(land, t, dur);
    if (twisting_) {
        // unwrap: arms open forward and up to stop the twist (QA A7)
        const double a = arms >= 0 ? arms : p("unwrapFlex");
        for (int s : {ShoulderL, ShoulderR}) { m.moveDof(s, 0, a, t, 0.12); m.moveDof(s, 1, arms >= 0 ? 0.0 : p("unwrapAbd"), t, 0.12); m.moveDof(s, 2, 0.0, t, 0.12); }
        for (int e : {ElbowL, ElbowR}) m.moveDof(e, 0, 0.0, t, 0.12);
        for (int l : {Lumbar, Thoracic}) m.moveDof(l, 1, 0.0, t, 0.12);
    }
}

double PassController::predictLandingH(bool openNow, double arms) const {
    // Model-predictive spotting: copy the simulator, (optionally) open now, fly
    // on until the feet reach the floor, and return the angular momentum about
    // the feet at touchdown, H_f = L_y + m (r x v)_y with r = COM - feet.
    // Landing-only tests show the landing sticks for H_f within about 75-135
    // kg m^2/s (for touchdown speeds 2-3 m/s back, 4-5 m/s down).
    Simulator s2 = *sim_;
    s2.extTorque = nullptr;
    const double t0 = s2.time();
    if (openNow) applyOpen(s2.motor(), t0, arms);
    const auto& cps = s2.body().contacts();
    const bool planned = s2.freeJoints().empty() && !s2.extForce;
    double low0 = 1;
    for (int i = 0; i < 2000; ++i) {
        const double h = planned ? 4e-3 : 8e-4;
        if (planned) s2.stepFlight(h); else s2.step(h);
        auto k = s2.kinematics();
        Vec3 f{}; int n = 0; double low = 1e9;
        auto feet = [&] {
            f = {}; n = 0; low = 1e9;
            for (size_t j = 0; j < cps.size(); ++j)
                if (isFoot(cps[j].seg)) { f += k.cp[j]; ++n; low = std::min(low, k.cp[j].z); }
        };
        feet();
        if (planned && low < 0 && low0 > 0) {   // back to the moment they touch
            s2.stepFlight(-h * low / (low - low0));
            k = s2.kinematics();
            feet();
            low = -1;
        }
        low0 = low;
        if (low < 0 || s2.state().com.z < 0.3) {
            const Vec3 r = s2.state().com - f / n, v = s2.state().vcom;
            return s2.state().L.y + s2.body().totalMass() * (r.z * v.x - r.x * v.z);
        }
    }
    return 1e9;
}

namespace {
// Takeoff of a skill run on its own from its nominal touchdown state (the state
// its technique was tuned for). Cached per skill.
struct Reference { bool ok = false; double vz = 0, Ly = 0; };
Reference referenceTakeoff(SkillId id) {
    static std::map<int, Reference> cache;
    static std::mutex mu;
    {
        std::lock_guard<std::mutex> g(mu);
        auto it = cache.find((int)id);
        if (it != cache.end()) return it->second;
    }
    Body body;
    Simulator sim(body);
    PassController pc(sim, {id});
    pc.adaptive = false;
    const Params d = defaultParams(id);
    pc.reset(d.at("startSpeed"));
    while (!pc.finished() && sim.time() < 3.0) {
        pc.step(4e-4);
        if (pc.reports().size() && pc.reports()[0].tTakeoff > 0) break;
    }
    Reference r;
    if (pc.reports().size() && pc.reports()[0].tTakeoff > 0) {
        r.ok = true;
        r.vz = pc.reports()[0].vTakeoff.z;
        r.Ly = pc.reports()[0].LTakeoff.y;
    }
    std::lock_guard<std::mutex> g(mu);
    cache[(int)id] = r;
    return r;
}
}  // namespace

PassController::Rollout PassController::rollout(const Params& trial, bool hands, Until until) const {
    Simulator s2 = *sim_;
    s2.extTorque = nullptr;
    PassController c2 = *this;
    c2.sim_ = &s2;
    c2.inRollout_ = true;
    c2.params_[cur_] = trial;
    if (hands) c2.onHandTouchdown(); else c2.onFeetTouchdown();
    Rollout r;
    const double t0 = s2.time();
    while (!c2.finished_ && s2.time() < t0 + 1.5) {
        c2.step(4e-4);
        if (c2.crashed_) return r;
        if (until == Until::Takeoff && c2.reports_[cur_].tTakeoff > 0 && c2.cur_ == cur_ &&
            (c2.phase_ == Phase::Flight || c2.phase_ == Phase::Flight1)) {
            r.ok = true;
            r.v = c2.reports_[cur_].vTakeoff;
            r.Ly = c2.reports_[cur_].LTakeoff.y;
            return r;
        }
        if (until == Until::NextTouchdown && c2.cur_ > cur_) {
            const auto k = s2.kinematics();
            const Vec3 z = k.R[Pelvis].col(2);
            r.ok = true;
            r.v = s2.state().vcom;
            r.Ly = s2.state().L.y;
            r.lean = std::atan2(z.x, z.z);
            r.omega = k.omegaRoot.y;
            const Vec3 ly = k.R[Pelvis].col(1);
            const Vec3 ax = normalized(k.origin[Head] - k.origin[Pelvis]);
            r.yaw = deg(std::atan2(ly.x, -ly.y));
            r.roll = deg(std::asin(std::clamp(ax.y, -1.0, 1.0)));
            return r;
        }
    }
    return r;
}

void PassController::adaptContact(bool hands) {
    // Which technique values to vary, by skill and contact, and their steps.
    struct Var { const char* key; double step, lo, hi; };
    std::vector<Var> vars;
    const SkillId sk = id();
    const bool salto = sk == SkillId::BackTuck || sk == SkillId::BackLayout || sk == SkillId::FullTwist ||
                       sk == SkillId::DoubleFull || sk == SkillId::DoubleBackTuck;
    if (salto && !hands) vars = {{"hipExt", 0.2, -0.8, 0.4}, {"armSwing", 0.4, 1.8, 3.8}, {"kneeAbs", 0.2, 0.0, 1.0}};
    else if (sk == SkillId::Whip && !hands) vars = {{"hipExt", 0.2, -0.9, 0.3}, {"snapAngle", 0.4, 2.0, 5.5}, {"snapHip", 0.3, 0.0, 1.3}};
    else if (sk == SkillId::BackHandspring && !hands)
        vars = {{"hipExt", 0.2, -0.9, 0.3}, {"archSpine", 0.3, -1.3, 0.0}, {"kneeAbs", 0.2, 0.0, 1.0},
                {"armSwing", 0.3, 2.3, 3.8}, {"extTime", 0.03, 0.03, 0.16}};
    else if (sk == SkillId::BackHandspring && hands)
        vars = {{"snapHip", 0.3, 0.0, 1.3}, {"snapTime", 0.05, 0.05, 0.25}, {"shoulderPush", 0.3, -0.7, 0.7}};
    else if (sk == SkillId::RoundOff && hands)
        vars = {{"snapHip", 0.3, 0.0, 1.3}, {"snapTime", 0.05, 0.05, 0.25}, {"shoulderPush", 0.3, -0.7, 0.7},
                {"snapDelay", 0.05, 0.0, 0.25}, {"archHip", 0.2, -0.9, 0.3}};
    if (vars.empty()) return;

    // Objective. Before the final landing a salto aims for the takeoff of its
    // tuned technique (rotation potential L*vz and height); every other element
    // aims to hand the next element the touchdown state its technique expects.
    const SkillId next = pass_[cur_ + 1];
    const bool linking = next != SkillId::Landing;
    Reference ref;
    if (!linking) {
        if (!salto) return;
        // a salto tuned for this entry ("<prev>__<salto>") already aims for
        // its landing; the reference takeoff is the isolated skill's, from a
        // different entry, so adapting toward it would only detune it
        if (cur_ > 0 && techCount(std::string(skillName(pass_[cur_ - 1])) + "__" + skillName(sk))) return;
        ref = referenceTakeoff(sk);
        if (!ref.ok) return;
    }
    const Params& np = params_[cur_ + 1];
    auto cost = [&](const Rollout& r) {
        if (!r.ok) return 1e6;
        if (!linking) {
            const double rp = r.Ly * r.v.z, rpRef = ref.Ly * ref.vz;
            const double a = (rp - rpRef) / (0.05 * rpRef), b = std::max(0.0, ref.vz - r.v.z) / 0.3;
            return a * a + b * b;
        }
        const double a = (r.v.x - np.at("startSpeed")) / 0.4, b = (r.v.z - np.at("startVz")) / 0.6;
        const double c = (r.lean - np.at("startLean")) / 0.15, d = (r.omega - np.at("startOmega")) / 2.5;
        // stay square to the track: heading and sideways tilt at the next touchdown
        const double e = r.yaw / 8.0, f = r.roll / 5.0, g = r.v.y / 0.3;
        return a * a + b * b + c * c + d * d + e * e + f * f + g * g;
    };
    const Until until = linking ? Until::NextTouchdown : Until::Takeoff;
    Params best = params_[cur_];
    double bestCost = cost(rollout(best, hands, until));
    std::vector<double> step;
    for (auto& v : vars) step.push_back(v.step);
    for (int sweep = 0; sweep < 3; ++sweep) {
        for (size_t i = 0; i < vars.size(); ++i) {
            for (double sgn : {1.0, -1.0}) {
                Params tr = best;
                tr[vars[i].key] = std::clamp(best.at(vars[i].key) + sgn * step[i], vars[i].lo, vars[i].hi);
                if (tr[vars[i].key] == best.at(vars[i].key)) continue;
                const double c = cost(rollout(tr, hands, until));
                if (c < bestCost) { bestCost = c; best = tr; break; }
            }
        }
        for (double& st : step) st *= 0.5;
    }
    if (std::getenv("TUMBLE_DEBUG")) {
        const Rollout r = rollout(best, hands, until);
        std::fprintf(stderr, "adapt %s %s: got v %.2f %.2f L %.1f lean %.2f om %.1f", skillName(sk), hands ? "hands" : "feet",
                     r.v.x, r.v.z, r.Ly, r.lean, r.omega);
        if (linking) std::fprintf(stderr, " | want %.2f %.2f lean %.2f om %.1f", np.at("startSpeed"), np.at("startVz"), np.at("startLean"), np.at("startOmega"));
        else std::fprintf(stderr, " | ref vz %.2f L %.1f", ref.vz, ref.Ly);
        std::fprintf(stderr, "\n  cost %.2f", bestCost);
        for (auto& v : vars) std::fprintf(stderr, " %s=%.3f", v.key, best.at(v.key));
        std::fprintf(stderr, "\n");
    }
    params_[cur_] = best;
}

void PassController::footFlatten() {
    // Before touchdown on the landing mat the athlete sets the feet flat (sole
    // parallel to the floor), so the whole foot takes the impact instead of the
    // toes driving the ankle into its end stop.
    const double t = sim_->state().t;
    if (t < tNextFlat_) return;
    tNextFlat_ = t + 0.01;
    const auto k = sim_->kinematics();
    const auto& cps = sim_->body().contacts();
    const Params& lp = params_[cur_ + (phase_ == Phase::PreContact ? 0 : 1)];
    const double toeDown = lp.count("toeDown") ? lp.at("toeDown") : 0.0;
    for (int side = 0; side < 2; ++side) {
        const int seg = side == 0 ? FootL : FootR;
        Vec3 heel, toe; int nh = 0, nt = 0;
        for (size_t j = 0; j < cps.size(); ++j) {
            if (cps[j].seg != seg) continue;
            if (cps[j].name.rfind("heel", 0) == 0) { heel = k.cp[j]; ++nh; }
            if (cps[j].name.rfind("toe", 0) == 0) { toe = k.cp[j]; ++nt; }
        }
        if (!nh || !nt) continue;
        const double horiz = std::hypot(toe.x - heel.x, toe.y - heel.y);
        const double e = std::atan2(toe.z - heel.z, horiz);   // < 0: toes low
        const int j = side == 0 ? AnkleL : AnkleR;
        sim_->motor().moveDof(j, 0, std::clamp(sim_->jointAngle(j, 0) + e + toeDown, -0.4, 0.8), t, 0.05);
    }
}


void PassController::installLandingAssist() {
    // Landing balance assist [APPROXIMATION, chosen 2026-12-20 pending Mads's
    // decision]. Our joint-level landing control is far cruder than a real
    // athlete's: touching down at ~2.8 m/s backward it either sits back or
    // vaults off the mat. The assist stands in for the athlete's fine balance
    // control. It is an extra horizontal force at the pelvis and a pitch
    // torque, both bounded by what the feet could transmit: the force by the
    // friction left over (mu N minus the friction already in use), the torque
    // by the centre of pressure moving within +-asCop of the feet (N asCop);
    // see asMu / asMax for the extra caps.
    // It brings the COM to rest over the middle of the feet and damps the
    // whole-body rotation; the posture itself still comes from the joints.
    const double kv = p("asKv"), kp = p("asKp"), kw = p("asKw"), cop = p("asCop"), asMu = p("asMu"), asMax = p("asMax");
    const double mu = sim_->track().mu;
    const Body* body = &sim_->body();
    const double mass = body->totalMass();
    auto feetN = [body](const Kinematics& k, const std::vector<Vec3>& F, double& N, Vec3& Ft, double& xf, double& yf) {
        N = 0; Ft = {}; xf = yf = 0; int nf = 0;
        const auto& cps = body->contacts();
        for (size_t c = 0; c < cps.size() && c < F.size(); ++c) {
            if (cps[c].seg != FootL && cps[c].seg != FootR) continue;
            xf += k.cp[c].x; yf += k.cp[c].y; ++nf;
            N += F[c].z; Ft += Vec3{F[c].x, F[c].y, 0};
        }
        if (nf) { xf /= nf; yf /= nf; }
    };
    auto comVel = [body, mass](const Kinematics& k) {
        Vec3 v{};
        for (int i = 0; i < kNumSeg; ++i) v += k.segVel[i] * body->segments()[i].mass;
        return v / mass;
    };
    sim_->extForce = [=](const State& st, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
        double N, xf, yf; Vec3 Ft;
        feetN(k, F, N, Ft, xf, yf);
        if (N <= 0) return {};
        const Vec3 v = comVel(k);
        const Vec3 want = Vec3{-kv * v.x - kp * (st.com.x - xf), -kv * v.y - kp * (st.com.y - yf), 0} * mass;
        Vec3 add = want - Ft;
        // total tangential force within the friction cone
        const Vec3 tot = Ft + add;
        const double cap = std::min(mu, asMu) * N, tn = norm(tot);
        if (tn > cap) add = tot * (cap / tn) - Ft;
        // and never more than asMax body weights by itself
        const double an = norm(add), amax = asMax * mass * 9.81;
        if (an > amax) add = add * (amax / an);
        return add;
    };
    const PassController* self = this;
    sim_->extTorque = [=](const State& st, const Kinematics& k, const std::vector<Vec3>& F) -> Vec3 {
        double N, xf, yf; Vec3 Ft;
        feetN(k, F, N, Ft, xf, yf);
        if (N <= 0) return {};
        // heading and sideways tilt: the same friction-limited steering as in
        // the other foot contacts (stops a leftover twist on the mat)
        const Vec3 steer = self->steerTorque(k, F, false, 0.0);
        // whole-body angular momentum about the COM
        Vec3 L{};
        const Vec3 v = comVel(k);
        for (int i = 0; i < kNumSeg; ++i) {
            const auto& sg = body->segments()[i];
            const Mat3 Iw = k.R[i] * sg.inertia * k.R[i].transpose();
            L += cross(k.segCom[i] - st.com, (k.segVel[i] - v) * sg.mass) + Iw * k.segOmega[i];
        }
        const double w = L.y / std::max(1.0, k.inertia(1, 1));
        const double tau = std::clamp(-kw * w * k.inertia(1, 1), -N * cop, N * cop);
        return steer + Vec3{0, tau, 0};
    };
}

void PassController::landingBalance() {
    // Balance feedback on the landing mat (autopilot / assist). The capture
    // point xi = (x_com - x_feet) + vx * sqrt(z_com / g) says where the COM will
    // come to rest if the body tips like an inverted pendulum (+ = behind the
    // heels, falling backward in the direction of travel). The athlete answers
    // with the hip strategy (trunk and arms forward when falling back, open
    // when falling forward), sinks with the knees, and uses the ankles.
    const double t = sim_->state().t;
    tNextBalance_ = t + 0.005;
    const auto k = sim_->kinematics();
    const auto& cps = sim_->body().contacts();
    double xf = 0; int n = 0;
    for (size_t j = 0; j < cps.size(); ++j)
        if (isFoot(cps[j].seg)) { xf += k.cp[j].x; ++n; }
    if (!n) return;
    xf /= n;
    const auto& st = sim_->state();
    const double xi = (st.com.x - xf) + st.vcom.x * std::sqrt(std::max(0.3, st.com.z) / 9.81);
    auto& m = sim_->motor();
    if (!absorbed_) {
        if (absorbT_ > 0 ? (t - tLanding_ < absorbT_ && st.vcom.z < -0.1) || t - tLanding_ < 0.6 * absorbT_
                         : (st.vcom.z < -0.1 || t - tLanding_ < 0.03)) return;
        // downward speed absorbed: stiffen again and hold the squat from here
        absorbed_ = true;
        sim_->muscles().resetGains();
        for (int j : {HipL, HipR, KneeL, KneeR, AnkleL, AnkleR}) m.restartDof(j, 0, t, sim_->jointAngle(j, 0), 0.0, 0.05);
        holdKnee_ = sim_->jointAngle(KneeL, 0);
        holdHip_ = sim_->jointAngle(HipL, 0);
        holdAnkle_ = sim_->jointAngle(AnkleL, 0);
        holdArms_ = sim_->jointAngle(ShoulderL, 0);
        standing_ = false;
    }
    if (standing_) return;
    if (p("standUp") > 0 && t - tLanding_ > absorbT_ + p("standDelay") && norm(st.vcom) < pd("standV", 0.5) && std::fabs(xi) < pd("standXi", 0.15)) {
        // Stand up and present (arms up), as athletes do after sticking.
        // [GUESS timing; competition video shows ~0.5-0.8 s from touchdown]
        standing_ = true;
        reports_.back().standAt = t - tLanding_;
        Pose up = makePose(0.0, 2.9, 0.05, 0.05, 0.0, 0.0, 0.25);
        m.moveTo(up, t, p("standTime"));
        return;
    }
    const double hip = std::clamp(holdHip_ + p("balHip") * xi, -0.2, 2.3);
    const double sh = std::clamp(holdArms_ + p("balArms") * xi, 0.0, 3.0);
    const double ank = std::clamp(holdAnkle_ - p("balAnkle") * xi, -0.5, 0.8);
    const double knee = std::clamp(holdKnee_ + p("balKnee") * std::fabs(xi), 0.0, 2.2);
    for (int j : {HipL, HipR}) m.moveDof(j, 0, hip, t, 0.06);
    for (int j : {ShoulderL, ShoulderR}) m.moveDof(j, 0, sh, t, 0.06);
    for (int j : {AnkleL, AnkleR}) m.moveDof(j, 0, ank, t, 0.06);
    for (int j : {KneeL, KneeR}) m.moveDof(j, 0, knee, t, 0.08);
}

void PassController::run(double tMax, double dt, std::vector<Frame>* frames, double frameDt) {
    double nextFrame = sim_->state().t;
    // (with frames: on through a fall, so a render shows him going down)
    while ((!finished_ || (frames && settling())) && sim_->state().t < tMax + (finished_ ? 2.0 : 0.0)) {
        if (frames && sim_->state().t >= nextFrame) {
            frames->push_back(captureFrame());
            nextFrame += frameDt;
        }
        step(dt);
    }
    if (frames) frames->push_back(captureFrame());
    if (!finished_) { crashed_ = true; crashReason_ = "time limit"; }
    closeSkillLoads();
}

}  // namespace tumble
