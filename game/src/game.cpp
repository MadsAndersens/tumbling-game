#include "game.hpp"
#include "runup.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <sstream>
#include <algorithm>

using namespace tumble;

namespace {
constexpr double kDt = 4e-4;            // engine step (same as the tuner)
constexpr double kRecordDt = 1.0 / 240; // timeline resolution

Quat quatFromMat(const Mat3& R) {
    Quat q;
    const double tr = R(0, 0) + R(1, 1) + R(2, 2);
    if (tr > 0) { double s = std::sqrt(tr + 1) * 2; q = {s / 4, (R(2, 1) - R(1, 2)) / s, (R(0, 2) - R(2, 0)) / s, (R(1, 0) - R(0, 1)) / s}; }
    else if (R(0, 0) > R(1, 1) && R(0, 0) > R(2, 2)) { double s = std::sqrt(1 + R(0, 0) - R(1, 1) - R(2, 2)) * 2; q = {(R(2, 1) - R(1, 2)) / s, s / 4, (R(0, 1) + R(1, 0)) / s, (R(0, 2) + R(2, 0)) / s}; }
    else if (R(1, 1) > R(2, 2)) { double s = std::sqrt(1 + R(1, 1) - R(0, 0) - R(2, 2)) * 2; q = {(R(0, 2) - R(2, 0)) / s, (R(0, 1) + R(1, 0)) / s, s / 4, (R(1, 2) + R(2, 1)) / s}; }
    else { double s = std::sqrt(1 + R(2, 2) - R(0, 0) - R(1, 1)) * 2; q = {(R(1, 0) - R(0, 1)) / s, (R(0, 2) + R(2, 0)) / s, (R(1, 2) + R(2, 1)) / s, s / 4}; }
    return q.normalized();
}
Quat slerp(Quat a, Quat b, double t) {
    double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0) { b = b * -1.0; d = -d; }
    if (d > 0.9995) return (a * (1 - t) + b * t).normalized();
    const double th = std::acos(d), s = std::sin(th);
    return a * (std::sin((1 - t) * th) / s) + b * (std::sin(t * th) / s);
}
bool isFootSeg(int s) { return s == FootL || s == FootR; }
}  // namespace

Sample Timeline::at(double t) const {
    if (s.empty()) return Sample{};
    if (t <= s.front().t) return s.front();
    if (t >= s.back().t) return s.back();
    // uniform-ish spacing: binary search
    size_t lo = 0, hi = s.size() - 1;
    while (hi - lo > 1) { size_t m = (lo + hi) / 2; (s[m].t <= t ? lo : hi) = m; }
    const Sample &a = s[lo], &b = s[hi];
    const double u = (t - a.t) / std::max(1e-9, b.t - a.t);
    Sample r = u < 0.5 ? a : b;
    r.t = t;
    for (int i = 0; i < kNumSeg; ++i) {
        r.o[i] = a.o[i] + (b.o[i] - a.o[i]) * u;
        r.R[i] = slerp(quatFromMat(a.R[i]), quatFromMat(b.R[i]), u).toMat();
    }
    r.com = a.com + (b.com - a.com) * u;
    r.vcom = a.vcom + (b.vcom - a.vcom) * u;
    r.sMat = float(a.sMat + (b.sMat - a.sMat) * u);
    r.form = u < 0.5 ? a.form : b.form;
    r.fist = float(a.fist + (b.fist - a.fist) * u);
    r.twist = (a.twist < 0 || b.twist < 0) ? (u < 0.5 ? a.twist : b.twist) : float(a.twist + (b.twist - a.twist) * u);
    r.twistTarget = u < 0.5 ? a.twistTarget : b.twistTarget;
    r.twistHeld = u < 0.5 ? a.twistHeld : b.twistHeld;
    r.airSom = u < 0.5 ? a.airSom : b.airSom; r.airToBest = u < 0.5 ? a.airToBest : b.airToBest; r.airLands = u < 0.5 ? a.airLands : b.airLands; r.airCame = u < 0.5 ? a.airCame : b.airCame;
    if (a.cp.size() == b.cp.size())
        for (size_t j = 0; j < r.cp.size(); ++j) {
            r.cp[j] = a.cp[j] + (b.cp[j] - a.cp[j]) * u;
            r.cpForce[j] = float(a.cpForce[j] + (b.cpForce[j] - a.cpForce[j]) * u);
        }
    return r;
}

Sample sampleFrom(const Simulator& sim, int skill) { return sampleFrom(sim, skill, sim.kinematics()); }

Sample sampleFrom(const Simulator& sim, int skill, const Kinematics& k) {
    Sample s;
    s.t = sim.time();
    s.R = k.R;
    s.o = k.origin;
    s.com = sim.state().com;
    s.vcom = sim.state().vcom;
    s.cp = k.cp;
    s.sMat = float(sim.xstate().sMat);
    s.cpForce.resize(k.cp.size());
    const auto& cs = sim.contacts();
    for (size_t j = 0; j < k.cp.size() && j < cs.size(); ++j) s.cpForce[j] = cs[j].active ? float(cs[j].force.z) : 0.f;
    s.skill = skill;
    return s;
}

std::vector<Sample> motionSamples(const Body& body, const RefMotion& clip, double t0, double t1, int skill) {
    std::vector<Sample> out;
    auto comAt = [&](double t) {
        const MotionState m = clip.at(t);
        return m.p + m.q.toMat() * body.aggregate(body.fk(m.a)).com;
    };
    const int n = std::max(1, int(std::lround((t1 - t0) / kRecordDt)));
    for (int i = 0; i <= n; ++i) {
        const double t = t0 + (t1 - t0) * i / n;
        const MotionState m = clip.at(t);
        const auto f = body.fk(m.a);
        const Mat3 R = m.q.toMat();
        Sample s;
        s.t = t;
        s.skill = skill;
        for (int j = 0; j < kNumSeg; ++j) { s.R[j] = R * f.R[j]; s.o[j] = m.p + R * f.o[j]; }
        s.com = m.p + R * body.aggregate(f).com;
        const double h = 1e-3, ta = std::max(clip.t0(), t - h), tb = std::min(clip.t1(), t + h);
        s.vcom = (comAt(tb) - comAt(ta)) * (1.0 / (tb - ta));
        for (const auto& c : body.contacts()) s.cp.push_back(s.o[c.seg] + s.R[c.seg] * c.local);
        for (double f : contactLoads(body, clip, t)) s.cpForce.push_back(float(f));
        out.push_back(std::move(s));
    }
    return out;
}

namespace {
// Rotate segment seg and everything distal to it about a world pivot.
void rotateSubtree(Sample& s, const Body& body, int seg, const Vec3& pivot, const Mat3& Rd) {
    const auto& segs = body.segments();
    for (int i = 0; i < kNumSeg; ++i) {
        int k = i;
        while (k >= 0 && k != seg) k = segs[k].parent;
        if (k != seg) continue;
        s.o[i] = pivot + Rd * (s.o[i] - pivot);
        s.R[i] = Rd * s.R[i];
    }
}
// Rotation matrix -> axis, angle (angle in [0, pi]).
void logRot(const Mat3& D, Vec3& axis, double& ang) {
    const double tr = D.m[0][0] + D.m[1][1] + D.m[2][2];
    ang = std::acos(std::clamp((tr - 1) * 0.5, -1.0, 1.0));
    axis = {D.m[2][1] - D.m[1][2], D.m[0][2] - D.m[2][0], D.m[1][0] - D.m[0][1]};
    if (ang > kPi - 1e-3) {   // near 180 deg: axis from the symmetric part
        int k = 0;
        for (int c = 1; c < 3; ++c) if (D.m[c][c] > D.m[k][k]) k = c;
        double v[3];
        for (int c = 0; c < 3; ++c) v[c] = 0.5 * (D.m[k][c] + D.m[c][k]);
        v[k] = std::sqrt(std::max(0.0, 0.5 * (D.m[k][k] + 1)));
        axis = {v[0], v[1], v[2]};
    }
}
Mat3 axisAngle(Vec3 a, double ang) {
    const double n = norm(a);
    if (n < 1e-9 || std::fabs(ang) < 1e-9) return Mat3::identity();
    return Quat::fromAxisAngle(a * (1.0 / n), ang).toMat();
}
}  // namespace

Sample secondaryMotion(const Sample& in, double tSince, double effort, bool lowerArms) {
    static Body body;
    static const bool off = std::getenv("TUMBLE_NO_LIFE") != nullptr;   // test switch
    Sample s = in;
    if (off) return s;
    // upright only: trunk axis close to vertical and hips high
    const Vec3 up = s.R[Thorax] * Vec3{0, 0, 1};
    if (up.z < 0.8 || s.o[Pelvis].z < 0.7) return s;
    if (lowerArms) {
        // after a while the arms come down to the sides and he stands straight: the
        // rotation of each segment relative to its parent is slerped to the standing
        // pose's, so an arm ends untwisted (a world-space swing leaves it rolled 180 deg)
        static const Sample stand = standingSample(0);
        const double u = std::clamp((tSince - 1.2) / 0.9, 0.0, 1.0);
        const double e = u * u * (3 - 2 * u);
        const auto& segs = body.segments();
        for (int i = Lumbar; e > 0 && i <= HandR; ++i) {   // (trunk, head and arms, each after its parent)
            const int par = segs[i].parent;
            const Mat3 cur = s.R[par].transpose() * s.R[i];
            const Mat3 tgt = stand.R[par].transpose() * stand.R[i];
            Vec3 axis; double ang;
            logRot(cur.transpose() * tgt, axis, ang);
            const Mat3 Rw = s.R[par] * (cur * axisAngle(axis, ang * e));
            rotateSubtree(s, body, i, s.o[i], Rw * s.R[i].transpose());
        }
    }
    const Vec3 lat = s.R[Pelvis] * Vec3{0, 1, 0};       // body's left
    const double rate = 0.23 + 0.35 * effort;           // breaths per second
    const double ph = 2 * kPi * rate * tSince;
    const double br = (0.010 + 0.025 * effort) * (0.5 - 0.5 * std::cos(ph));   // inhale 0 -> 1
    // chest rises: thorax extends a little about the lumbar joint, shoulders lift
    rotateSubtree(s, body, Thorax, s.o[Thorax], axisAngle(lat, -br));
    for (int arm : {UpperArmL, UpperArmR}) {
        const Vec3 lift = s.R[Thorax] * Vec3{0, 0, 0.012 * br / 0.035};
        for (int i : {arm, arm + 1, arm + 2}) s.o[i] = s.o[i] + lift;
    }
    // head: slow drift, a little nod with the breath
    const double nod = 0.02 * std::sin(2 * kPi * 0.11 * tSince) + 0.4 * br;
    const double turn = 0.05 * std::sin(2 * kPi * 0.07 * tSince + 1.0) * std::clamp(tSince / 1.5, 0.0, 1.0);   // (from where he looks to begin with)
    rotateSubtree(s, body, Head, s.o[Head], axisAngle(s.R[Thorax] * Vec3{0, 0, 1}, turn) * axisAngle(lat, nod));
    return s;
}

Sample standingSample(double x) {
    static Body body;
    Simulator sim(body);
    Pose st = standingPose();
    sim.motor() = MotorProgram(st, 0);
    sim.placeOnGround(x, Quat::fromAxisAngle({0, 0, 1}, kPi), {0, 0, 0}, {0, 0, 0});
    Sample s = sampleFrom(sim, 0);
    for (auto& f : s.cpForce) f = 0;
    return s;
}

SkillId chooseTakeoff(bool up, bool down, bool left, bool shift, int saltos) {
    // Keys held at Space: the number of somersaults (hold 2 or 3, or Ctrl for
    // 2; none = 1), the shape (Left = tuck, none = straight) and Shift for a
    // twisting salto (the amount is then set by holding Shift in the air).
    if (up) return SkillId::BackHandspring;
    if (down) return SkillId::Whip;
    if (saltos >= 3) return shift ? SkillId::Miller : SkillId::TripleBackTuck;   // 3+Shift: three twists
    if (saltos == 2) {
        if (left) return shift ? SkillId::FullFullTuck : SkillId::DoubleBackTuck;
        return shift ? SkillId::FullFullLayout : SkillId::DoubleLayout;
    }
    if (left) return SkillId::BackTuck;
    if (shift) return SkillId::FullTwist;
    return SkillId::BackLayout;
}

void judgeFinalPosture(const Timeline& tl, PassOutcome& o) {
    if (tl.s.empty() || o.crashed) return;
    const Sample& e = tl.s.back();
    const Vec3 ax = e.o[Head] - e.o[Pelvis];
    const double up = ax.z / std::max(1e-9, std::sqrt(ax.x * ax.x + ax.y * ax.y + ax.z * ax.z));
    // trunk more than 55 deg from vertical, or hips below 0.45 m (sitting/kneeling)
    if (std::getenv("TUMBLE_DEBUG")) std::fprintf(stderr, "final posture: pelvis z %.2f, trunk %.0f deg from vertical\n", e.o[Pelvis].z, std::acos(std::clamp(up, -1.0, 1.0)) * 180 / kPi);
    if (up < std::cos(55 * kPi / 180) || e.o[Pelvis].z < 0.45) {
        o.crashed = true;
        o.stuck = false;
        o.reason = e.o[Pelvis].z < 0.45 ? "sat down after landing" : "fell over after landing";
    }
}

std::string classify(const SkillReport& r, bool tucked, bool piked) {
    if (r.id == SkillId::RoundOff) return "Round-off";
    if (r.id == SkillId::BackHandspring) return "Back handspring";
    if (r.id == SkillId::Whip) return "Whip";
    const double som = r.somersault, tw = std::fabs(r.twist);
    const int nS = std::max(0, (int)std::lround(som));
    const int halfTw = (int)std::lround(tw * 2);
    const char* shape = piked ? "pike" : (tucked ? "tuck" : "layout");
    std::string name;
    if (nS <= 0) name = "Short rotation";
    else if (nS == 1) {
        if (halfTw >= 5) name = std::string("Two-and-a-half twist");
        else if (halfTw == 4) name = std::string("Double full");
        else if (halfTw == 3) name = std::string("One-and-a-half twist");
        else if (halfTw == 2) name = std::string("Full twist");
        else if (halfTw == 1) name = std::string("Half twist");
        else name = std::string("Back ") + shape;
    } else if (nS == 2) {
        const std::string sh = piked ? " (pike)" : (tucked ? " (tuck)" : "");
        if (halfTw >= 6) name = "Miller" + sh;                       // double, three twists
        else if (halfTw >= 4) name = "Full-full" + sh;               // double, two twists
        else if (halfTw >= 2) name = "Double with a full" + sh;
        else if (halfTw == 1) name = "Double with a half" + sh;
        else name = piked || tucked ? std::string("Double back ") + shape : std::string("Double layout");
    } else name = std::string(nS == 3 ? "Triple " : "Quadruple ") + (piked || tucked ? "back " : "") + shape;
    if (halfTw == 2 && (tucked || piked) && nS == 1) name = std::string("Full-twisting ") + shape;
    return name;
}

// ---------------------------------------------------------------- passes
namespace {
// The player can tuck or twist out of any salto takeoff, but the engine keeps
// shape timings per skill: lend the takeoff skill the flight parameters it
// lacks from the back tuck / full twist techniques (INTERIM until the engine
// separates takeoff technique from flight shape).
bool isSaltoId(SkillId id) {
    return id == SkillId::BackTuck || id == SkillId::BackLayout || id == SkillId::FullTwist ||
           id == SkillId::DoubleFull || id == SkillId::DoubleBackTuck || int(id) > int(SkillId::Landing);   // + the big skills
}
Params lentFlightParams(SkillId takeoff, const Params& have) {
    Params p = defaultParams(takeoff);
    for (auto& kv : have) p[kv.first] = kv.second;
    Params extra;
    for (SkillId donor : {SkillId::BackTuck, SkillId::FullTwist, SkillId::BackLayout})
        for (auto& kv : defaultParams(donor))
            if (!p.count(kv.first) && !extra.count(kv.first)) extra[kv.first] = kv.second;
    return extra;
}
std::vector<Params> liveParams(const std::vector<SkillId>& pass, const PassResult* plan) {
    std::vector<Params> prm = plan ? plan->params : std::vector<Params>{};
    prm.resize(pass.size() + 1);
    if (pass[0] == SkillId::FrontSalto) { prm[0]["level"] = LiveRun::level(); return prm; }
    const size_t last = pass.size() - 1;
    if (isSaltoId(pass[last]))
        for (auto& kv : lentFlightParams(pass[last], prm[last])) prm[last].insert(kv);
    return prm;
}
double entrySpeed(const std::vector<SkillId>& pass) {
    return pass[0] == SkillId::RoundOff ? kRoundOffRunSpeed : defaultParams(pass[0]).at("startSpeed");
}
bool isTuckSkill(SkillId id) {
    return id == SkillId::BackTuck || id == SkillId::DoubleBackTuck || id == SkillId::FullFullTuck || id == SkillId::TripleBackTuck || id == SkillId::QuadBackTuck ||
           id == SkillId::FullInTuck || id == SkillId::FullOutTuck;
}
// What the judges need to know of an element (score.*)
void judgeFields(const SkillReport& r, ElementResult& e) {
    e.kind = r.id == SkillId::RoundOff ? 0 : r.id == SkillId::BackHandspring ? 1 : r.id == SkillId::Whip ? 2 : 3;
    e.shape = r.free ? r.shape : r.id == SkillId::BackPike ? Shape::Pike : isTuckSkill(r.id) ? Shape::Tuck : Shape::Tight;
    e.came = r.came;
    e.kickOut = r.kickOut;
    e.style = r.style;
}
}  // namespace

std::string passLabel(const std::vector<SkillId>& pass) {
    std::string label;
    for (size_t i = 0; i < pass.size(); ++i) label += (i ? " - " : "") + displayName(pass[i]);
    return label;
}

std::string displayName(SkillId id) {
    switch (id) {
        case SkillId::RoundOff: return "Round-off";
        case SkillId::BackHandspring: return "Back handspring";
        case SkillId::Whip: return "Whip";
        case SkillId::BackTuck: return "Back tuck";
        case SkillId::BackLayout: return "Back layout";
        case SkillId::FullTwist: return "Full twist";
        case SkillId::DoubleFull: return "Double full";
        case SkillId::DoubleBackTuck: return "Double back tuck";
        case SkillId::Landing: return "Landing";
        case SkillId::DoubleLayout: return "Double layout";
        case SkillId::FullFullLayout: return "Full-full (straight)";
        case SkillId::FullFullTuck: return "Full-full (tuck)";
        case SkillId::TripleBackTuck: return "Triple back tuck";
        case SkillId::Miller: return "Miller";
        case SkillId::TripleLayout: return "Triple layout";
        case SkillId::QuadBackTuck: return "Quadruple back tuck";
        case SkillId::HalfTwist: return "Half twist";
        case SkillId::OneHalfTwist: return "1 1/2 twist";
        case SkillId::FullInTuck: return "Full-in (tuck)";
        case SkillId::FullOutTuck: return "Full-out (tuck)";
        case SkillId::BackPike: return "Back pike";
        case SkillId::FullInLayout: return "Full-in (straight)";
        case SkillId::FullOutLayout: return "Full-out (straight)";
#ifdef TUMBLE_HAS_FLY
        case SkillId::Salto: return "Salto";
        case SkillId::FrontSalto: return "Front";
#endif
        default: break;
    }
    return "?";
}

Sample passStartSample(const std::vector<SkillId>& pass) {
    Body body;
    if (pass[0] == SkillId::RoundOff) return makeRunUp(body, false).samples.front();
    Simulator sim(body);
    PassController pc(sim, pass);
    pc.reset(entrySpeed(pass));
    return sampleFrom(sim, 0);
}

std::vector<SkillId> livePass(bool left, bool shift, int saltos) {
    return {SkillId::RoundOff, SkillId::BackHandspring, chooseTakeoff(false, false, left, shift, saltos)};
}

bool freePlayAvailable() {
#ifdef TUMBLE_HAS_CHOOSE_NEXT
    return true;
#else
    return false;
#endif
}

SkillId chooseFly(bool up, bool down, bool left, bool shift, int saltos) {
#ifdef TUMBLE_HAS_FLY
    if (LiveRun::flyControls()) {
        // Space + Down = handspring (hands go down to the track), Space + Up
        // = a salto, so Up held before the takeoff (as players hold Left for a
        // tuck) starts the tight straight instead of a handspring. Whips need
        // no key: they run by themselves. Default since
        // 2026-12-23; TUMBLE_HANDSPRING_UP=1 = the old keys
        // (Space + Up = handspring, Space + Down = whip).
        static const bool hsDown = std::getenv("TUMBLE_HANDSPRING_UP") == nullptr;
        if (hsDown) return down && !left ? SkillId::BackHandspring : SkillId::Salto;
        if (up && !left) return SkillId::BackHandspring;
        if (down && !left) return SkillId::Whip;
        return SkillId::Salto;
    }
#endif
    return chooseElement(up, down, left, shift, saltos);
}

SkillId chooseElement(bool up, bool down, bool left, bool shift, int saltos) {
    if (up) return SkillId::BackHandspring;
    if (down && left && saltos == 1) return SkillId::BackPike;   // Mads: Left+Down = pike
    if (down) return SkillId::Whip;
    return chooseTakeoff(false, false, left, shift, saltos);
}

std::vector<std::vector<SkillId>> livePasses() {
    // most likely first
    return {livePass(false, false, false), livePass(true, false, false), livePass(false, true, false),
            livePass(true, false, true), livePass(false, true, true)};
}

PassResult simulatePass(const std::vector<SkillId>& pass, bool adaptive, const std::atomic<bool>* stop, std::atomic<double>* progress) {
    PassResult res;
    Body body;
    Simulator sim(body);
    PassController pc(sim, pass);
    pc.adaptive = adaptive;
    pc.reset(entrySpeed(pass));
    Timeline& tl = res.timeline;
    // The engine starts at the round-off's first hand: the run-up comes before.
    if (pass[0] == SkillId::RoundOff) tl.s = makeRunUp(body, false).samples;
    double next = 0;
    while (!pc.finished() && sim.time() < 12.0) {
        if (stop && *stop) return res;
        if (sim.time() >= next) { tl.s.push_back(sampleFrom(sim, pc.currentSkill(), pc.shown())); next = sim.time() + kRecordDt; }
        pc.step(kDt);
        if (progress) *progress = sim.time();
    }
    tl.s.push_back(sampleFrom(sim, pc.currentSkill(), pc.shown()));
    PassOutcome& o = res.outcome;
    o.finished = true; o.crashed = pc.crashed(); o.reason = pc.crashReason();
    for (const auto& r : pc.reports()) {
        if (r.id == SkillId::Landing) { o.stuck = r.stuck; o.step = r.step; o.hands = r.hands; continue; }
        ElementResult e;
        e.technique = skillName(r.id);
        e.name = classify(r, isTuckSkill(r.id), r.id == SkillId::BackPike);
        // big skills are played from their clips: named by the element unless clearly short
        if (int(r.id) > int(SkillId::Landing) && r.somersault > 0.8 * skillSomersaults(r.id)) e.name = displayName(r.id);
        e.somersault = r.somersault; e.twist = r.twist; e.peakCom = r.peakCom; e.flight = r.flightTime;
        e.vz = r.vTakeoff.z; e.landedOnFeet = r.landedOnFeet; e.tTakeoff = r.tTakeoff;
        judgeFields(r, e);
        o.elements.push_back(e);
    }
    judgeFinalPosture(tl, o);
    res.params = pc.params();
    res.trackEnd = takeoffEdge(tl);
    return res;
}

// ---------------------------------------------------------------- PassPlanner
PassPlanner::PassPlanner(std::vector<std::vector<SkillId>> passes) : passes_(std::move(passes)), results_(passes_.size()) {
    th_ = std::thread([this] {
        for (size_t i = 0; i < passes_.size() && !stop_; ++i) {
            auto r = std::make_shared<PassResult>(simulatePass(passes_[i], true, &stop_));
            if (stop_) break;
            { std::lock_guard<std::mutex> lk(mu_); results_[i] = r; }
            ++done_;
            if (std::getenv("TUMBLE_DEBUG"))
                std::fprintf(stderr, "planned %s: %s\n", passLabel(passes_[i]).c_str(), r->outcome.crashed ? r->outcome.reason.c_str() : "lands");
        }
    });
}
PassPlanner::~PassPlanner() { stop_ = true; if (th_.joinable()) th_.join(); }
std::shared_ptr<const PassResult> PassPlanner::get(const std::vector<SkillId>& pass) const {
    std::lock_guard<std::mutex> lk(mu_);
    for (size_t i = 0; i < passes_.size(); ++i)
        if (passes_[i] == pass) return results_[i];
    return nullptr;
}

// ---------------------------------------------------------------- LiveRun
LiveRun::LiveRun(std::vector<SkillId> pass, bool assist, std::shared_ptr<const PassResult> plan, bool locateTakeoff, const Athlete& who, bool airTrack)
    : sim_(body_), pass_(pass), last_(int(pass.size()) - 1), pc_(sim_, pass, liveParams(pass, plan.get())), assist_(assist), planned_(plan != nullptr) {
    // INTERIM: the look-ahead costs seconds of CPU; a plan carries its result.
    pc_.athlete = who;
#ifdef TUMBLE_HAS_AIR_TRACK
    if (airTrack) pc_.surface = Surface::AirTrack;
#endif
    air5_ = airTrack;
    pc_.adaptive = false;
    pc_.autopilot = true;   // the elements before the player's run on the autopilot
#ifdef TUMBLE_HAS_TWIST_SNAP
    pc_.twistSnap = assist_;   // Coach: a twist the player starts ends on the nearest half turn
#endif
    if (pass_[0] == SkillId::FrontSalto) return;   // (freestyle() goes on from here)
    pc_.reset(entrySpeed(pass_));
    if (pass_[0] == SkillId::RoundOff) tl_.s = makeRunUp(body_, false, pc_.runPace()).samples;
    clock_ = tl_.s.empty() ? 0.0 : tl_.s.front().t;
    if (std::getenv("TUMBLE_LAYOUT_LOG") && !tl_.s.empty()) { double lo = 1e9; for (const auto& s : tl_.s) lo = std::min(lo, s.com.x); std::fprintf(stderr, "run starts at %.2f\n", lo); }
    record();
    if (plan) {
        trackEnd_ = plan->trackEnd;   // same technique, same takeoff point
    } else if (locateTakeoff) {
        // Where will the takeoff of the player's element be? Run the pass up
        // to it on a copy (no player input acts before then), so the landing
        // mat can be placed right behind the takeoff point.
        Simulator s2(body_);
        PassController p2(s2, pass_, liveParams(pass_, nullptr));
        p2.adaptive = false;
        p2.reset(entrySpeed(pass_));
        Timeline t2;
        while (s2.time() < 6.0 && !p2.finished()) {
            p2.step(kDt);
            if (t2.s.empty() || s2.time() - t2.s.back().t >= kRecordDt) t2.s.push_back(sampleFrom(s2, 0));
            if (int(p2.reports().size()) > last_ && p2.reports()[last_].tTakeoff > 0) break;
        }
        t2.s.push_back(sampleFrom(s2, 0));   // in flight: closes the contact interval
        trackEnd_ = takeoffEdge(t2);
    }
}

double takeoffEdge(const Timeline& tl) {
    static Body body;
    const auto& cps = body.contacts();
    // contact intervals on the feet
    struct Iv { size_t a, b; };
    std::vector<Iv> iv;
    bool in = false;
    for (size_t i = 0; i < tl.s.size(); ++i) {
        bool c = false;
        for (size_t j = 0; j < tl.s[i].cp.size() && j < cps.size(); ++j)
            if (isFootSeg(cps[j].seg) && tl.s[i].cpForce[j] > 1.f) c = true;
        if (c && !in) iv.push_back({i, i});
        if (c) iv.back().b = i;
        in = c;
    }
    if (iv.empty()) return 0.4;
    // the takeoff is the foot contact before the longest flight (bounces at
    // takeoff or landing make short gaps), or the only contact if none follows
    size_t best = 0;
    double longest = -1;
    for (size_t i = 0; i + 1 < iv.size(); ++i) {
        const double gap = tl.s[iv[i + 1].a].t - tl.s[iv[i].b].t;
        if (gap > longest) { longest = gap; best = i; }
    }
    if (iv.size() == 1) best = 0;
    const Iv& k = iv[best];
    double xmax = -1e9;
    for (size_t i = k.a; i <= k.b; ++i)
        for (size_t j = 0; j < tl.s[i].cp.size() && j < cps.size(); ++j)
            if (isFootSeg(cps[j].seg) && tl.s[i].cpForce[j] > 1.f) xmax = std::max(xmax, tl.s[i].cp[j].x);
    return xmax + 0.10;
}

std::unique_ptr<LiveRun> LiveRun::freePlay(SkillId second, bool assist, const Athlete& who, bool airTrack, int passNo) {
    // The engine pass starts as round-off + the first choice; chooseNext
    // replaces what follows at runtime. Landing physics (mat) comes with the
    // element after the last one chosen.
    auto r = std::make_unique<LiveRun>(std::vector<SkillId>{SkillId::RoundOff}, assist, nullptr, false, who, airTrack);
    static std::atomic<int> passes{0};   // (the title's and the previews' passes run in other threads)
    r->free_ = true;
    r->passNo_ = passNo >= 0 ? passNo : passes++;
    r->log_ = std::make_shared<KeyLog>();
    r->log_->second = second; r->log_->assist = assist; r->log_->airTrack = airTrack;
    r->log_->level = level(); r->log_->whipHeight = whipHeight(); r->log_->pass = r->passNo_;
    r->go_ = false;
    r->touchT_.assign(1, 0.0);   // round-off hand contact
    r->chooseNext(second);
    r->trackEnd_ = freePlayTrackEnd(who, airTrack);
#ifdef TUMBLE_HAS_AIM
    // Mads 17:55: the whips before the eighth skill stretch or shorten a little
    // (at most 0.4 m each) so it takes off 0.65-2.25 m before the mat (feet);
    // x is his centre of mass at that touchdown. What can't be hidden shows.
    // (farther off, a low double comes down just short of the mat and a ninth
    // skill follows)
    if (!std::getenv("TUMBLE_NO_AIM")) r->pc_.aimAt(r->skills() - 1, r->trackEnd_ - 2.7, r->trackEnd_ - 1.1);
#endif
    return r;
}

double freePlayHandsX() {
    static const double hx = freePlayTrackEnd() - freeTrackFromHands();
    return hx;
}

double freePlayTrackEnd(const Athlete& who, bool airTrack) {
    Body body;
    Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(entrySpeed({SkillId::RoundOff}));
    double hx = 1e9;
    const auto k = sim.kinematics();
    const auto& cps = body.contacts();
    for (size_t j = 0; j < k.cp.size() && j < cps.size(); ++j)
        if (cps[j].seg == HandL || cps[j].seg == HandR) hx = std::min(hx, k.cp[j].x);
    return (hx < 1e8 ? hx : sim.state().com.x) + freeTrackFromHands(who, airTrack);
}

double freeTrackFromHands(const Athlete& who, bool airTrack) {
    static const double beyond[3] = {2.10, 1.51, 0.95};   // m from where his last salto takes off to the mat, by level
    const int lv = LiveRun::level();
    if (!airTrack && who.speed == 1 && who.strength == 1 && who.rotation == 1 && who.technique == 1) return kFreeTrackFromHands[lv];
    static std::mutex mu;
    static std::map<std::array<double, 6>, double> known;
    const std::array<double, 6> key{who.speed, who.strength, who.rotation, who.technique, double(lv), double(airTrack)};
    std::lock_guard<std::mutex> hold(mu);
    if (const auto it = known.find(key); it != known.end()) return it->second;
#ifdef TUMBLE_HAS_AIR_TRACK
    const double way = airTrack ? PassController::wayTo(LiveRun::kAirSkills - 1, who, lv, Surface::AirTrack) : PassController::wayTo(LiveRun::kFreeSkills - 1, who, lv);
#else
    const double way = PassController::wayTo(airTrack ? LiveRun::kAirSkills - 1 : LiveRun::kFreeSkills - 1, who, lv);
#endif
    return known[key] = way + beyond[lv];
}

// Punch timing: Space for element i+1 is pressed around element i's
// contact. press time p, touchdown td and takeoff to of element i.
const char* timingGrade(double p, double td, double to) {
    if (p < 0 || td < 0) return "";
    if (to > 0 && p > to) return "Late";
    if (p >= td - 0.10) return "Perfect";
    if (p >= td - 0.35) return "Good";
    return "Early";
}

// (over the hands too: in a round-off or a handspring the landing on the feet
// is what a press is timed against)
int LiveRun::setupTramp(const Setup& s) {
    double track = 0;
    for (size_t i = 1; i < s.pieces.size(); ++i) {
        const auto& p = s.pieces[i];
        if (p.kind == PieceKind::MiniTramp || p.kind == PieceKind::DoubleMini) return int(i);
        if (p.kind == PieceKind::Mat || (track += p.length) > 8) return -1;   // (more than that is for tumbling on)
    }
    return -1;
}

std::unique_ptr<LiveRun> LiveRun::freestyle(const Setup& setup, bool assist, const Athlete& who) {
    static std::atomic<int> passes{0};
    const int tramp = setupTramp(setup);
    int air = 0, mat = setup.next(PieceKind::Mat);
    for (const auto& p : setup.pieces) air += p.kind == PieceKind::AirTrack ? 1 : p.kind == PieceKind::Track ? -1 : 0;
    // [the engine knows one surface for a whole pass: the one there is more of]
    auto r = std::make_unique<LiveRun>(std::vector<SkillId>{tramp >= 0 ? SkillId::FrontSalto : SkillId::RoundOff}, assist, nullptr, false, who, air > 0);
    r->free_ = true;
    r->air5_ = false;
    r->passNo_ = passes++;
    r->setup_ = std::make_shared<Setup>(setup);
    r->touchT_.assign(1, 0.0);
    // x = 0 is where his feet touch the bed, or the hands of the round-off the track
    r->setupX0_ = tramp >= 0 ? -bedOf(setup, tramp).x : -std::max(setup.start(1) + 0.6, 15.6);   // (he starts 15.1 m before the hands: behind a short strip they come further along the track)
    r->pc_.setCourse(setup, r->setupX0_);
    r->trackEnd_ = r->setupX0_ + setup.start(mat >= 0 ? mat : int(setup.pieces.size()));
    if (tramp >= 0) {
        const auto s = PassController::frontSetting(setup, r->setupX0_, tramp, who, level());
        r->pc_.reset(kRoundOffRunSpeed);
        r->tl_.s = makeRunToBed(r->body_, s, setup.zAt(setup.start(tramp) - 0.01), -r->setupX0_, r->pc_.runPace());
        r->clock_ = r->tl_.s.front().t;
        r->record();
    } else {
        r->pc_.reset(kRoundOffRunSpeed);
        r->go_ = false;
    }
    if (tramp < 0 || setup.pieces[tramp + 1].kind != PieceKind::Mat) r->autoFillAfter(0);
    return r;
}

// Space for the takeoff from the trampoline: best as his feet touch the bed.
void LiveRun::pressBed(double beat) {
    const double wide = level() == 0 ? 1.4 : level() == 1 ? 1.0 : 0.7;
    if (bedPressed_ || beat < -0.6) return;
    bedPressed_ = true;
    const std::string g = beat < -0.22 * wide ? "Early" : beat < -0.09 * wide ? "Good" : beat <= 0.035 * wide ? "Perfect" : beat <= FrontSalto::kLatePress ? "Good" : "Late";
    pc_.punch(g == "Perfect" ? 1.0 : g == "Good" ? 0.6 : 0.2);
    flash(g);
    pressT_.resize(pass_.size(), -1.0); pressGrade_.resize(pass_.size());
    pressT_[0] = beat; pressGrade_[0] = g;
}

double LiveRun::predictedLead() const { return pc_.onFeet() ? 1.0 : pc_.timeToLanding(); }

double LiveRun::speedChange(double* at) const {
    const auto& reps = pc_.reports();
    for (int i = int(reps.size()) - 1; i >= 1; --i)
        if (reps[i].tTakeoff > 0 && reps[i - 1].tTakeoff > 0) {
            if (at) *at = reps[i].tTakeoff;
            return reps[i].vTakeoff.x / reps[i].pace - reps[i - 1].vTakeoff.x / reps[i - 1].pace;
        }
    if (at) *at = -1;
    return 0;
}

bool LiveRun::landsOnMat() const {
    if (!tookOff() || sim_.inContact() || (setup_ && pc_.ontoBed())) return false;   // (a trampoline just before the mat: he is guided onto its bed)
    const auto& st = sim_.state();
    // the same answer all through the flight: he may touch down lower than the
    // height counted to here, and must not change his mind down there
    const double g = 9.81, vz = st.vcom.z, disc = vz * vz + 2 * g * (st.com.z - 0.85);
    const double lead = disc > 0 ? (vz + std::sqrt(disc)) / g : 0.0;
    return st.com.x + st.vcom.x * lead + 0.3 >= trackEnd_;
}

bool LiveRun::landsOnBed() const {
    return setup_ && tookOff() && !sim_.inContact() && (pc_.ontoBed() || pc_.trampolineAt(sim_.state().com.x + sim_.state().vcom.x * predictedLead() + 0.45) >= 0);
}

bool LiveRun::chooseNext(SkillId next) {
    if (!free_ || pc_.finished()) return false;
    if (landsOnMat()) return false;   // this landing is on the end mat: the pass ends there
    const int cur = pc_.currentSkill();
    // (and once his feet are down on it, it is over too)
    if (pc_.onFeet() && (cur >= int(pass_.size()) || pass_[cur] == SkillId::Landing) && sim_.state().com.x + 0.3 >= trackEnd_) return false;
    // Late choice (engine canChoose): in the air Space picks the element that
    // takes off from the coming landing (cur + 1); in the first ~0.045 s of a
    // contact it still picks the one taking off from it (cur). After that the
    // press is Late: the element (the game's weak whip, if nothing was
    // pressed) is kept and the press is used up.
    auto markLate = [&](int i) {
        if (i < 0) return false;
        pressGrade_.resize(std::max<size_t>(pressGrade_.size(), i + 1));
        if (i < int(autoFill_.size()) && autoFill_[i]) pressGrade_[i] = "Late";
        flash("Late");
        return true;
    };
    bool late = false;
    int idx;
    // Over-rotated out of a double he has to do a handspring first: the skill
    // picked now comes after it.
    if (pc_.forcedHandspring(pc_.onFeet() ? cur : cur + 1) && next != SkillId::BackHandspring) {
        carry_ = next; carrying_ = true;
        flash("Handspring first, then " + displayName(next));
        return true;
    }
    if (pc_.onFeet()) {   // (on the hands of a handspring he is still on his way to the landing)
        if (!pc_.canChoose(cur)) {
            markLate(cur);
            // a different skill pressed too late: say so (the one in progress goes on)
            // a different skill pressed too late is not lost: the one in progress
            // goes on and the pressed one is taken at the next landing (Late)
            if (cur < int(pass_.size()) && pass_[cur] != next && !isSaltoId(pass_[cur])) {
                carry_ = next; carrying_ = true;
                flash("Late: " + displayName(next) + " next");
            } else if ((cur >= int(pass_.size()) || pass_[cur] == SkillId::Landing || isSaltoId(pass_[cur])) && sim_.state().com.x < trackEnd_ - 0.3) {
                // a salto's landing can't be turned into another element yet:
                // say why the pass ended (press before the feet come down)
                flash("Too late: landed");
            }
            return true;
        }
        idx = cur;
    } else {
        idx = cur + 1;
        if (!pc_.canChoose(idx)) return false;
        // just after a takeoff (< 0.15 s) a press is late for the contact that
        // ended, not early for the next: the element that left is marked Late;
        // a whip press is used up, any other element is still taken (Late)
        if (!carried_ && cur < int(pc_.reports().size()) && pc_.reports()[cur].tTakeoff > 0 &&
            sim_.time() - pc_.reports()[cur].tTakeoff < 0.15 && cur < int(autoFill_.size()) && autoFill_[cur]) {
            markLate(cur);
            if (next == SkillId::Whip) return true;
            late = true;
        }
    }
    if (idx >= kMaxElements) return false;   // pass full
    if (free_ && !setup_ && idx >= skills() && !std::getenv("TUMBLE_NO_EIGHT")) return false;   // eight skills done
#ifdef TUMBLE_HAS_CHOOSE_NEXT
    // Replaces that element and cuts the pass after it.
    // the same element pressed again: keep the first press (and its punch)
    const bool wasAuto = idx < int(autoFill_.size()) && autoFill_[idx];
    if (int(pass_.size()) > idx && pass_[idx] == next && !wasAuto) return true;
    // Punch: the timing grade predicted at the press (Perfect gives that
    // element's takeoff up to +3 %, Early -3 %; engine scales within physics).
    // the 5 classic saltos borrow flight parameters; the big skills run on their own clips
    Params ov = isSaltoId(next) && int(next) < int(SkillId::Landing) ? lentFlightParams(next, {}) : Params{};
    std::string grade;
    static const bool noPunch = std::getenv("TUMBLE_NO_PUNCH") != nullptr;   // test switch
    if (idx >= (frontFirst() ? 1 : 2) && !noPunch) {
        // predicted grade at the press: on the feet = on the beat; before
        // that: by the time until they come down
        const double lead = predictedLead();
        // in contact: by the time since the touchdown (the engine takes a pick
        // up to 0.045 s into a whip contact, 0.08 s into a salto landing)
        const double wide = air5_ ? 1.5 : 1.0;   // (the air track gives half as long again for every key, like the engine)
        const double lateWin = (cur >= 1 && cur - 1 < int(pass_.size()) && isSaltoId(pass_[cur - 1]) ? 0.08 : 0.045) * wide;
        const double sinceTd = cur < int(touchT_.size()) && touchT_[cur] >= 0 ? sim_.time() - touchT_[cur] : 0.0;
        const LevelTuning lt = tuning(level());
        std::string g = carried_ ? "Good" : late ? "Late" : pc_.onFeet() ? (sinceTd <= lt.perfectInContact * lateWin ? "Perfect" : sinceTd <= lt.goodInContact * lateWin ? "Good" : "Late") : lead <= lt.perfectLead * wide ? "Perfect" : lead <= lt.goodLead * wide ? "Good" : "Early";
#ifdef TUMBLE_TAKEOFF_BEAT
        // a salto's takeoff (engine 9a86f49): Perfect -0.10 to +0.02 s around the
        // feet, Early before (high, short, turns slowly), Late after (long and low)
        std::string say = g;
        if (!carried_ && !late && isSaltoId(next)) {
            const double beat = pc_.onFeet() ? sinceTd : -lead;
            g = beat < -0.10 * wide ? "Early" : beat <= 0.02 * wide ? "Perfect" : "Late";
            say = g == "Early" ? "Early: high, turns slowly" : g == "Late" ? "Late: long and low" : g;
        }
        if (!carried_) flash(say);
#else
        if (!carried_) flash(g);
#endif
        grade = carried_ ? "Late" : g;
        // punch q in [0,1] (engine 44f0b99): Perfect 1, Good 0.6, Early/Late
        // 0.2 - the real grade in both assist levels. A low q keeps the speed
        // but loses height: a long, low final skill.
        const double pu = g == "Perfect" ? 1.0 : g == "Good" ? lt.punchGood : lt.punchMiss;
        ov["punch"] = pu;
        // which way a miss goes (engine b6c38bd): early = short, late = over-rotated
        if (g == "Early") ov["punchDir"] = -1.0;
        else if (g == "Late") ov["punchDir"] = 1.0;
#ifdef TUMBLE_TAKEOFF_BEAT
        // height from the takeoff timing (engine): the press against the
        // touchdown he takes off from, in s (negative = before the feet)
        if (!carried_ && !late && isSaltoId(next)) {
            ov["beat"] = pc_.onFeet() ? sinceTd : -pc_.timeToLanding();
            ov["punch"] = 1.0; ov.erase("punchDir");   // the beat decides the takeoff, not the old grade
        }
#endif
    }
    // the element out of the round-off is picked during the run (no timing to
    // grade): a full punch, so the first whip builds speed like the others
    if (idx == 1 && !noPunch && !ov.count("punch")) ov["punch"] = 1.0;
    // the difficulty, on every element: the engine scales the takeoff (how much
    // an off-beat press costs, height for the speed, speed kept after a big
    // skill) and the kick-out tolerances from it (2026-12-23)
    ov["level"] = level();
    ov["pass"] = passNo_;
    if (next == SkillId::Whip) ov["whipHeight"] = whipHeight();
    if (std::getenv("TUMBLE_PUNCH_LOG")) std::fprintf(stderr, "set %d %s punch %.2f dir %.0f beat %.3f t %.3f\n", idx, displayName(next).c_str(), ov.count("punch") ? ov["punch"] : -1.0, ov.count("punchDir") ? ov["punchDir"] : 0.0, ov.count("beat") ? ov["beat"] : 99.0, sim_.time());
    if (!pc_.setElement(idx, next, ov)) return false;
    const bool same = !wasAuto && int(pass_.size()) > idx && pass_[idx] == next && int(pressT_.size()) > idx && pressT_[idx] >= 0;
    autoFill_.resize(std::max<size_t>(autoFill_.size(), idx + 1), 0);
    autoFill_[idx] = 0;
    autoFill_.resize(idx + 1);
    pass_.resize(idx);
    pass_.push_back(next);
    pressT_.resize(pass_.size(), -1.0);
    pressGrade_.resize(pass_.size());
    if (!same) { pressT_.back() = std::max(0.0, sim_.time()); pressGrade_.back() = grade; }   // re-pressing the same element keeps its first timing
    if (idx == cur) autoFillAfter(cur);   // setElement cut what followed: aim again for a (weak) whip after it
    return true;
#else
    (void)next;
    return false;
#endif
}

namespace {
bool isSalto(SkillId id) {
    return id == SkillId::BackTuck || id == SkillId::BackLayout || id == SkillId::FullTwist ||
           id == SkillId::DoubleFull || id == SkillId::DoubleBackTuck || int(id) > int(SkillId::Landing);   // + the big skills
}
}

bool LiveRun::playerElement(int i) const {
    if (i < 0 || i >= int(pass_.size())) return false;
    return free_ ? isSalto(pass_[i]) : i == last_;
}
bool LiveRun::tookOff() const {
    const int cur = pc_.currentSkill();
    return int(pc_.reports().size()) > cur && pc_.reports()[cur].tTakeoff > 0;
}
bool LiveRun::inFlight() const { return playerElement(pc_.currentSkill()) && tookOff() && !sim_.inContact(); }

void LiveRun::apply(const KeyEvent& e) {
    auto& m = sim_.motor();
    const double t = sim_.time();
    if (log_) log_->presses.push_back({e.key, e.down, e.arg, (clock_ < 0 ? std::max(clock_, e.t) : now()) - tl_.t0()});
    // Free play: the arrows only say which skill Space picks. They go down while
    // he is still in the salto before, and must not bend him there.
    if (free_ && flyControls() && (e.key == Key::Left || e.key == Key::Down || e.key == Key::Up)) {
        (e.key == Key::Left ? flyLeft_ : e.key == Key::Down ? flyDown_ : flyUp_) = e.down;
        flyShapeChanged();
        return;
    }
    if (free_ && (e.key == Key::Left || e.key == Key::Down)) return;
    switch (e.key) {
        case Key::Handspring:
            // its own key (Mads 2026-12-28: the minus key, Up stays the straight
            // position): a back handspring from the coming landing, like Space + Down
            if (e.down && free_) chooseNext(SkillId::BackHandspring);
            break;
        case Key::Space:
            if (!e.down || e.arg < 0) break;
            if (frontFirst() && pc_.currentSkill() == 0 && (clock_ < 0 || !tookOff())) { pressBed(e.t); break; }
            if (clock_ < 0) {
                go_ = true;
                if (SkillId(e.arg) == chooseElement(false, false, false, false, 1) || SkillId(e.arg) == chooseFly(false, false, false, false, 1)) break;   // no keys held: keep the element picked at the start
            }
            chooseNext(SkillId(e.arg));
            break;
        case Key::Left:
            if (e.down) {
                tuckHeld_ = true; leftDownAt_ = e.t;
                if (downDownAt_ >= 0 && e.t - downDownAt_ < 0.06) pikeHeld_ = true;
                if (inFlight() && !opened_) {
                    if (pikeHeld_) m.moveTo(pikePose(), t, 0.15);
                    else pc_.input(Input::Tuck);
                    everTucked_ = true;
                }
            } else {
                const bool was = tuckHeld_;
                tuckHeld_ = false; pikeHeld_ = false; leftDownAt_ = -1;
                if (was && inFlight() && everTucked_ && !opened_ && !assist_) {
                    pc_.input(Input::Open); opened_ = true;
                    if (!everTwisted_ || pass_[pc_.currentSkill()] != SkillId::DoubleFull) pc_.autopilot = true;
                }
            }
            break;
        case Key::Down:
            if (e.down) {
                downDownAt_ = e.t;
                if (tuckHeld_ && leftDownAt_ >= 0 && e.t - leftDownAt_ < 0.06) {
                    // INTERIM pike: engine has no Input::Pike yet; drive the motor directly
                    pikeHeld_ = true;
                    if (inFlight() && !opened_) m.moveTo(pikePose(), t, 0.15);
                } else if (inFlight() && !opened_ && !tuckHeld_ && !assist_) {
                    // Straight body: nothing to open; Down hands the spotting
                    // and landing to the autopilot from this moment (an engine
                    // Open here throws the landing arms too early).
                    if (everTucked_ || pikeHeld_) pc_.input(Input::Open);
                    opened_ = true;
                    pc_.autopilot = true;
                }
            } else downDownAt_ = -1;
            break;
        case Key::Shift:
            // Hold to twist (engine c1978d8): the twist starts on Shift down
            // (queued until the feet leave if pressed before takeoff) and the
            // arms stay wrapped while it is held. Release sets the amount:
            // Coach finishes on the nearest half turn, Elite unwraps now.
#ifdef TUMBLE_HAS_FLY_TWIST
            // fly controls (engine 08431f5): Shift goes to the engine as it is,
            // like the shape keys; the engine ends the twist on a whole turn
            if (free_ && flyControls()) {
                twistHeld_ = e.down;
                pc_.input(e.down ? Input::TwistHold : Input::TwistRelease);
                if (e.down) everTwisted_ = true;
                break;
            }
#endif
            if (e.down) {
                twistHeld_ = true;
                // INTERIM: the engine drops a planned twist while TwistHold is
                // held (lands sideways about half the time), so the twist is
                // picked at Space and flies as planned (TUMBLE_HOLD_TWIST=1 to try)
                if (holdTwist() && playerElement(pc_.currentSkill()) && !opened_ && (!tookOff() || inFlight())) {
                    pc_.input(Input::TwistHold); everTwisted_ = true;
                }
            } else {
                const bool was = twistHeld_;
                twistHeld_ = false;
                if (was && everTwisted_ && inFlight() && !twistReleased_) {
                    // Coach rounds towards whole turns: a release that would end
                    // on a half (1/2, 1 1/2) keeps the arms in until the next
                    // whole turn, unless it came clearly early (first ~40 %).
                    const double T = pc_.twistTarget(), done = twistDone();
                    const bool odd = T > 0.25 && std::fabs(std::fmod(T, 1.0) - 0.5) < 0.1;
                    // (engine 1545095 twists fast from the start: a half from a tap stays a half)
                    (void)done;
                    if (assist_ && odd && T > 1.0) deferRelease_ = true;
                    else releaseTwist();
                }
            }
            break;
        default: break;
    }
}

double LiveRun::addRunSteps() {
    RunUp r = makeRunUp(body_, true, pc_.runPace());
    const double longer = tl_.t0() - r.samples.front().t;
    handX_ = r.handX;
    extraSteps_ = true;
    tl_.s = std::move(r.samples);
    record();   // the engine's first moment, now further down the hall
    return longer;
}

bool LiveRun::flyTwist() {
#ifdef TUMBLE_HAS_FLY_TWIST
    return flyControls();
#else
    return false;
#endif
}

// ---------------------------------------------------------------- a pass from its keys
static thread_local int* ownLevel = nullptr;       // while replayKeys plays
static thread_local double* ownHeight = nullptr;

std::string keyLogText(const KeyLog& k) {
    std::ostringstream o;
    o << "tumbling keys 1\n" << int(k.second) << ' ' << k.assist << ' ' << k.airTrack << ' ' << k.level << ' ' << std::setprecision(17) << k.whipHeight << ' ' << k.pass << '\n';
    // microseconds: far finer than the steps of the engine, and the same on every computer
    for (const auto& p : k.presses) o << int(p.key) << ' ' << p.down << ' ' << p.arg << ' ' << std::llround(p.t * 1e6) << '\n';
    return o.str();
}

// What Space can ask for with the keys there are (chooseFly): anything else was not played.
static bool byKey(int skill) { return skill == int(SkillId::Salto) || skill == int(SkillId::Whip) || skill == int(SkillId::BackHandspring); }

bool readKeyLog(const std::string& text, KeyLog& k) {
    std::istringstream in(text);
    std::string a, b;
    int version = 0, second = 0, pass = 0, level = 0;
    long long before = 0;
    double height = 0;
    KeyLog q;
    if (!(in >> a >> b >> version >> second >> q.assist >> q.airTrack >> level >> height >> pass) || a != "tumbling" || b != "keys" || version != 1) return false;
    if (!byKey(second) || level < 0 || level > 2 || !(height >= 0.85 && height <= 1.5) || pass < 0) return false;
    q.second = SkillId(second); q.level = level; q.whipHeight = height; q.pass = pass;
    int key = 0, arg = 0;
    bool down = false;
    long long t = 0;
    while (in >> key >> down >> arg >> t) {
        if (key < 0 || key > int(Key::Handspring) || (arg != -1 && !byKey(arg)) || t < before || t > 60000000 || q.presses.size() >= 2000) return false;
        q.presses.push_back({Key(key), down, arg, double(t) * 1e-6});
        before = t;
    }
    if (!in.eof()) return false;
    k = std::move(q);
    return true;
}

std::unique_ptr<LiveRun> replayKeys(const KeyLog& k) {
    // (this thread only: another pass may be going on)
    int level = k.level;
    double height = k.whipHeight;
    ownLevel = &level;
    ownHeight = &height;
    auto run = LiveRun::freePlay(k.second, k.assist, {}, k.airTrack, k.pass);
    std::vector<KeyEvent> now;
    const auto passed = [&] { return run->time() - run->startTime(); };
    for (const auto& p : k.presses) {
        while (!run->done() && passed() < p.t - 1e-6) run->advance(run->startTime() + p.t - 5e-7, now, 1e9);   // (again after the extra steps: they move the clock)
        if (run->done()) break;
        now.push_back({p.key, p.down, run->time(), p.arg});
        run->advance(run->time() + (run->time() < 0 ? 0 : 1e-9), now, 1e9);
    }
    while (!run->done() && passed() < 60) run->advance(run->time() + 0.25, now, 1e9);
    ownLevel = nullptr;
    ownHeight = nullptr;
    return run;
}

double& LiveRun::whipHeight() { static double h = 1; return ownHeight ? *ownHeight : h; }
int& LiveRun::level() {
    if (ownLevel) return *ownLevel;
    static int l = [] { const char* e = std::getenv("TUMBLE_LEVEL"); return e ? std::clamp(std::atoi(e), 0, 2) : 1; }();
    return l;
}

LiveRun::LevelTuning LiveRun::tuning(int lv) {
    // perfectLead/goodLead: s before the touchdown that still grade Perfect/Good;
    // perfectInContact/goodInContact: share of the engine's late-pick time after
    // the touchdown; punchGood/punchMiss: takeoff quality for Good and for
    // Early/Late (1 = Perfect); out*: kick-out tolerances, for reference only:
    // the engine sets them itself from Params "level" (one table, there).
    switch (std::clamp(lv, 0, 2)) {
        case 0: return {0.30, 0.50, 1.0, 1.0, 0.90, 0.60, 0.14, 0.16, 0.30, 0.32, 1.2, 0.35};
        case 1: return {0.20, 0.45, 0.8, 0.90, 0.80, 0.50, 0.11, 0.13, 0.26, 0.28, 1.05, 0.30};
        default: return {0.10, 0.35, 0.4, 0.7, 0.60, 0.20, 0.07, 0.09, 0.17, 0.19, 0.7, 0.20};
    }
}

bool LiveRun::flyControls() {
#ifdef TUMBLE_HAS_FLY
    static const bool on = std::getenv("TUMBLE_PICK_AT_SPACE") == nullptr;
    return on;
#else
    return false;
#endif
}

void LiveRun::flyShapeChanged() {
#ifdef TUMBLE_HAS_FLY
    const Shape sh = flyLeft_ && flyDown_ ? Shape::Pike : flyLeft_ ? Shape::Tuck : flyUp_ ? Shape::Tight : Shape::Open;
    if (int(sh) == flyShape_) return;
    flyShape_ = int(sh);
    pc_.hold(sh);
#endif
}

LiveRun::AirView LiveRun::air() const {
    AirView v;
#ifdef TUMBLE_HAS_FLY
    const int cur = pc_.currentSkill();
    if (!flyControls() || !inFlight()) return v;
    if (cur >= int(pass_.size()) || (pass_[cur] != SkillId::Salto && pass_[cur] != SkillId::FrontSalto)) return v;
    const auto a = pc_.air();
    v.som = a.som; v.toBest = a.kickOut; v.landsAs = displayName(a.landsAs); v.lands = int(a.landsAs); v.came = a.came; v.falls = a.falls;
#ifdef TUMBLE_HAS_FLY_TWIST
    // he can close again after a kick-out: the panel stays for the whole salto
    v.valid = a.salto; v.out = a.out && !a.again; v.twisting = a.twisting; v.twist = a.twist; v.twistTo = a.twistTo; v.twistMost = a.twistMost;
    if (!a.name.empty()) v.landsAs = a.name;
#else
    v.valid = a.salto && (!a.out || a.falls);   // too late: the engine opens him itself, keep showing "fall"
#endif
#endif
    return v;
}

bool LiveRun::holdTwist() { static const bool on = std::getenv("TUMBLE_NO_HOLD_TWIST") == nullptr; return on; }   // engine 1545095: hold-to-twist on planned flights

void LiveRun::flash(const std::string& g) {
    lastGrade_ = g; lastGradeAt_ = sim_.time();
    tl_.flashes.emplace_back(sim_.time(), g);
}

void LiveRun::autoFillAfter(int cur) {
    if (!free_ || cur >= int(pass_.size()) || pass_[cur] == SkillId::Landing) return;
    if (int(pass_.size()) > cur + 1 || cur + 1 >= kMaxElements) return;
    if (!setup_ && cur + 1 >= skills() && !std::getenv("TUMBLE_NO_EIGHT")) return;   // eight skills done: he stands
    // (a salto that he goes on from takes off flatter than a last one. It goes
    // about 3.8 m for a double and 2.6 m for a single; a whip he can go on from
    // needs another 3 m)
    // (with a trampoline still to come he always goes on: he lands on it and takes off again)
    if (isSalto(pass_[cur]) && !(setup_ && pc_.trampolineAhead(sim_.state().com.x)) && sim_.state().com.x + (skillSomersaults(pass_[cur]) >= 2 ? 3.8 : 2.6) + 3.0 >= trackEnd_) return;
    // Mads (2026-12-23): whips run by themselves and build speed; no press
    // needed (TUMBLE_TIMED_WHIPS=1: the old rule, no press = a weak, late whip)
    static const bool timed = std::getenv("TUMBLE_TIMED_WHIPS") != nullptr;
    Params ov;
    ov["level"] = level();
    ov["whipHeight"] = whipHeight();
    ov["pass"] = passNo_;
    if (timed) { ov["punch"] = 0.2; ov["punchDir"] = 1.0; }
    else ov["punch"] = 1.0;
    if (pc_.setElement(cur + 1, SkillId::Whip, ov)) {
        pass_.push_back(SkillId::Whip);
        pressT_.resize(pass_.size(), -1.0); pressGrade_.resize(pass_.size());
        autoFill_.resize(pass_.size(), 0); autoFill_[cur + 1] = 1;
        pressGrade_[cur + 1] = timed ? "Missed" : "Auto";
    }
}

double LiveRun::twistDone() const { return std::fabs(pc_.twistAngle() - psiTo_) / (2 * kPi); }
void LiveRun::releaseTwist() {
    pc_.input(Input::TwistRelease);
    twistReleased_ = true;
    releaseTarget_ = pc_.twistTarget();
}

void LiveRun::crash(const Kinematics& before, double rising) {
    static const bool off = std::getenv("TUMBLE_NO_RAGDOLL") != nullptr;
    if (off || crash_ || !(pc_.falling() || pc_.crashed())) return;
    // His pose as it is drawn now, moving as he did just before he touched down.
    Kinematics k = pc_.shown();
    k.segVel = before.segVel;
    k.segOmega = before.segOmega;
    for (auto& o : k.origin) o.z += pc_.lift();   // (on a setup: where he is in the hall)
    for (auto& v : k.segVel) v.z += rising;
    crashAt_ = sim_.time();
    crashX_ = sim_.state().com.x;
    crash_ = std::make_unique<Ragdoll>(body_, k, setup_ ? Ragdoll::course(*setup_, setupX0_) : Ragdoll::hall(trackEnd_, air5_));
}

// On a setup: which piece he presses, how far and where. How many points touch it.
int LiveRun::pressed(Sample& s) const {
    if (!setup_) return 0;
    double deepest = 1e-4;
    int n = 0;
    for (const Vec3& c : s.cp) {
        const double in = setup_->zAt(c.x - setupX0_) - c.z;
        n += in > 0;
        if (in > deepest) { deepest = in; s.press = float(in); s.pressX = float(c.x); s.piece = setup_->at(c.x - setupX0_); }
    }
    return n;
}

void LiveRun::record() {
    if (crash_) {
        const auto v = crash_->view();
        Sample s;
        s.t = now();
        s.R = v.R; s.o = v.origin; s.com = v.com; s.vcom = v.vcom; s.cp = v.cp;
        s.cpForce.assign(v.force.begin(), v.force.end());
        s.skill = pc_.currentSkill();
        s.form = float(pc_.reports().empty() ? pc_.athlete.style : pc_.reports().back().style);
        shiftSample(s, 0, handX_);
        pressed(s);
        if (s.piece >= 0 && setup_->pieces[size_t(s.piece)].kind == PieceKind::Mat) s.sMat = s.press;
        tl_.s.push_back(std::move(s));
        nextRecord_ = now() + kRecordDt;
        return;
    }
    tl_.s.push_back(sampleFrom(sim_, pc_.currentSkill(), pc_.shown()));
    shiftSample(tl_.s.back(), 0, handX_);
    if (setup_) {   // the pieces are not all as high as the track
        auto& b = tl_.s.back();
        const double up = pc_.lift();
        b.com.z += up;
        b.sMat += float(pc_.matSunk());
        for (auto& o : b.o) o.z += up;
        for (auto& c : b.cp) c.z += up;
        const int n = pressed(b);
        // (on a trampoline and down from it he is played: what his weight comes to on the bed)
        if (pc_.fronting()) for (size_t j = 0; j < b.cp.size(); ++j)
            b.cpForce[j] = tookOff() || setup_->zAt(b.cp[j].x - setupX0_) < b.cp[j].z ? 0.f : float(5.5 * 9.81 * body_.totalMass() / n);
    }
    tl_.s.back().form = float(pc_.reports().empty() ? pc_.athlete.style : pc_.reports().back().style);
    if (const auto av = air(); av.valid) { auto& b = tl_.s.back(); b.airSom = float(av.som); b.airToBest = float(av.out ? 9.0 : av.toBest); b.airLands = av.falls ? -2 : av.lands; b.airCame = av.came; b.airName = av.landsAs;
        if (flyTwist() && (av.twisting || av.twist > 0.05)) { b.twist = float(av.twist); b.twistHeld = av.twisting; b.twistTarget = float(av.twisting ? av.twistTo : 0.0); } }
    if (flyTwist()) {
        // fly controls: the twist counter comes from the engine (above)
    } else if (everTwisted_ && tookOff() && playerElement(pc_.currentSkill())) {
        auto& b = tl_.s.back();
        b.twist = float(twistDone());
        b.twistHeld = twistHeld_ || deferRelease_;
        // live while held: what letting go now gives (Coach rounds an odd half above 1 up)
        double T = pc_.twistTarget();
        if (assist_ && !twistReleased_ && T > 1.0 && std::fabs(std::fmod(T, 1.0) - 0.5) < 0.1) T = std::ceil(T);
        b.twistTarget = float(T);
        // landing: the count shows the amount done (the measured turn lags the body by ~0.15 s)
        if (twistReleased_ && T > 0.25 && (!inFlight() || (predictedLead() < 0.08 && std::fabs(T - b.twist) < 0.6))) b.twist = float(T);
    } else if (!everTwisted_ && tookOff() && inFlight()) {
        // the twist picked at Space flies as planned: the counter shows it
        const int cur = pc_.currentSkill();
        const SkillId id = cur < int(pass_.size()) ? pass_[cur] : SkillId::Landing;
        double n = 0;
        switch (id) {
            case SkillId::HalfTwist: n = 0.5; break;
            case SkillId::FullTwist: case SkillId::FullInTuck: case SkillId::FullOutTuck:
            case SkillId::FullInLayout: case SkillId::FullOutLayout: n = 1; break;
            case SkillId::OneHalfTwist: n = 1.5; break;
            case SkillId::DoubleFull: case SkillId::FullFullLayout: case SkillId::FullFullTuck: n = 2; break;
            case SkillId::Miller: n = 3; break;
            default: break;
        }
        if (n > 0) {
            auto& b = tl_.s.back();
            b.twist = float(predictedLead() < 0.08 && n - twistDone() < 0.4 ? n : std::min(n, twistDone()));
            b.twistHeld = false;
            b.twistTarget = float(n);
        }
    }
    nextRecord_ = sim_.time() + kRecordDt;
}

void LiveRun::advance(double tEnd, std::vector<KeyEvent>& events, double maxCpu) {
    const auto c0 = std::chrono::steady_clock::now();
    size_t ei = 0;
    // run-up: recorded movement, already in the timeline
    if (clock_ < 0) {
        auto play = [&](double until) {
            while (ei < events.size() && events[ei].t <= until) apply(events[ei++]);
            clock_ = until;
        };
        const double leave = runUpLeaveTime() / pc_.runPace();
        if (!setup_ && !go_ && !extraSteps_ && clock_ < leave && tEnd >= leave) {
            play(leave);
            if (!go_) {   // nobody has asked for the round-off yet: two more steps
                const double longer = addRunSteps();
                clock_ -= longer;
                tEnd -= longer;
                for (size_t i = ei; i < events.size(); ++i) if (events[i].t < 0) events[i].t -= longer;
            }
        }
        play(std::min(tEnd, 0.0));
    }
    while (clock_ >= 0 && now() < tEnd && (crash_ ? !done() : !pc_.finished() || pc_.settling())) {
        while (ei < events.size() && events[ei].t <= now()) apply(events[ei++]);
        if (crash_) {
            crash_->step(kDt);
            if (!pc_.finished()) pc_.step(kDt);
            if (now() >= nextRecord_) record();
            if (std::chrono::duration<double>(std::chrono::steady_clock::now() - c0).count() > maxCpu) break;
            continue;
        }
        const bool wasFlight = inFlight();
        const Kinematics before = sim_.kinematics();
        const double lift = pc_.lift();
        const bool front = pc_.fronting();
        pc_.step(kDt);
        crash(before, front ? 0 : (pc_.lift() - lift) / kDt);
        const int cur = pc_.currentSkill();
        if (cur != curSeen_) {
            // New element (touchdown): its contact runs on the autopilot, and
            // the landing absorbs and balances automatically.
            // down facing forward out of a front salto: the engine has put a round-off in
            if (cur == 1 && frontFirst() && pc_.pass().size() > 1 && pc_.pass()[1] == SkillId::RoundOff) {
                pass_.insert(pass_.begin() + 1, SkillId::RoundOff);
                pressT_.resize(pass_.size() - 1, -1.0); pressT_.insert(pressT_.begin() + 1, -1.0);
                pressGrade_.resize(pass_.size() - 1); pressGrade_.insert(pressGrade_.begin() + 1, "Auto");
                autoFill_.resize(pass_.size() - 1, 0); autoFill_.insert(autoFill_.begin() + 1, 0);
            }
            if (curSeen_ < int(pass_.size())) {
                tuckedEl_.resize(pass_.size()); pikedEl_.resize(pass_.size());
                tuckedEl_[curSeen_] = everTucked_; pikedEl_[curSeen_] = pikeHeld_ && everTucked_;
            }
            curSeen_ = cur;
            touchT_.resize(std::max<size_t>(touchT_.size(), cur + 1), -1.0);
            touchT_[cur] = sim_.time();
            wasTookOff_ = false;
            opened_ = everTucked_ = everTwisted_ = twistReleased_ = deferRelease_ = false;
            pc_.autopilot = true;
            if (pc_.forcedHandspring(cur) && !carrying_) flash("Over-rotated: handspring");
            // A whip, handspring or round-off can't be landed: with nothing
            // chosen after it yet, a weak whip is set now ("Missed"). A press
            // replaces it; a late or missing press keeps it, so the pass goes
            // on (the end mat stops it).
            autoFillAfter(cur);
        }
#ifdef TUMBLE_HAS_FLY_TWIST
        // a forced handspring is taken back when he closes again: follow the engine through the flight
        if (flyTwist() && cur + 1 < int(pass_.size()) && cur + 1 < int(pc_.pass().size()) && !sim_.inContact()) {
            const SkillId e = pc_.pass()[cur + 1], g = pass_[cur + 1];
            if ((e == SkillId::Whip || e == SkillId::BackHandspring) && (g == SkillId::Whip || g == SkillId::BackHandspring)) pass_[cur + 1] = e;
        }
        // closed again after an over-rotated kick-out: a skill carried to the next landing comes at this one
        if (flyTwist() && carrying_ && inFlight() && !pc_.forcedHandspring(cur + 1)) { carrying_ = false; chooseNext(carry_); }
#endif
        if (!wasTookOff_ && tookOff()) {
            wasTookOff_ = true;
            // (over-rotated: the whip filled in after it has become a handspring)
            if (cur + 1 < int(pass_.size()) && pc_.forcedHandspring(cur + 1) && pass_[cur + 1] == SkillId::Whip) pass_[cur + 1] = SkillId::BackHandspring;
            // a skill pressed too late for this contact: take it at the next one
            // (a fair punch: the player meant it, just a beat late)
            if (carrying_) {
                carrying_ = false;
                if (int(pass_.size()) <= cur + 1 || autoFill_.size() <= size_t(cur + 1) || autoFill_[cur + 1]) {
                    carried_ = true;
                    if (!chooseNext(carry_) && landsOnMat()) flash("No room for " + displayName(carry_) + ": the mat");
                    carried_ = false;
                }
            }
            // Elite: the player times the opening of their saltos.
            if (!assist_ && playerElement(cur)) pc_.autopilot = false;
        }
        if (!wasFlight && inFlight()) {
            // Shapes held through takeoff start as the feet leave the floor.
            if (tuckHeld_ && !opened_) { if (pikeHeld_) sim_.motor().moveTo(pikePose(), sim_.time(), 0.15); else pc_.input(Input::Tuck); everTucked_ = true; }
            psiTo_ = pc_.twistAngle();
            if (holdTwist() && !flyTwist() && twistHeld_ && !opened_ && !everTwisted_) { pc_.input(Input::TwistHold); everTwisted_ = true; }
            // Shift let go before the feet left: the twist still starts, and is released at once (a half)
            if (everTwisted_ && !twistHeld_ && !twistReleased_ && !flyTwist()) releaseTwist();
        }
        // A twist ending on an odd half turn (1/2, 1 1/2) lands facing
        // forward: no backward element can follow, so that landing ends the
        // pass. Decided once the amount is fixed (release, or the engine's own
        // release ~0.2 s before the landing).
        // test driver (--seq): a Perfect press just before each touchdown (the
        // element out of the round-off is the first of --seq, set at the start)
        if (free_ && autoSeqAt_ < autoSeq_.size() && tookOff() && !sim_.inContact() && cur >= 1 && predictedLead() > 1e-3 && predictedLead() < 0.06 &&
            autoSeqFor_ != cur) {
            autoSeqFor_ = cur;
            chooseNext(autoSeq_[autoSeqAt_++]);
        }
        // After a salto the filled-in whip is only for going on (Mads: only the
        // mat ends a pass): with less than about two whips of track left he
        // comes in to stand, so a big finish just short of the mat still ends there.
        // Up to the sixth skill (cur 5) he whips on while one more whip fits
        // (2.5 m, feet 0.55 m ahead): the eighth then takes off right after it.
        if (free_ && cur < int(pass_.size()) && isSalto(pass_[cur]) && tookOff() && !sim_.inContact() && cur + 1 < int(autoFill_.size()) && autoFill_[cur + 1] && !landsOnBed() &&
            !(setup_ && pc_.trampolineAhead(sim_.state().com.x + sim_.state().vcom.x * predictedLead())) &&
            sim_.state().com.x + sim_.state().vcom.x * predictedLead() + (cur < 6 ? 3.05 : 1.05 * sim_.state().vcom.x + 0.3) >= trackEnd_ && pc_.setElement(cur + 1, SkillId::Landing)) {
            pass_.resize(cur + 1); pass_.push_back(SkillId::Landing);
            pressT_.resize(pass_.size(), -1.0); pressGrade_.resize(pass_.size()); autoFill_.resize(pass_.size());
            autoFill_[cur + 1] = 0; pressGrade_[cur + 1].clear();
        }
        // Down on a trampoline he goes up into a salto: the whip filled in becomes one.
        if (landsOnBed() && cur >= 1 && cur + 1 < int(pass_.size()) && cur + 1 < int(autoFill_.size()) && autoFill_[cur + 1] && pass_[cur + 1] == SkillId::Whip) {
            Params ov;
            ov["level"] = level(); ov["pass"] = passNo_; ov["punch"] = 0.6;
            if (pc_.setElement(cur + 1, SkillId::Salto, ov)) { pass_[cur + 1] = SkillId::Salto; pressGrade_[cur + 1] = "Auto"; }
        }
        // The end mat ends the pass: an element whose landing reaches the mat
        // is the last one, whatever was chosen after it.
        if (free_ && landsOnMat() && int(pass_.size()) > cur + 1 && pass_[cur + 1] != SkillId::Landing &&
            pc_.setElement(cur + 1, SkillId::Landing)) {
            // a skill chosen for the mat landing can't be done there: say so
            if (pass_[cur + 1] != SkillId::Whip && pass_[cur + 1] != SkillId::BackHandspring && cur + 1 < int(autoFill_.size()) && !autoFill_[cur + 1])
                flash("No room for " + displayName(pass_[cur + 1]) + ": the mat");
            pass_.resize(cur + 1); pass_.push_back(SkillId::Landing);
            pressT_.resize(pass_.size(), -1.0); pressGrade_.resize(pass_.size());
        }
        if (deferRelease_ && inFlight()) {
            const double T = pc_.twistTarget();
            const bool odd = std::fabs(std::fmod(T, 1.0) - 0.5) < 0.1;
            if (!odd || predictedLead() < 0.25) { deferRelease_ = false; releaseTwist(); }
        }
        static const bool noEnd = std::getenv("TUMBLE_NO_TWIST_END") != nullptr;
        if (!noEnd && free_ && everTwisted_ && inFlight() && (twistReleased_ || predictedLead() < 0.2)) {
            const double tgt = pc_.twistTarget();
            const bool odd = tgt > 0.25 && std::fabs(std::fmod(tgt, 1.0) - 0.5) < 0.1;
            const int nx = cur + 1;
            if (odd && int(pass_.size()) > nx && pass_[nx] != SkillId::Landing && pc_.setElement(nx, SkillId::Landing)) {
                pass_.resize(nx); pass_.push_back(SkillId::Landing); pressT_.resize(pass_.size(), -1.0); pressGrade_.resize(pass_.size());
            }
        }
        if (sim_.time() >= nextRecord_) record();
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - c0).count() > maxCpu) break;
    }
    if (clock_ >= 0) clock_ = now();
    // Events not yet reached stay queued.
    events.erase(events.begin(), events.begin() + ei);
    if (pc_.finished() && (tl_.s.empty() || tl_.s.back().t < now())) record();
}

std::string LiveRun::phaseLabel() const {
    if (pc_.finished()) return pc_.crashed() ? "Fall" : "Landed";
    if (clock_ < 0) return "Run-up";
    const int cur = pc_.currentSkill();
    if (cur >= int(pass_.size())) return "Landing";
    if (!playerElement(cur)) return classify(SkillReport{pass_[cur]}, false, false);
    if (!tookOff()) return "Takeoff";
    return "Flight";
}

PassOutcome LiveRun::outcome() const {
    PassOutcome o;
    o.finished = pc_.finished();
    o.crashed = pc_.crashed();
    o.skills = skills();
    o.reason = pc_.crashReason();
#ifdef TUMBLE_HAS_AIM
    if (std::getenv("TUMBLE_AIM_LOG")) {
        std::fprintf(stderr, "aim miss %.2f mat %.2f xStart:", pc_.aimMiss(), trackEnd_);
        for (const auto& r : pc_.reports()) std::fprintf(stderr, " %.2f", r.xStart);
        std::fprintf(stderr, "\n");
    }
#endif
    if (free_ && o.crashed && !pass_.empty()) {
        // a whip or handspring that reaches the end mat can't be landed
        int last = -1;
        for (int i = int(pass_.size()) - 1; i >= 0; --i) if (pass_[i] != SkillId::Landing) { last = i; break; }
        if (last >= 0 && (pass_[last] == SkillId::Whip || pass_[last] == SkillId::BackHandspring) && sim_.state().com.x >= trackEnd_ - 0.5)
            o.reason = "ran out of track: finish with a salto before the mat";
    }
    const auto& reps = pc_.reports();
    for (size_t i = 0; i < reps.size(); ++i) {
        const auto& r = reps[i];
        if (r.id == SkillId::Landing) { o.stuck = r.stuck; o.step = r.step; o.hands = r.hands; continue; }
        ElementResult e;
        e.technique = skillName(r.id);
        const bool player = playerElement(int(i));
        const bool cur = int(i) == curSeen_;
        const bool tk = cur ? everTucked_ : (i < tuckedEl_.size() && tuckedEl_[i]);
        const bool pk = cur ? (pikeHeld_ && everTucked_) : (i < pikedEl_.size() && pikedEl_[i]);
        e.name = classify(r, player ? (isTuckSkill(r.id) || tk) && !pk : isTuckSkill(r.id), (player && pk) || r.id == SkillId::BackPike);
        // big skills are played from their clips: named by the element unless clearly short
        if (int(r.id) > int(SkillId::Landing) && r.somersault > 0.8 * skillSomersaults(r.id)) e.name = displayName(r.id);
#ifdef TUMBLE_HAS_FLY
        if (r.shape == tumble::Shape::Pike && r.id == SkillId::DoubleBackTuck && r.somersault > 1.6) e.name = "Double back pike";
#endif
#ifdef TUMBLE_HAS_FLY_TWIST
        if (r.free && r.tTakeoff > 0) e.name = saltoName(r);   // names with no SkillId: triple full, Killer, ...
#endif
        e.somersault = r.somersault; e.twist = r.twist; e.peakCom = r.peakCom; e.flight = r.flightTime;
        e.vz = r.vTakeoff.z; e.landedOnFeet = r.landedOnFeet; e.tTakeoff = r.tTakeoff;
        e.vx = r.vTakeoff.x / r.pace;
        judgeFields(r, e);
        // a salto that came down short (a fall before its touchdown was counted):
        // named by what was tried, with the time it was in the air
        if (r.tTakeoff > 0 && r.flightTime <= 0 && isSaltoId(r.id) && !tl_.s.empty()) {
            e.name = displayName(r.id) + " - short";
            // rotation done until the body comes down (hip below 0.6 m), from the trunk's tilt
            double prev = 0, rot = 0, tEnd = r.tTakeoff; bool first = true;
            for (const auto& q : tl_.s) {
                if (q.t < r.tTakeoff) continue;
                const Vec3 up{q.R[0](0, 2), q.R[0](1, 2), q.R[0](2, 2)};   // pelvis long axis (world)
                const double a = std::atan2(up.x, up.z);
                if (!first) { double d = a - prev; while (d > kPi) d -= 2 * kPi; while (d < -kPi) d += 2 * kPi; rot += d; }
                prev = a; first = false; tEnd = q.t;
                if (q.t > r.tTakeoff + 0.2 && q.com.z < 0.6) break;
            }
            e.somersault = std::fabs(rot) / (2 * kPi);
            e.flight = tEnd - r.tTakeoff;
        }
        if (r.tTakeoff > 0 && r.flightTime > 0 && tl_.s.size() > 1 && tl_.t1() >= r.tTakeoff + r.flightTime)
            e.distance = tl_.at(r.tTakeoff + r.flightTime).com.x - tl_.at(r.tTakeoff).com.x;
        if (free_ && i < autoFill_.size() && autoFill_[i]) e.timing = i < pressGrade_.size() && !pressGrade_[i].empty() ? pressGrade_[i] : "Missed";
        else if (free_ && i >= 2 && i < pressT_.size() && pressT_[i] >= 0 && i - 1 < touchT_.size() && touchT_[i - 1] >= 0) {
            const double td = touchT_[i - 1], to = reps[i - 1].tTakeoff;
            e.lead = td - pressT_[i];
            // the grade the punch was sent with (so the result matches the jump)
            e.timing = i < pressGrade_.size() && !pressGrade_[i].empty() ? pressGrade_[i] : timingGrade(pressT_[i], td, to);
            o.timingScore += e.timing == std::string("Perfect") ? 2 : e.timing == std::string("Good") ? 1 : 0;
        }
        o.elements.push_back(e);
    }
    // a salto that fell: say which way it missed
    if (o.crashed && !o.elements.empty()) {
        auto& e = o.elements.back();
        const bool salto = e.name != "Whip" && e.name != "Back handspring" && e.name != "Round-off";
        // a big skill that fell is named by what was tried (not "Double with a full")
        SkillId lastId = SkillId::Landing;
        for (auto it = reps.rbegin(); it != reps.rend(); ++it) if (it->id != SkillId::Landing) { lastId = it->id; break; }
        if (salto && int(lastId) > int(SkillId::Landing) && (o.reason == "over-rotated" || o.reason == "came down short")) e.name = displayName(lastId);
        if (salto && o.reason == "over-rotated" && e.name.find("over-rotated") == std::string::npos) e.name += " - over-rotated";
        else if (salto && o.reason == "came down short" && e.name.find("short") == std::string::npos) e.name += " - short";
    }
    if (free_ && o.finished) {
        if (!tl_.s.empty() && (crash_ ? crashX_ + handX_ : tl_.s.back().com.x) < trackEnd()) o.note += std::string(o.note.empty() ? "" : ", ") + "landed on the track, not the mat";
    }
    return o;
}

// ---------------------------------------------------------------- DemoRun
DemoRun::DemoRun(std::vector<SkillId> pass, bool adaptive, std::shared_ptr<const PassResult> cached) {
    label = passLabel(pass);
    if (cached) {
        tl_ = cached->timeline;
        out_ = cached->outcome;
        ready_ = true;
        return;
    }
    th_ = std::thread([this, pass, adaptive] {
        PassResult r = simulatePass(pass, adaptive, &stop_, &progress_);
        tl_ = std::move(r.timeline);
        out_ = r.outcome;
        ready_ = true;
    });
}
DemoRun::~DemoRun() { stop_ = true; if (th_.joinable()) th_.join(); }
