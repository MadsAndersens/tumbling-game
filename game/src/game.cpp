#include "game.hpp"
#include "leadin.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
    if (a.cp.size() == b.cp.size())
        for (size_t j = 0; j < r.cp.size(); ++j) {
            r.cp[j] = a.cp[j] + (b.cp[j] - a.cp[j]) * u;
            r.cpForce[j] = float(a.cpForce[j] + (b.cpForce[j] - a.cpForce[j]) * u);
        }
    return r;
}

Sample sampleFrom(const Simulator& sim, int skill) {
    const Kinematics k = sim.kinematics();
    Sample s;
    s.t = sim.time();
    s.R = k.R;
    s.o = k.origin;
    s.com = sim.state().com;
    s.vcom = sim.state().vcom;
    s.cp = k.cp;
    s.cpForce.resize(k.cp.size());
    const auto& cs = sim.contacts();
    for (size_t j = 0; j < k.cp.size() && j < cs.size(); ++j) s.cpForce[j] = cs[j].active ? float(cs[j].force.z) : 0.f;
    s.skill = skill;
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

SkillId chooseTakeoff(bool up, bool down, bool left, bool shift, bool ctrl) {
    // INTERIM mapping (differs from the controls doc, see README): the engine's
    // layout takeoff rotates too much to tuck out of it, so the shape is
    // chosen at Space too. Ctrl doubles the rotation or twist.
    if (up) return SkillId::BackHandspring;
    if (down) return SkillId::Whip;
    if (left) return ctrl ? SkillId::DoubleBackTuck : SkillId::BackTuck;
    if (shift) return ctrl ? SkillId::DoubleFull : SkillId::FullTwist;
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
        if (halfTw >= 4) name = std::string("Double full");
        else if (halfTw >= 2) name = std::string("Full twist");
        else if (halfTw == 1) name = std::string("Half twist");
        else name = std::string("Back ") + shape;
    } else if (nS == 2) {
        if (halfTw >= 2) name = std::string("Double back with twist");
        else name = std::string("Double back ") + shape;
    } else name = "Triple back";
    if (halfTw >= 2 && (tucked || piked) && nS == 1) name = std::string("Full-twisting ") + shape;
    return name;
}

// ---------------------------------------------------------------- LiveRun
namespace {
// The player can tuck or twist out of any salto takeoff, but the engine keeps
// shape timings per skill: lend the takeoff skill the flight parameters it
// lacks from the back tuck / full twist techniques (INTERIM until the engine
// separates takeoff technique from flight shape).
std::vector<Params> flightParams(SkillId takeoff) {
    Params p = defaultParams(takeoff);
    Params extra;
    for (SkillId donor : {SkillId::BackTuck, SkillId::FullTwist, SkillId::BackLayout})
        for (auto& kv : defaultParams(donor))
            if (!p.count(kv.first) && !extra.count(kv.first)) extra[kv.first] = kv.second;
    return {extra};
}
}  // namespace

LiveRun::LiveRun(SkillId takeoff, bool assist)
    : sim_(body_), pc_(sim_, {takeoff}, flightParams(takeoff)), takeoff_(takeoff), assist_(assist) {
    pc_.adaptive = false;   // INTERIM: look-ahead costs 1-3 s of CPU, not real-time yet
    // Whip and handspring have no flight keys yet (snap is automatic): leave the
    // autopilot on. Saltos: the player flies them; the autopilot takes over
    // the landing once the player opens (or on touchdown).
    pc_.autopilot = assist || (takeoff == SkillId::Whip || takeoff == SkillId::BackHandspring);
    pc_.reset(defaultParams(takeoff).at("startSpeed"));
    record();
    {
        // Where will the takeoff contact be? Run the contact phase on a copy (no
        // player input acts before the feet leave the floor), so the landing
        // mat can be placed right behind the takeoff point.
        Simulator s2(body_);
        PassController p2(s2, {takeoff});
        p2.adaptive = false;
        p2.autopilot = pc_.autopilot;
        p2.reset(defaultParams(takeoff).at("startSpeed"));
        Timeline t2;
        while (s2.time() < 0.6 && !p2.finished()) {
            p2.step(kDt);
            if (t2.s.empty() || s2.time() - t2.s.back().t >= kRecordDt) t2.s.push_back(sampleFrom(s2, 0));
            if (!p2.reports().empty() && p2.reports()[0].tTakeoff > 0) break;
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

bool LiveRun::inFlight() const { return tookOff_ && !sim_.inContact(); }

void LiveRun::apply(const KeyEvent& e) {
    auto& m = sim_.motor();
    const double t = sim_.time();
    switch (e.key) {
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
                    if (!everTwisted_ || takeoff_ != SkillId::DoubleFull) pc_.autopilot = true;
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
                    pc_.input(Input::Open); opened_ = true;
                    pc_.autopilot = true;
                }
            } else downDownAt_ = -1;
            break;
        case Key::Shift:
            if (e.down) {
                twistHeld_ = true;
                if (inFlight() && !opened_) { pc_.input(Input::Twist); everTwisted_ = true; }
            } else {
                const bool was = twistHeld_;
                twistHeld_ = false;
                if (was && everTwisted_ && inFlight()) {
                    // INTERIM unwrap (engine has no Input::Unwrap yet): same arm
                    // action as the autopilot's unwrap - arms out sideways, elbows straight.
                    for (int s : {ShoulderL, ShoulderR}) { m.moveDof(s, 1, 1.4, t, 0.12); m.moveDof(s, 2, 0.0, t, 0.12); }
                    for (int el : {ElbowL, ElbowR}) m.moveDof(el, 0, 0.0, t, 0.12);
                    m.moveDof(Lumbar, 1, 0.0, t, 0.12);
                }
            }
            break;
        default: break;
    }
}

void LiveRun::record() {
    tl_.s.push_back(sampleFrom(sim_, pc_.currentSkill()));
    nextRecord_ = sim_.time() + kRecordDt;
}

void LiveRun::advance(double tEnd, std::vector<KeyEvent>& events, double maxCpu) {
    const auto c0 = std::chrono::steady_clock::now();
    size_t ei = 0;
    while (sim_.time() < tEnd && !pc_.finished()) {
        while (ei < events.size() && events[ei].t <= sim_.time()) apply(events[ei++]);
        const bool wasFlight = inFlight();
        pc_.step(kDt);
        if (!tookOff_ && !pc_.reports().empty() && pc_.reports()[0].tTakeoff > 0) tookOff_ = true;
        if (!wasFlight && inFlight()) {
            // Shapes held through takeoff start as the feet leave the floor.
            if (tuckHeld_ && !opened_) { if (pikeHeld_) sim_.motor().moveTo(pikePose(), sim_.time(), 0.15); else pc_.input(Input::Tuck); everTucked_ = true; }
            if (twistHeld_ && !opened_) { pc_.input(Input::Twist); everTwisted_ = true; }
        }
        if (pc_.currentSkill() >= 1) pc_.autopilot = true;   // landing: absorb and balance automatically
        if (sim_.time() >= nextRecord_) record();
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - c0).count() > maxCpu) break;
    }
    // Events not yet reached stay queued.
    events.erase(events.begin(), events.begin() + ei);
    if (pc_.finished() && (tl_.s.empty() || tl_.s.back().t < sim_.time())) record();
}

std::string LiveRun::phaseLabel() const {
    if (pc_.finished()) return pc_.crashed() ? "Fall" : "Landed";
    if (!tookOff_) return "Takeoff";
    if (pc_.currentSkill() >= 1) return "Landing";
    return "Flight";
}

PassOutcome LiveRun::outcome() const {
    PassOutcome o;
    o.finished = pc_.finished();
    o.crashed = pc_.crashed();
    o.reason = pc_.crashReason();
    for (const auto& r : pc_.reports()) {
        if (r.id == SkillId::Landing) { o.stuck = r.stuck; continue; }
        ElementResult e;
        e.technique = skillName(r.id);
        e.name = classify(r, everTucked_ && !pikeHeld_, false);
        e.somersault = r.somersault; e.twist = r.twist; e.peakCom = r.peakCom; e.flight = r.flightTime;
        e.vz = r.vTakeoff.z; e.landedOnFeet = r.landedOnFeet;
        o.elements.push_back(e);
    }
    return o;
}

// ---------------------------------------------------------------- DemoRun
DemoRun::DemoRun(std::vector<SkillId> pass, bool adaptive) {
    static const char* names[] = {"Round-off", "Back handspring", "Whip", "Back tuck", "Back layout", "Full twist", "Double full", "Double back tuck", "Landing"};
    for (size_t i = 0; i < pass.size(); ++i) label += (i ? " - " : "") + std::string(names[int(pass[i])]);
    th_ = std::thread([this, pass, adaptive] {
        Body body;
        Simulator sim(body);
        PassController pc(sim, pass);
        pc.adaptive = adaptive;
        pc.reset(pass[0] == SkillId::RoundOff ? 5.0 : defaultParams(pass[0]).at("startSpeed"));
        Timeline tl;
        // A pass starts at the round-off hand contact: animate the run-up first.
        if (pass[0] == SkillId::RoundOff) tl.s = makeRunUp(runUpStartFrom(sim));
        double next = 0;
        while (!pc.finished() && sim.time() < 12.0) {
            if (sim.time() >= next) { tl.s.push_back(sampleFrom(sim, pc.currentSkill())); next = sim.time() + kRecordDt; }
            pc.step(kDt);
            progress_ = sim.time();
        }
        tl.s.push_back(sampleFrom(sim, pc.currentSkill()));
        PassOutcome o;
        o.finished = true; o.crashed = pc.crashed(); o.reason = pc.crashReason();
        for (const auto& r : pc.reports()) {
            if (r.id == SkillId::Landing) { o.stuck = r.stuck; continue; }
            const bool tuck = r.id == SkillId::BackTuck || r.id == SkillId::DoubleBackTuck;
            ElementResult e;
            e.technique = skillName(r.id);
            e.name = classify(r, tuck, false);
            e.somersault = r.somersault; e.twist = r.twist; e.peakCom = r.peakCom; e.flight = r.flightTime;
            e.vz = r.vTakeoff.z; e.landedOnFeet = r.landedOnFeet;
            o.elements.push_back(e);
        }
        judgeFinalPosture(tl, o);
        tl_ = std::move(tl);
        out_ = o;
        ready_ = true;
    });
}
DemoRun::~DemoRun() { if (th_.joinable()) th_.join(); }
