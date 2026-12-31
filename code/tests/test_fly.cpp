// Saltos that are decided in the air (SkillId::Salto): nothing but the takeoff
// is picked, the shape held in the air makes him turn faster, letting go is the
// kick-out, and Shift twists. Checks that how long it is held decides how many somersaults it
// becomes, that his speed decides how many he has time for, that nothing
// corrects a kick-out that came too early or too late (a high whip, a forced
// handspring, a step or a fall), and what that costs him in speed. Then whole
// sequences of keys: twists in a single and in doubles, up to four of them, and
// changes of the shape on the way. And how he takes off: the speed from the
// whips and the moment of the press decide how high and how far he goes.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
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
    std::string keys;                  // or everything by keys, see keys()
    double beat = -0.03;               // when Space was pressed, s from the touchdown (0.03 s before it is best)
    double level = 2;                  // easy 0, medium 1, hard 2
    double reach = 0;                  // a whip that is to go so far (m)
    double high = 0;                   // a personal style of whips: so many times the usual speed up
    double aim[2] = {};                // the first one: the last salto is to take off between these two (m along the track)
};
static const El W{SkillId::Whip}, END{SkillId::Landing};
static El salto(Shape s, int som, double off = 0, double press = -1) { return {SkillId::Salto, s, som, off, press, -1}; }
static El held(Shape s, double letGo, double press = -1) { return {SkillId::Salto, s, 0, 0, press, letGo}; }
static El twist(El e, double from, double to) { e.shift = from; e.shiftUp = to; return e; }
// The keys as the player holds them, s after the takeoff: "up 0-0.55, shift 0-9".
// From 0 on: down since before it. Left and down together are the pike.
static El keys(const std::string& k) { El e{SkillId::Salto}; e.keys = k; return e; }
struct Key { std::string name; double from, to; };
static std::vector<Key> keysOf(const std::string& s) {
    std::vector<Key> out;
    std::stringstream all(s);
    for (std::string one; std::getline(all, one, ',');) {
        Key k; char dash;
        std::stringstream(one) >> k.name >> k.from >> dash >> k.to;
        out.push_back(k);
    }
    return out;
}
static El beat(El e, double at) { e.beat = at; return e; }
static std::vector<El> level(std::vector<El> p, double l) { for (El& e : p) e.level = l; return p; }
static std::vector<El> pass(int whips, std::initializer_list<El> rest) {
    std::vector<El> p(whips, W);
    p.insert(p.end(), rest);
    return p;
}

// His feet as they are drawn (PassController::shown()), looked at every 5 ms.
struct Feet {
    double point = -99;   // the least pointed they are in the air, from 0.05 s after the takeoff to 0.03 s before he is down (deg, toes up +)
    double hang = -99;    // slope of the sole just before the toes touch (deg, toes up +): the least steep one
    double late = 0;      // how far they still are from where the simulator has them 0.07 s after that (deg)
    double bent = -99;    // the furthest an ankle is bent (deg, toes up +) ...
    double fast = 0;      // ... and the fastest it moves (deg/s)
    int landings = 0;
    bool same = true;     // everything else, and all of the round-off, is drawn where the simulator has it
    double was[2] = {}, sole = 0, last = -1, down = 99;
    std::vector<double> flight;   // the less pointed foot, look by look
    bool air = false, falling = false;   // (falling: he is down, but short, on his hands, and his toes are still on their way)
    void look(const PassController& pc, const Simulator& sim) {
        const auto k = pc.shown(), as = sim.kinematics();
        const double t = sim.state().t;
        const bool roundOff = pc.currentSkill() == 0, up = !pc.onFeet() && !roundOff;
        if (air && !up) {
            ++landings; down = t; falling = true;
            for (size_t i = 10; i + 6 < flight.size(); ++i) point = std::max(point, flight[i]);
        }
        double toes = 9;
        for (size_t i = 0; i < k.cp.size(); ++i) if (sim.body().contacts()[i].seg == FootL) toes = std::min(toes, k.cp[i].z);
        if (falling && toes < 0.05) { hang = std::max(hang, sole); falling = false; }
        if (!air) flight.clear();
        auto ankle = [](const Kinematics& q, int f) {
            const Vec3 toes = q.R[f ? ShankR : ShankL].transpose() * q.R[f ? FootR : FootL].col(0);
            return 57.2958 * std::atan2(toes.z, toes.x);
        };
        for (int f : {0, 1}) {
            const double a = ankle(k, f), b = ankle(as, f);
            bent = std::max(bent, a);
            if (last >= 0) fast = std::max(fast, std::fabs(a - was[f]) / (t - last));
            if (!up && t > down + 0.07 && b < 28) late = std::max(late, std::fabs(a - b));
            was[f] = a;
        }
        if (up) flight.push_back(std::max(was[0], was[1]));
        for (int i = 0; i < kNumSeg; ++i)
            same &= norm(k.origin[i] - as.origin[i]) == 0 && (((i == FootL || i == FootR) && !roundOff) || norm(k.R[i].col(0) - as.R[i].col(0)) + norm(k.R[i].col(2) - as.R[i].col(2)) < 1e-12);
        sole = 57.2958 * std::asin(std::clamp(k.R[FootL].col(0).z, -1.0, 1.0));
        air = up; last = t;
    }
    void add(const Feet& f) {
        point = std::max(point, f.point); hang = std::max(hang, f.hang); late = std::max(late, f.late); bent = std::max(bent, f.bent); fast = std::max(fast, f.fast);
        landings += f.landings; same &= f.same;
    }
};

struct Flown {
    std::vector<SkillReport> r;   // [0] is the round-off
    bool finished = false, crashed = false;
    std::string why;
    double joint = 0;     // fastest joint in a salto, from the takeoff to the touchdown, over 5 ms (deg/s)
    std::string where;    // ... which and when
    double jump = 0;      // largest change of how far the body turns in 0.4 ms, from one such step to the next, in the air (deg)
    double jumpAt = 0;    // ... s after the takeoff
    double spin = 0;      // the fastest he turned over in the air (somersaults/s)
    double back = 0;      // the furthest he turned back again in the last salto (somersaults)
    double slowest = 0;   // longest time a key took to be worked out (ms)
    double miss = 0;      // how far off the place he was to take off from he said he would be (m)
    double knees = 9;     // the lowest his knees come above the mat in the last landing (m)
    std::vector<double> twist;   // how far he has twisted in the last salto, every 5 ms from its takeoff on (turns)
    std::vector<double> knee;    // ... and how far his left knee is bent there (deg)
    std::vector<double> over;    // ... and how fast his whole body turns over (deg/s)
    PassController::Air said;   // what the screen could say just before the last key was let go
    Feet feet;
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

// How the body turns from one step to the next: what would show as a jerk is a
// change of that from one step to the next, however fast he turns.
struct Turning {
    Quat last; Vec3 was; int seen = 0;
    double look(const Quat& q, bool air) {   // the change (deg)
        const Quat d = (q * Quat{last.w, -last.x, -last.y, -last.z}).normalized();
        const Vec3 step = Vec3{d.x, d.y, d.z} * (2 * 57.2958 * (d.w < 0 ? -1.0 : 1.0));
        const double change = air && seen > 1 ? norm(step - was) : 0.0;
        last = q; was = step; seen = air ? seen + 1 : 0;
        return change;
    }
};

static Flown fly(const std::vector<El>& p) {
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    if (p[0].aim[1] > 0) pc.aimAt((int)p.size() - 1, p[0].aim[0], p[0].aim[1]);
    Params good; good["punch"] = 1.0;
    Flown f;
    std::vector<char> on(p.size() + 2), off(p.size() + 2), shift(p.size() + 2);
    int planned = 0;
    Joints joints; Turning turning;
    auto hold = [&](Shape s) {
        const auto t0 = std::chrono::steady_clock::now();
        pc.hold(s);
        f.slowest = std::max(f.slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    };
    std::vector<std::vector<Key>> keyed;
    for (const El& e : p) keyed.push_back(keysOf(e.keys));
    Shape shape = Shape::Open;
    bool twists = false;
    double round = 0;
    while (!pc.finished() && sim.state().t < 25) {
        const int cur = pc.currentSkill();
        if (planned <= cur && planned < (int)p.size()) {
            const El& e = p[planned++];
            Params p = good;
            if (e.id == SkillId::Salto) p["beat"] = e.beat;
            if (e.level < 2) p["level"] = e.level;
            if (e.reach > 0) p["reach"] = e.reach;
            if (e.high > 0) p["whipHeight"] = e.high;
            pc.setElement(planned, e.id, e.id == SkillId::Landing ? Params{} : p);
        }
        const auto& r = pc.reports();
        const bool air = cur >= 1 && cur <= (int)p.size() && p[cur - 1].id == SkillId::Salto && (int)r.size() > cur && r[cur].tTakeoff > 0;
        {   // the keys
            bool down[4] = {};   // up, left, down, shift
            if (cur >= 1 && cur <= (int)p.size())
                for (const Key& k : keyed[cur - 1]) {
                    const double t = air ? sim.state().t - r[cur].tTakeoff : 0.0;
                    if (t >= k.from && t < k.to) down[k.name == "up" ? 0 : k.name == "left" ? 1 : k.name == "down" ? 2 : 3] = true;
                }
            const Shape now = down[1] ? (down[2] ? Shape::Pike : Shape::Tuck) : down[0] ? Shape::Tight : Shape::Open;
            const bool last = now == Shape::Open && !down[3] && (shape != Shape::Open || twists);
            if (last && air) f.said = pc.air();
            if (now != shape) { shape = now; hold(now); }
            if (down[3] != twists) { twists = down[3]; pc.input(twists ? Input::TwistHold : Input::TwistRelease); }
        }
        if (cur >= 1 && cur <= (int)p.size() && p[cur - 1].id == SkillId::Salto && keyed[cur - 1].empty()) {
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
        if (const double step = turning.look(sim.xstate().q, air); step > f.jump) { f.jump = step; f.jumpAt = t - pc.reports()[cur].tTakeoff; }
        if (t - joints.t >= 0.005) {
            joints.look(sim);
            f.feet.look(pc, sim);
            if (air) f.spin = std::max(f.spin, pc.air().spin);
            if (cur == (int)p.size() - 1 && air) {
                if (const auto a = pc.air(); a.salto) { round = std::max(round, a.som); f.back = std::max(f.back, round - a.som); }
                f.twist.push_back(pc.twistAngle() / (2 * kPi));
                const auto k = sim.kinematics();
                f.knee.push_back(std::acos(std::clamp(dot(k.R[ThighL].col(2), k.R[ShankL].col(2)), -1.0, 1.0)) * 180 / kPi);
                f.over.push_back(sim.state().L.y / k.inertia.m[1][1] * 180 / kPi);
            }
            if (p.back().id == SkillId::Landing && cur == (int)p.size()) for (int s : {KneeL, KneeR}) f.knees = std::min(f.knees, sim.kinematics().origin[s].z);
            if (air && joints.most > f.joint) { f.joint = joints.most; f.where = std::string(segName(joints.which)) + " " + std::to_string(t - pc.reports()[cur].tTakeoff).substr(0, 5) + " s after the takeoff"; }
        }
        // (everything let go again for the next one, once he is down)
        if (cur >= 2 && cur <= (int)p.size() + 1 && shift[cur - 1] == 1) { pc.input(Input::TwistRelease); shift[cur - 1] = 2; }
        if (cur >= 1 && cur <= (int)p.size() && on[cur] && !off[cur] && !air && (int)r.size() > cur + 1) { hold(Shape::Open); off[cur] = 1; }
    }
    f.r = pc.reports();
    f.finished = pc.finished(); f.miss = pc.aimMiss(); f.crashed = pc.crashed(); f.why = pc.crashReason();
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

// Space at a certain moment, as the game takes it: until then he goes into another
// whip. How he takes off then, `at` s from the touchdown.
struct Off {
    bool taken = false;   // (too far over his feet he can't any more)
    double floor = 0, com = 0, top = 0, lean = 0, hip = 0;   // time on the floor (s), height at the takeoff and how high he goes (m), how far he leans back then (deg), fastest hip (deg/s)
    double rise = -9, stop = 0;   // how fast he has been going up on the floor, and how much of that he has lost again before the takeoff (m/s)
    void look(double up) { rise = std::max(rise, up); if (rise > 0.5) stop = std::max(stop, rise - up); }
};
static Off space(const std::vector<SkillId>& before, double at, Shape held = Shape::Open) {
    Off o;
    for (double touchdown = -1;;) {   // (once to see when he comes down)
        Body body; Simulator sim(body);
        PassController pc(sim, {SkillId::RoundOff});
        pc.reset(6.5);
        pc.hold(held);
        Params good; good["punch"] = 1.0;
        const int n = (int)before.size() + 1;
        int planned = 0;
        bool pressed = false;
        double hip = 0; Mat3 thigh; double since = -1;
        while (!pc.finished() && sim.state().t < 25) {
            const double t = sim.state().t;
            if (planned < n && planned <= pc.currentSkill()) { ++planned; pc.setElement(planned, planned < n ? before[planned - 1] : SkillId::Whip, good); }
            if (touchdown > 0 && !pressed && t >= touchdown + at) {
                pressed = true;
                Params p = good; p["beat"] = pc.onFeet() ? t - touchdown : -pc.timeToLanding();
                if (!(o.taken = pc.setElement(n, SkillId::Salto, p))) return o;
            }
            pc.step(4e-4);
            if (touchdown < 0 && pc.currentSkill() == n) { touchdown = sim.state().t; break; }
            if (pc.currentSkill() == n && pc.onFeet()) o.look(sim.state().vcom.z);
            if (pressed && t - since >= 0.005) {
                const auto k = sim.kinematics();
                const Mat3 now = k.R[sim.body().segments()[HipL].parent].transpose() * k.R[HipL], d = thigh.transpose() * now;
                if (since > 0) hip = std::max(hip, std::acos(std::clamp((d.m[0][0] + d.m[1][1] + d.m[2][2] - 1) / 2, -1.0, 1.0)) * 57.2958 / (t - since));
                thigh = now; since = t;
            }
            if (const auto& r = pc.reports(); (int)r.size() > n && r[n].tTakeoff > 0) {
                o.floor = r[n].tTakeoff - r[n].tStart; o.com = r[n].comTakeoff; o.top = o.com + sim.state().vcom.z * sim.state().vcom.z / (2 * 9.81); o.lean = r[n].leanFeetOff * 57.2958; o.hip = hip;
                return o;
            }
        }
        if (touchdown < 0) return o;
    }
}

// Space for the next salto `left` s before he comes down from one decided in the air, out of
// which he was going to do `was`: a full twist (Shift from 0.1 to 0.3 s after the takeoff), a
// layout, or a layout with Left for the next one down 0.03 s before Space. How far he turns
// back in the air for it, how slowly he turns over at the least from then on, and how high he
// goes then.
enum class From { Full, Layout, LayoutLeft };
struct Late { bool takesOff = false; double back = 0, slow = 9, top = 0; };
static Late lateSpace(From from, SkillId was, double left) {
    Late o;
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good; good["punch"] = 1.0;
    const SkillId pass[] = {SkillId::Whip, SkillId::Whip, SkillId::Salto, was};
    int planned = 0, keys = from == From::Full ? 0 : 2;
    double round = 0;
    while (!pc.finished() && sim.state().t < 25) {
        if (planned < 4 && planned <= pc.currentSkill()) { ++planned; pc.setElement(planned, pass[planned - 1], pass[planned - 1] == SkillId::Landing ? Params{} : good); }
        const auto& r = pc.reports();
        if (pc.currentSkill() == 3 && r[3].tTakeoff > 0) {
            const double t = sim.state().t - r[3].tTakeoff, down = pc.timeToLanding();
            if (keys == 0 && t >= 0.1) { pc.input(Input::TwistHold); keys = 1; }
            if (keys == 1 && t >= 0.3) { pc.input(Input::TwistRelease); keys = 2; }
            if (keys == 2 && from == From::LayoutLeft && down <= left + 0.03) pc.hold(Shape::Tuck);
            if (keys == 2 && down <= left) { Params p = good; p["beat"] = -left; pc.setElement(4, SkillId::Salto, p); keys = 3; }
            if (const auto a = pc.air(); a.salto) { round = std::max(round, a.som); o.back = std::max(o.back, round - a.som); if (keys == 3) o.slow = std::min(o.slow, a.spin); }
        }
        pc.step(4e-4);
        if (pc.currentSkill() == 4 && r.size() > 4 && r[4].tTakeoff > 0) { o.takesOff = true; o.top = r[4].comTakeoff + sim.state().vcom.z * sim.state().vcom.z / (2 * 9.81); break; }
    }
    return o;
}

// Left goes down `at` s after the takeoff into the last salto (or -1: while he is still
// coming down into it) and is let go after `until` s: how he goes into the tuck.
struct Tucks {
    double arm = 0, shins = 9, up = 0;    // his arms' fastest turn (deg/s), from the key until the hands are on the shins (s), how far up the arms are as he takes off (deg)
    double knees[2] = {9, 0};             // least and most of what is between his knees while he is tucked (m)
    double palms[2] = {9, 0};             // least there ever is from the middle of a palm to the middle of a shin, and most while he holds on (m)
    SkillId id = SkillId::Salto;
};
static Tucks tuckAt(double at, double until, Shape shape = Shape::Tuck) {
    Tucks o;
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good; good["punch"] = 1.0; good["beat"] = -0.03;
    int planned = 0;
    double since = -1; Vec3 was;
    while (!pc.finished() && sim.state().t < 25) {
        const int cur = pc.currentSkill();
        if (planned <= cur && planned <= 7) { ++planned; pc.setElement(planned, planned < 7 ? SkillId::Whip : planned == 7 ? SkillId::Salto : SkillId::Landing, planned > 7 ? Params{} : good); }
        const auto& r = pc.reports();
        const double t = cur == 7 && r.back().tTakeoff > 0 ? sim.state().t - r.back().tTakeoff : -1;
        if (at < 0 ? cur == 7 || (cur == 6 && r.back().tTakeoff > 0) : t >= at) pc.hold(t < until ? shape : Shape::Open);
        if (cur > 7) { o.id = r[7].id; break; }
        if (t >= 0 && t < until && sim.state().t - since >= 0.005) {
            const auto k = sim.kinematics();
            const Vec3 arm = k.R[Thorax].transpose() * (k.R[UpperArmR] * normalized(body.segments()[UpperArmR].distal));
            if (since > 0 && t > 0.01) o.arm = std::max(o.arm, std::atan2(norm(cross(arm, was)), dot(arm, was)) * 57.2958 / (sim.state().t - since));
            else o.up = sim.jointAngle(ShoulderR, 0) * 57.2958;
            was = arm; since = sim.state().t;
            const Vec3 knee = k.origin[KneeR], shin = k.origin[AnkleR] - knee, hand = k.origin[HandR] - knee;
            if (t >= at && norm(hand - shin * std::clamp(dot(hand, shin) / dot(shin, shin), 0.0, 1.0)) < 0.12) o.shins = std::min(o.shins, t - std::max(0.0, at));
            if (t > 0.3) { const double d = norm(k.origin[KneeR] - k.origin[KneeL]); o.knees[0] = std::min(o.knees[0], d); o.knees[1] = std::max(o.knees[1], d); }
            for (int side = 0; side < 2; ++side) {
                double near = 9;
                for (int leg : {KneeL, KneeR}) for (double z : {0.04, 0.08}) {
                    const int h = side ? HandR : HandL, a = leg == KneeL ? AnkleL : AnkleR;
                    const Vec3 p = k.origin[h] + k.R[h] * Vec3{0, 0, -z} - k.origin[leg], s = k.origin[a] - k.origin[leg];
                    near = std::min(near, norm(p - s * std::clamp(dot(p, s) / dot(s, s), 0.0, 1.0)));
                }
                o.palms[0] = std::min(o.palms[0], near);
                if (t > 0.45) o.palms[1] = std::max(o.palms[1], near);
            }
        }
        pc.step(4e-4);
    }
    return o;
}

// The last salto, Up let go `until` s after the takeoff, and the landing after it: down
// onto his hands and up again when he is clearly short.
struct Hands {
    double on = 9, off = 0, slid = 0;     // when they are on the mat (s after his feet), and how far they move there before he pushes off (m)
    double hips = 9, knees = 9;           // how low his hips and his knees come (m)
    double lean = 99, tall = 0;           // in the end: his trunk from upright (deg), and how high his hips are (m)
    double hand[2] = {9, 9};              // ... and his hands over his shoulders, left and right (m)
    double past = 9;                      // least from the middle of a hand to the middle of a shin or foot (m)
    double chest = 9;                     // how far his knees are out to the side while his hands are on the mat, from the middle of his chest (m)
    bool fell = true;
    SkillReport r;
};
static Hands handsAt(double until, double level) {
    Hands o;
    const int last = level == 0 ? 2 : 4;   // (the salto: not at full speed, where he goes up for three)
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good; good["punch"] = 1.0; good["beat"] = -0.03; good["level"] = level;
    int planned = 0;
    double down = -1; Vec3 was;
    while (!pc.finished() && sim.state().t < 25) {
        const int cur = pc.currentSkill();
        if (planned <= cur && planned <= last) { ++planned; pc.setElement(planned, planned < last ? SkillId::Whip : planned == last ? SkillId::Salto : SkillId::Landing, planned > last ? Params{} : good); }
        const auto& r = pc.reports();
        if (cur == last) pc.hold(r.back().tTakeoff > 0 && sim.state().t > r.back().tTakeoff + until ? Shape::Open : Shape::Tight);
        if (cur > last) {
            if (down < 0) down = sim.state().t;
            const double t = sim.state().t - down;
            const auto k = sim.kinematics();
            double palm = 9; Vec3 at;
            for (const auto& cp : body.contacts()) if (cp.name == "palm_r") { at = k.origin[cp.seg] + k.R[cp.seg] * cp.local; palm = at.z; }
            if (palm < 0.03) { if (o.on > t) o.on = t; else if (t < 0.38) o.slid += norm(at - was); o.off = t; }
            was = at;
            for (int h : {HandL, HandR}) for (int a : {KneeL, KneeR, AnkleL, AnkleR}) {
                const Vec3 from = k.origin[a], s = (a == KneeL ? k.origin[AnkleL] : a == KneeR ? k.origin[AnkleR] : from + k.R[a] * Vec3{0.15, 0, -0.05}) - from, p = k.origin[h] + k.R[h] * Vec3{0, 0, -0.06} - from;
                o.past = std::min(o.past, norm(p - s * std::clamp(dot(p, s) / dot(s, s), 0.0, 1.0)));
            }
            if (t > 0.2 && t < 0.42) for (int a : {KneeL, KneeR}) o.chest = std::min(o.chest, std::fabs((k.R[Thorax].transpose() * (k.origin[a] - k.origin[Thorax])).y));
            o.hips = std::min(o.hips, k.origin[Pelvis].z);
            o.knees = std::min({o.knees, k.origin[KneeL].z, k.origin[KneeR].z});
            o.lean = std::acos(std::clamp(k.R[Pelvis].col(2).z, -1.0, 1.0)) * 57.2958; o.tall = k.origin[Pelvis].z;
            o.hand[0] = k.origin[HandL].z - k.origin[UpperArmL].z; o.hand[1] = k.origin[HandR].z - k.origin[UpperArmR].z;
        }
        pc.step(4e-4);
    }
    o.fell = pc.crashed(); o.r = pc.reports().back();
    return o;
}

// Up goes down `at` s after his feet: how he takes off for the double straight.
static Off lateUp(double at) {
    Off o;
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good; good["punch"] = 1.0; good["beat"] = -0.03;
    for (int i = 1; i <= 4; ++i) pc.setElement(i, i < 4 ? SkillId::Whip : SkillId::Salto, good);
    double down = -1;
    while (!pc.finished() && sim.state().t < 25) {
        if (down < 0 && pc.currentSkill() == 4) down = sim.state().t;
        if (down > 0 && sim.state().t >= down + at) pc.hold(Shape::Tight);
        pc.step(4e-4);
        if (down > 0 && pc.onFeet()) o.look(sim.state().vcom.z);
        if (const auto& r = pc.reports(); (int)r.size() > 4 && r[4].tTakeoff > 0) { o.taken = true; o.floor = r[4].tTakeoff - down; return o; }
    }
    return o;
}

// A pass with the keys pressed at random: whips and saltos, shapes and Shift going
// down and up at any time.
struct Wild {
    unsigned seed = 0;
    bool finished = false, crashed = false;
    std::string why, skills, where;
    double joint = 0, jump = 0, under = 0;
    double wrong = 0, cross = 0, slide = 0;   // a knee or an elbow past straight (deg), the left foot past the right one (m); how far a hand slides that is on the floor in a fall (m)
    int saltos = 0, whole = 0;   // ... and those that end on a half or whole twist
    Feet feet;
};
static void play(Wild& w) {
    unsigned x = w.seed * 2654435761u + 12345u;
    auto rnd = [&] { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (x >> 8) / double(1u << 24); };
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good; good["punch"] = 1.0;
    int planned = 0; bool shift = false;
    double nextShape = 0.3 * rnd(), nextShift = 0.8 * rnd();
    Joints joints; Turning turning;
    double palm[2] = {1e9, 1e9};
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
        w.jump = std::max(w.jump, turning.look(sim.xstate().q, air));
        if (sim.state().t - joints.t >= 0.005) {
            const auto k = sim.kinematics();
            joints.look(sim);
            w.feet.look(pc, sim);
            if (air && joints.most > w.joint) { w.joint = joints.most; w.where = std::string(segName(joints.which)) + " in " + skillName(r.back().id) + ", " + std::to_string(sim.state().t - r.back().tTakeoff).substr(0, 5) + " s after the takeoff"; }
            if (!pc.crashed()) for (int s : {(int)Head, (int)HandL, (int)HandR, (int)KneeL, (int)KneeR, (int)HipL}) w.under = std::max(w.under, -k.origin[s].z);
            for (int j : {KneeL, KneeR, ElbowL, ElbowR}) if (cur > 0) w.wrong = std::max(w.wrong, -57.2958 * sim.jointAngle(j, 0));
            if (cur > 0) w.cross = std::max(w.cross, dot(k.origin[FootR] - k.origin[FootL], k.R[Pelvis].col(1)));
            for (size_t i = 0; i < k.cp.size(); ++i) {
                const int seg = body.contacts()[i].seg;
                if ((seg != HandL && seg != HandR) || r.back().id != SkillId::Landing || k.cp[i].z > 0.025) continue;
                double& at = palm[seg == HandR];
                if (at > 1e8) at = k.cp[i].x;
                w.slide = std::max(w.slide, std::fabs(k.cp[i].x - at));
            }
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

static constexpr double kJoint = 2700, kJump = 0.15;   // (deg/s, deg)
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
    Feet feet;
    auto note = [&](const std::vector<Flown>& all) {
        for (const auto& f : all) {
            feet.add(f.feet);
            joint = std::max(joint, f.joint); jump = std::max(jump, f.jump); slowest = std::max(slowest, f.slowest);
            if (f.joint > kJoint || f.jump > kJump) {
                std::printf("     too fast:");
                for (const auto& r : f.r) std::printf(" %s", skillName(r.id));
                std::printf(": %.0f deg/s in %s, a jerk of %.3f deg %.3f s after the takeoff\n", f.joint, f.where.c_str(), f.jump, f.jumpAt);
            }
        }
    };
    auto round = [](const Flown& f, int i, SkillId id, int som) {   // it became `id`, with that many somersaults (he takes off and lands leaning back, a double straight all the more)
        return (int)f.r.size() > i && f.r[i].id == id && f.r[i].free && f.r[i].somersault > som - 0.26 && f.r[i].somersault < som + 0.03;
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
        const auto f = flyAll({pass(3, {salto(Shape::Tuck, 1), W, W}), pass(3, {salto(Shape::Tuck, 2), W, W}), pass(6, {salto(Shape::Tuck, 3), W, W}), pass(3, {salto(Shape::Tight, 2), W, W}), pass(3, {salto(Shape::Pike, 1), W, W}),
                               pass(3, {salto(Shape::Tuck, 1), END}), pass(3, {salto(Shape::Tuck, 2), END}), pass(4, {salto(Shape::Tuck, 3), END}), pass(3, {salto(Shape::Tight, 2), END}), pass(3, {salto(Shape::Pike, 1), END})});
        note(f);
        const SkillId ids[] = {SkillId::BackTuck, SkillId::DoubleBackTuck, SkillId::TripleBackTuck, SkillId::DoubleLayout, SkillId::BackPike};
        const int som[] = {1, 2, 3, 2, 1}, at[] = {4, 4, 7, 4, 4, 4, 4, 5, 4, 4};
        for (int i : {2, 7}) check(f[i].spin < 2.8, "a triple turns slower than the filmed one (2.95/s)");
        check(f[1].spin < 2.6, "... and a double tuck on the way still slower");
        check(f[7].r[5].flightTime > 1.4, "... and goes higher (filmed: 1.30 s in the air)");
        for (int i = 0; i < 5; ++i) {
            tell("into a whip", f[i], at[i]); tell("on the mat", f[5 + i], at[5 + i]);
            // (three are for the last one: on the way he comes down short even after six whips)
            const bool on = som[i] == 3 ? f[i].r.size() > (size_t)at[i] && f[i].r[at[i]].came == -1
                                        : round(f[i], at[i], ids[i], som[i]) && !f[i].crashed && f[i].r[at[i]].came == 0 && f[i].r.size() > (size_t)at[i] + 1 && f[i].r[at[i] + 1].id == SkillId::Whip;
            const bool mat = round(f[5 + i], at[5 + i], ids[i], som[i]) && !f[5 + i].crashed && f[5 + i].r.back().stuck;
            check(on && mat, std::string("let go at the right moment: a ") + skillName(ids[i]) + ", straight into a whip or stuck on the mat");
        }
    }
    // how high he goes: the speed from the whips, and the moment Space is pressed
    {
        std::vector<std::vector<El>> jobs;
        for (int w = 0; w < 7; ++w) for (const El& e : {W, END}) jobs.push_back(pass(w, {salto(Shape::Tuck, 2), e}));
        const double at[] = {-0.3, -0.15, -0.03, 0.03, 0.08};
        for (int w : {3, 5}) for (double b : at) jobs.push_back(pass(w, {beat(salto(Shape::Tuck, 2), b), W, W}));
        for (const char* k : {"up 0-0.88", "up 0-0.5, left 0.5-0.96"}) jobs.push_back(pass(5, {beat(keys(k), -0.15), W, W}));
        const auto f = flyAll(jobs);
        note(f);
        bool rising = true;
        std::printf("     a double after 0 to 6 whips:");
        for (int w = 0; w < 7; ++w) {
            std::printf(" %.2f/%.2f", f[2 * w].r[w + 1].peakCom, f[2 * w + 1].r[w + 1].peakCom);
            for (int k = 0; k < 2; ++k) rising &= f[2 * w + k].r[w + 1].came == 0 && (w == 0 || f[2 * w + k].r[w + 1].peakCom > f[2 * w - 2 + k].r[w].peakCom + 0.06);
            rising &= f[2 * w + 1].r[w + 1].peakCom > f[2 * w].r[w + 1].peakCom + 0.1;
        }
        std::printf(" m high (going on/the last one)\n");
        check(rising, "every whip more makes him go higher, and the last salto goes higher than one he goes on from");
        bool way = true;
        for (int k = 0; k < 2; ++k) {
            const int w = k ? 5 : 3;
            double high[5], far[5];
            std::printf("     Space %+.2f to %+.2f s from the touchdown, %d whips:", at[0], at[4], w);
            for (int i = 0; i < 5; ++i) {
                const auto& r = f[14 + 5 * k + i].r[w + 1];
                high[i] = r.peakCom; far[i] = r.vTakeoff.x * r.flightTime;
                std::printf(" %.2f m high %.1f m long%s", high[i], far[i], i < 4 ? "," : "\n");
            }
            for (int i = 1; i < 5; ++i) way &= high[i] < high[i - 1] - 0.05 && far[i] > far[i - 1] + 0.1;
            way &= high[2] - high[4] > 0.35 && far[2] - far[0] > 1;
        }
        check(way, "too early: high and short; too late: long and low");
        check(f[24].r[6].came < 0 && f[25].r[6].came == 0 && skillSomersaults(f[25].r[6].id) == 2, "... and too early the rotation dies out: a double straight comes up short, tucked in on the way it still comes round");
    }
    // ... and it is one and the same takeoff, whether he knows of it a little earlier or
    // only when his feet are down already
    {
        using S = SkillId;
        const std::vector<std::vector<S>> after = {{S::Whip, S::Whip, S::Whip, S::Whip, S::Whip}, {S::Whip, S::Whip, S::DoubleBackTuck}, {}};
        const std::vector<double> at = {-0.1, -0.05, -0.044, -0.035, -0.025, -0.02, -0.01, 0.0, 0.001, 0.005, 0.02, 0.04, 0.05, 0.06, 0.075};
        std::vector<Off> off(after.size() * at.size());
        std::atomic<size_t> next{0};
        std::vector<std::thread> pool;
        for (int i = 0; i < 4; ++i) pool.emplace_back([&] { for (size_t j; (j = next++) < off.size();) off[j] = space(after[j / at.size()], at[j % at.size()]); });
        for (auto& t : pool) t.join();
        bool same = true, sound = true;
        const char* what[] = {"whips", "a double", "the round-off"};
        for (size_t k = 0; k < after.size(); ++k) {
            std::printf("     Space %.2f s before to %.3f s after he comes down from %s, how high he goes:", -at.front(), at.back(), what[k]);
            for (size_t i = 0; i < at.size(); ++i) {
                const Off &o = off[k * at.size() + i], &was = off[k * at.size() + (i ? i - 1 : 0)];
                if (o.taken) std::printf(" %.2f", o.top); else std::printf(" -");
                const bool alike = at[i] > 0.04 || (o.taken && std::fabs(o.floor - 0.1) < 0.01 && std::fabs(o.com - was.com) < 0.11 && o.top - was.top < 0.04 && was.top - o.top < (at[i] > 0.01 ? 0.25 : 0.08));
                const bool well = o.taken ? o.hip < 1100 && o.com > 0.75 && o.lean < 35 : at[i] > 0.045;
                if (!alike || !well) std::printf(" (%.3f s: %.3f s on the floor, leans %.0f deg, hip %.0f deg/s)", at[i], o.floor, o.lean, o.hip);
                same &= alike; sound &= well;
            }
            std::printf(" m\n");
        }
        check(same, "Space from 0.1 s before to 0.04 s after the touchdown: as long on the floor, and the later the lower, without a jump");
        check(sound, "... no hip snaps, and too far over his feet he can't take off any more");
        // Once he is on his way up he goes on up, whatever comes: Space, or Up, for which
        // he goes deeper into the floor when it is down in time
        bool up = true, deep = true;
        for (const Off& o : off) up &= !o.taken || o.stop < 2.5;   // (straight out of the round-off he has the least time)
        std::printf("     Up after his feet:");
        for (double x : {0.0, 0.012, 0.03, 0.048, 0.07}) {
            const Off o = lateUp(x);
            std::printf(" %.3f s: %.3f s on the floor, stops by %.1f m/s;", x, o.floor, o.stop);
            up &= o.stop < 1.4; deep &= x < 0.02 ? o.floor > 0.115 && o.floor < 0.135 : o.floor > 0.09 && o.floor < 0.11;
        }
        std::printf("\n     Up held and Space after his feet:");
        for (double x : {0.0, 0.012, 0.03, 0.048, 0.07}) {
            const Off o = space(after[0], x, Shape::Tight);
            std::printf(" %.3f s: %.3f s on the floor, stops by %.1f m/s;", x, o.floor, o.stop);
            up &= o.taken && o.stop < 1.4; deep &= x < 0.02 ? o.floor > 0.115 && o.floor < 0.14 : o.floor > 0.09 && o.floor < 0.11;
        }
        std::printf("\n");
        check(up, "... and he never stops on the way up, however late Space or Up comes");
        check(deep, "... for a double straight he goes deeper into the floor when Up is down in time; later he takes off as for any other");
    }
    // ... and out of one decided in the air: he comes down as he was going to, or only a little
    // less far round. He never turns back in the air for it, and a key that goes down too late
    // for this one changes nothing in it
    {
        const double left[] = {0.25, 0.2, 0.15, 0.1, 0.06, 0.03};
        const char* const from[] = {"a full twist", "a layout", "a layout, Left 0.03 s before it"};
        std::vector<Late> late(36);
        std::atomic<size_t> next{0};
        std::vector<std::thread> pool;
        for (int i = 0; i < 4; ++i) pool.emplace_back([&] { for (size_t j; (j = next++) < late.size();) late[j] = lateSpace((From)(j / 12), j / 6 % 2 ? SkillId::Landing : SkillId::Whip, left[j % 6]); });
        for (auto& t : pool) t.join();
        bool on = true, back = true, same = true;
        for (int k = 0; k < 6; ++k) {
            std::printf("     Space 0.25 to 0.03 s before he comes down from %s %s:", from[k / 2], k % 2 ? "to stand" : "for a whip");
            for (int i = 0; i < 6; ++i) {
                const Late& o = late[6 * k + i];
                if (o.takesOff) std::printf(" %.2f m", o.top); else std::printf(" a fall");
                std::printf(" (%.0f deg back, %.0f deg/s)%s", 360 * o.back, 360 * o.slow, i < 5 ? "," : "\n");
                on &= o.takesOff; back &= o.back < 0.03;
                if (k >= 4) same &= std::fabs(o.slow - late[6 * k + i - 12].slow) < 0.2;
            }
        }
        check(on, "Space at the last moment after a full twist or a layout: he takes off from it");
        check(back, "... and doesn't turn back in the air for it");
        check(same, "... and the next one's key, down just before it, changes nothing in this one");
    }
    // into the tuck: knees first, the hands meet them (the filmed ones: 0.16 to 0.26 s from overhead to the shins)
    {
        const Tucks early = tuckAt(-1, 0.65), late = tuckAt(0.03, 0.65), three = tuckAt(-1, 1.2);
        const Tucks pike = tuckAt(-1, 0.65, Shape::Pike);
        std::printf("     hands and shins: palms %.1f to %.1f cm from the middle of the shin in a tuck, %.1f with Left pressed late, %.1f to %.1f in a pike\n", 100 * early.palms[0], 100 * early.palms[1], 100 * late.palms[0], 100 * pike.palms[0], 100 * pike.palms[1]);
        check(early.palms[0] > 0.065 && late.palms[0] > 0.058 && pike.palms[0] > 0.08, "his hands go round his legs, never through them");
        check(early.palms[1] < 0.09 && pike.palms[1] < 0.105, "... and lie on them while he holds on");
        std::printf("     into the tuck: arms %.0f deg up at the takeoff, hands on the shins after %.2f s; Left 0.03 s after it: %.0f deg, %.2f s, no faster than %.0f deg/s; knees %.2f to %.2f m apart, going for three (%s) %.2f\n",
                    early.up, early.shins, late.up, late.shins, late.arm, early.knees[0], early.knees[1], skillName(three.id), three.knees[1]);
        check(early.up < 95 && early.shins < 0.2, "Left down as he lands: his arms come up to the shoulders only, and his knees up to his hands");
        check(late.up > 130 && late.arm < 1100 && late.shins > 0.14 && late.shins < 0.24, "... pressed after the takeoff they come down from overhead, and don't chop");
        check(three.id == SkillId::TripleBackTuck && early.id == SkillId::DoubleBackTuck && three.knees[1] > 0.5 && early.knees[1] < 0.35, "... and going for three he pulls his knees apart");
    }
    // easier: higher, a mistimed Space costs less, and there is more room to let go
    {
        std::vector<std::vector<El>> jobs;
        for (int l = 0; l < 3; ++l) for (const auto& [b, o] : {std::pair{-0.03, 0.0}, {0.08, 0.0}, {-0.03, -0.12}, {-0.03, 0.15}}) jobs.push_back(level(pass(3, {beat(salto(Shape::Tuck, 2, o), b), W, W}), l));
        const auto f = flyAll(jobs);
        note(f);
        bool easier = true;
        for (int l = 0; l < 3; ++l) {
            const auto h = [&](int i) { return f[4 * l + i].r[4].peakCom; };
            std::printf("     %-7s %.2f m high, Space too late %.2f; let go 0.12 s early %+d, 0.15 s late %+d\n", l == 0 ? "easy:" : l == 1 ? "medium:" : "hard:", h(0), h(1), f[4 * l + 2].r[4].came, f[4 * l + 3].r[4].came);
            if (l > 0) easier &= h(0) < f[4 * l - 4].r[4].peakCom - 0.1 && h(0) - h(1) > f[4 * l - 4].r[4].peakCom - f[4 * l - 3].r[4].peakCom + 0.03;
            easier &= f[4 * l].r[4].came == 0 && f[4 * l + 2].r[4].came == (l == 0 ? 0 : -1) && f[4 * l + 3].r[4].came == (l == 0 ? 0 : 1);
        }
        check(easier, "easy, medium, hard: higher, and more room for mistakes, the easier it is");
    }
    // whips that go further or less far, so that the last salto takes off just before the mat
    {
        auto step = [](double m) { El e = W; e.reach = m; return e; };
        std::vector<std::vector<El>> jobs{pass(4, {END})};
        for (double m : {3.0, 3.15, 3.55, 3.75}) jobs.push_back({W, step(m), W, W, END});
        const size_t ends = jobs.size();
        const std::vector<std::vector<El>> ways{pass(6, {salto(Shape::Tuck, 2), END}), {W, W, salto(Shape::Tight, 2), W, W, W, salto(Shape::Tuck, 2), END}, {W, salto(Shape::Tuck, 2), W, W, salto(Shape::Tuck, 2), W, salto(Shape::Tuck, 2), END},
                                                {W, W, salto(Shape::Tuck, 2, -0.14), W, W, W, salto(Shape::Tuck, 2), END}, level(pass(6, {salto(Shape::Tuck, 2), END}), 0)};
        for (const auto& w : ways) for (int k = 0; k < 2; ++k) { jobs.push_back(w); if (k) jobs.back()[0].aim[0] = 19.6, jobs.back()[0].aim[1] = 21.75; }
        const auto f = flyAll(jobs);
        note(f);
        auto far = [&](size_t i) { return f[i].r[3].xStart - f[i].r[2].xStart; };
        std::printf("     a whip by itself %.2f m; asked for 3.00 3.15 3.55 3.75: %.2f %.2f %.2f %.2f m\n", far(0), far(1), far(2), far(3), far(4));
        bool goes = true;
        for (size_t i = 1; i < 5; ++i) goes &= std::fabs(far(i) - (i == 1 ? 3.0 : i == 2 ? 3.15 : i == 3 ? 3.55 : 3.75)) < 0.08 && !f[i].crashed && std::fabs(f[i].r[2].leanLand - f[0].r[2].leanLand) < 0.2;
        check(goes, "a whip goes as far as it is told to, and lands the same");
        bool there = true;
        for (size_t i = ends; i < f.size(); i += 2) {
            const double by = f[i].r[7].xStart, to = f[i + 1].r[7].xStart;
            double least = 9, most = 0;
            for (size_t k = 1; k < 7; ++k) if (f[i + 1].r[k].id == SkillId::Whip) { const double d = f[i + 1].r[k + 1].xStart - f[i + 1].r[k].xStart; least = std::min(least, d); most = std::max(most, d); }
            std::printf("     the last takeoff is from %.2f m by itself, from %.2f m with the aim for 19.60 to 21.75 (whips of %.2f to %.2f m, off by %+.2f as he says)\n", by, to, least, most, f[i + 1].miss);
            there &= !f[i + 1].crashed && to - f[i + 1].miss > 19.5 && to - f[i + 1].miss < 21.9 && std::fabs(f[i + 1].miss) < 0.6 && least > 2.35 && most < 4.2;
        }
        check(there, "... and the last salto takes off where it should");
    }
    // low and high whips, as a personal style: the same way along the track, and as much speed for the last salto
    {
        const double high[] = {1, 0.8, 1.15, 1.3};
        std::vector<std::vector<El>> jobs;
        for (double h : high) { El e = W; e.high = h; jobs.push_back({e, e, e, e, e, e, salto(Shape::Tuck, 2), END}); }
        for (double h : {1.0, 1.3}) { El e = W; e.high = h; jobs.push_back({e, e, e, beat(salto(Shape::Tuck, 2), 0.04), e, e, END}); }   // (Space so late that he was going into a whip already)
        const auto f = flyAll(jobs);
        note(f);
        bool same = true, order = true;
        std::printf("     whips");
        for (size_t i = 0; i < 4; ++i) {
            const auto &r = f[i].r, &r0 = f[0].r;
            std::printf("%s x%.1f: %.2f m high, %.2f s, the last salto from %.1f m, %.2f m high", i ? ";" : "", high[i], r[4].peakCom, r[4].flightTime, r[7].xStart, r[7].peakCom);
            same &= !f[i].crashed && std::fabs(r[7].xStart - r0[7].xStart) < 1.0 && std::fabs(r[7].peakCom - r0[7].peakCom) < 0.1 && r[7].came == 0 && std::fabs(r[4].leanLand - r0[4].leanLand) < 0.2;
            order &= i == 0 || (r[4].peakCom - r0[4].peakCom) * (high[i] - 1) > 0;
        }
        std::printf("\n");
        check(same && order && f[3].r[4].peakCom > f[0].r[4].peakCom + 0.12, "low and high whips go as far as usual ones, and the last salto is as high");
        const auto &late = f[4].r, &late14 = f[5].r;
        std::printf("     a double off a late press: %.2f and %.2f m high, %.2f and %.2f m long, the whip after it %.2f and %.2f m\n", late[4].peakCom, late14[4].peakCom, late[5].xStart - late[4].xStart, late14[5].xStart - late14[4].xStart, late[6].xStart - late[5].xStart, late14[6].xStart - late14[5].xStart);
        check(!f[4].crashed && !f[5].crashed && std::fabs(late[4].peakCom - late14[4].peakCom) < 0.1 && std::fabs(late[5].xStart - late[4].xStart - late14[5].xStart + late14[4].xStart) < 0.3 && std::fabs(late[6].xStart - late[5].xStart - late14[6].xStart + late14[5].xStart) < 0.2, "... also when Space comes late");
    }
    // the longer it is held the more it becomes, and speed gives him the time for it
    {
        std::vector<std::vector<El>> jobs;
        for (int w : {1, 5}) for (int i = 1; i <= 24; ++i) jobs.push_back(pass(w, {held(Shape::Tuck, 0.05 * i), END}));
        const auto f = flyAll(jobs);
        note(f);
        bool rising = true; int most[2] = {}, clean3[2] = {};
        for (int k = 0; k < 2; ++k)
            for (int i = 0, was = 0; i < 24; ++i) {
                const auto& r = f[24 * k + i].r[(k ? 5 : 1) + 1];
                const int n = (int)std::lround(skillSomersaults(r.id));
                rising &= n >= was; was = n; most[k] = std::max(most[k], n);
                clean3[k] += n == 3 && r.came == 0;
            }
        std::printf("     held for up to 1.2 s: at most %d somersaults after one whip, %d after five (%d of them clean triples)\n", most[0], most[1], clean3[1]);
        check(rising, "the longer the tuck is held, the more somersaults it becomes");
        check(most[0] == 2 && most[1] == 3 && clean3[1] >= 1, "... a triple takes the height of more whips");
        const auto g = flyAll({pass(0, {held(Shape::Tight, 9), W}), pass(3, {held(Shape::Tuck, 0.1), W}), pass(3, {salto(Shape::Tuck, 2, 0, 0.2), W})});
        note(g);
        check(g[0].r[1].id == SkillId::DoubleLayout && g[0].r[1].came < 0, "a double straight without the speed for it: he tries and comes down short");
        check(round(g[1], 4, SkillId::BackLayout, 1), "a tap: he lays out");
        check(round(g[2], 4, SkillId::DoubleBackTuck, 2) && g[2].r[4].came == 0, "the key pressed only in the air: a double all the same");
    }
    // A plain tuck turns as quickly as one with a full twist in the first somersault, and evenly. Held on it
    // comes round as often from the same height, and on easy he goes on from a triple in the middle of the pass.
    // (Mads, 2026-12-29: out of the twisting one he could, out of the plain one he fell.)
    {
        struct { int level, whips; } const from[] = {{0, 2}, {0, 3}, {0, 6}, {1, 3}, {1, 6}, {2, 6}};
        std::vector<std::vector<El>> jobs;
        for (const auto& c : from) for (const El& next : {W, END}) for (const char* k : {"left 0-9", "left 0-9, shift 0-0.25"})
            jobs.push_back(level(pass(c.whips, {keys(k), next}), c.level));
        const auto f = flyAll(jobs);
        note(f);
        bool often = true, on = true; double least = 9, most = 0;
        for (size_t i = 0; i < f.size(); i += 2) {
            const auto& c = from[i / 4]; const bool last = i / 2 % 2;
            double v[2] = {}, lo = 1e9, hi = 0;   // the mean from 0.75 to 0.95 s, and how it changes from 0.65 s on
            for (int j = 0; j < 2; ++j) {
                const auto& over = f[i + j].over; int n = 0;
                for (size_t k = 0; k < over.size() && 0.0052 * k < 0.95; ++k) {
                    if (0.0052 * k > 0.75) { v[j] += over[k]; ++n; }
                    if (j == 0 && 0.0052 * k > 0.65) { lo = std::min(lo, over[k]); hi = std::max(hi, over[k]); }
                }
                v[j] /= 360 * std::max(1, n);
            }
            const auto &a = f[i].r[c.whips + 1], &b = f[i + 1].r[c.whips + 1];
            std::printf("     level %d, %d whips, %s: %s %+d%s at %.2f somersaults/s, %s %+d%s at %.2f\n", c.level, c.whips, last ? "the last one" : "one more whip", saltoName(a).c_str(), a.came, f[i].crashed ? " (a fall)" : "", v[0], saltoName(b).c_str(), b.came, f[i + 1].crashed ? " (a fall)" : "", v[1]);
            often &= skillSomersaults(a.id) == 3 && skillSomersaults(b.id) == 3;
            least = std::min(least, v[0] / v[1]);
            if (last) continue;
            most = std::max(most, hi / lo - 1);
            on &= c.level > 0 || (!f[i].crashed && !f[i + 1].crashed);
        }
        std::printf("     the plain one turns at least %.1f %% as quickly, and in the middle of the pass it changes by at most %.1f %%\n", 100 * least, 100 * most);
        check(least > 0.975, "a plain tuck turns as quickly as one with a full twist first");
        check(most < 0.03, "... and evenly");
        check(often, "... it comes round three times from the same height");
        check(on, "... and on easy he goes on from both in the middle of the pass");
    }
    // The hardest ones: at full speed and with Space on the beat he is just high enough for a triple
    // straight and a full-full-full, on every level. Held shorter they are a double, held to the end
    // never clean; with less speed, or Space beside the beat, he goes no higher than he did for a triple tuck
    {
        std::vector<std::vector<El>> jobs;
        const auto off = [](El e, double beat) { e.beat = beat; return e; };
        for (int l = 0; l < 3; ++l) {
            const auto add = [&](int whips, El e) { jobs.push_back(level(pass(whips, {e, END}), l)); };
            add(6, held(Shape::Tight, 1.2)); add(6, keys("left 0-1.2, shift 0-1.2"));
            add(6, held(Shape::Tight, 0.6)); add(6, keys("left 0-0.52, shift 0-0.52"));
            add(6, held(Shape::Tight, 9)); add(6, keys("left 0-9, shift 0-9")); add(1, held(Shape::Tight, 9));
            add(6, off(held(Shape::Tight, 1.2), 0.07)); add(6, off(held(Shape::Tight, 1.2), -0.3));
        }
        const auto f = flyAll(jobs);
        note(f);
        const char* const names[] = {"Triple layout", "Full-full-full (tuck)", "Double layout", "Full-full (tuck)"};
        bool all = true, less = true, never = true, high = true, beside = true; double spin = 0, up = 0, most = 0;
        for (int l = 0; l < 3; ++l) {
            const auto of = [&](int i) -> const Flown& { return f[9 * l + i]; };
            for (int i = 0; i < 4; ++i) {
                const auto& r = of(i).r[7];
                const bool ok = saltoName(r) == names[i] && !of(i).crashed && r.came == 0;
                if (!ok) std::printf("     level %d: %s %+d instead of %s\n", l, saltoName(r).c_str(), r.came, names[i]);
                (i < 2 ? all : less) &= ok;
            }
            for (int i : {4, 5}) never &= of(i).crashed || of(i).r[7].came != 0;
            high &= skillSomersaults(of(6).r[2].id) < 3;
            if (l > 0) for (int i : {7, 8}) { beside &= skillSomersaults(of(i).r[7].id) < 3; if (skillSomersaults(of(i).r[7].id) >= 3) std::printf("     level %d, job %d: %s\n", l, i, saltoName(of(i).r[7]).c_str()); }   // (on easy the beat counts for less)
            spin = std::max(spin, of(0).spin);
            up = std::max(up, of(0).r[7].peakCom);
            std::printf("     level %d: %.2f s in the air, %.2f m high; Space 0.1 s late %.2f s, %.2f m\n", l, of(0).r[7].flightTime, of(0).r[7].peakCom, of(7).r[7].flightTime, of(7).r[7].peakCom);
            // (in the shape 0.45 s after the takeoff)
            for (int i : {0, 2}) {
                double lo = 1e9, hi = 0;
                for (size_t k = 0; k < of(i).over.size(); ++k) if (0.0052 * k > 0.45 && 0.0052 * k < (i ? 0.58 : 1.18)) { lo = std::min(lo, of(i).over[k]); hi = std::max(hi, of(i).over[k]); }
                most = std::max(most, hi / lo - 1);
            }
        }
        check(all, "at full speed, Space on the beat: a triple straight and a full-full-full, on every level");
        check(less, "... let go earlier a double straight and a full-full");
        check(never, "... never let go is never clean");
        check(high && beside, "... and without the speed or beside the beat there is no third one");
        check(up < 4.05, "... no higher than he has to go for them");
        std::printf("     a triple straight turns at %.2f somersaults/s, from 0.45 s to the kick-out it changes by at most %.0f %%\n", spin, 100 * most);
        check(spin < 2.15 && most < 0.08, "... and he turns evenly: held on he picks up no speed on the way to the last somersault");
    }
    // let go with hardly any time left, or never: out of the tuck his legs go
    // straight to how he lands, not all the way out and bent again at the last moment
    {
        std::vector<std::vector<El>> jobs;
        for (double at : {1.2, 1.25, 1.3, 9.0}) jobs.push_back(pass(6, {held(Shape::Tuck, at), END}));
        for (double at : {0.95, 1.0, 9.0}) jobs.push_back(pass(3, {held(Shape::Tuck, at), W}));
        const auto f = flyAll(jobs);
        note(f);
        double fast = 0, again = 0;
        for (const auto& g : f)
            for (size_t n = g.knee.size(), i = n > 60 ? n - 60 : 1; i < n; ++i) {   // (the last 0.3 s)
                fast = std::max(fast, std::fabs(g.knee[i] - g.knee[i - 1]) / 0.0052);
                again = std::max(again, g.knee[n - 1] - g.knee[i]);
            }
        std::printf("     let go less than 0.3 s before the landing, or never: his knees at most %.0f deg/s, and never more than %.1f deg straighter than he lands\n", fast, again);
        check(fast < 1100 && again < 4, "let go very late: his legs go from the tuck straight to how he lands, as in the filmed triple");
    }
    // let go too late in the middle of a pass he turns on until he is down, and is
    // leaning back by then, on his way into the handspring
    {
        const double at[] = {0.4, 0.45, 0.9};
        std::vector<std::vector<El>> jobs;
        for (double a : at) jobs.push_back(level(pass(3, {held(Shape::Tuck, a), W}), 1));
        const auto f = flyAll(jobs);
        note(f);
        int hands = 0;
        double slow = 1e9;
        for (size_t j = 0; j < f.size(); ++j) {
            hands += f[j].r.size() > 5 && f[j].r[5].id == SkillId::BackHandspring;
            for (size_t i = size_t((at[j] + 0.2) / 0.0052); i + 15 < f[j].over.size(); ++i) {   // (on average over 0.05 s, up to 0.03 s before he is down)
                double sum = 0;
                for (size_t k = 0; k < 10; ++k) sum += f[j].over[i + k];
                slow = std::min(slow, sum / 10);
            }
        }
        std::printf("     let go too late in the middle of a pass: he turns over at %.0f deg/s or faster until he is down\n", slow);
        check(hands == (int)f.size() && slow > 60, "too late: he goes on turning until he is down, he does not stand still in the air");
    }
    // nothing corrects a kick-out that comes too early or too late
    {
        const double off[] = {0, 0.05, -0.12, 0.14, 0, 0.25};   // clean, clean, short, over, and two falls
        std::vector<std::vector<El>> jobs;
        for (double o : off) jobs.push_back(pass(3, {salto(Shape::Tuck, 2, o), W, W, W, W, W}));
        for (double o : off) jobs.push_back(pass(3, {salto(Shape::Tuck, 2, o), END}));
        jobs[4] = jobs[10] = pass(3, {held(Shape::Tuck, 0.95), END});   // (let go half-way to a third one)
        jobs[11] = pass(1, {held(Shape::Tuck, 9), END});   // (never let go: not up long enough for that he turns over too far)
        const auto f = flyAll(jobs);
        note(f);
        for (int i = 0; i < 12; ++i) tell(i < 6 && i != 4 ? "into a whip" : "on the mat", f[i], i == 11 ? 2 : 4);
        const auto next = [&](int i) { return f[i].r.size() > 5 ? f[i].r[5].id : SkillId::Landing; };
        const auto speed = [&](int i, int k) { return (int)f[i].r.size() > 5 + k ? f[i].r[5 + k].vLandHoriz / f[i].r[5 + k].pace : 0.0; };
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
        check(f[6].r.back().step == 0 && f[8].r.back().step > 0.15 && f[9].r.back().step > 0.15, "... and the report says how far he stepped");
        check(f[10].crashed && f[10].why == "came down short" && f[11].crashed && f[11].why == "over-rotated", "... or a fall");
        check(!f[6].r.back().hands && !f[8].r.back().hands && !f[9].r.back().hands, "... a little short he doesn't need his hands");
        bool all = true, past = true;
        for (int level = 0; level < 3; ++level) {
            const Hands h = handsAt(0.5, level);
            std::printf("     clearly short, level %d: hands on the mat from %.2f to %.2f s, they move %.0f mm there, hips down to %.2f m, knees to %.2f and %.2f to the side, never less than %.3f m from a hand to a shin or a foot; then the trunk %.0f deg from upright, hips at %.2f m\n",
                        level, h.on, h.off, 1000 * h.slid, h.hips, h.knees, h.chest, h.past, h.lean, h.tall);
            past &= h.chest > 0.22 && h.past > 0.075;
            all &= !h.fell && h.r.hands && !h.r.stuck && h.r.step > 0.2 && h.on > 0.07 && h.on < 0.2 && h.off > 0.35 && h.off < 0.55 && h.slid < 0.03 && h.hips > 0.42 && h.hips < 0.55 && h.knees > 0.1 && h.lean < 12 && h.tall > 0.85;
        }
        check(all, "clearly short: down onto his hands beside his feet, and up again");
        check(past, "... his knees beside his chest, and the foot that steps goes past his hand");
        const Hands show[3] = {handsAt(0.9, 1), handsAt(0.7, 1), handsAt(0.5, 1)};   // stuck, a step, hands on the mat
        for (const Hands& h : show) std::printf("     step %.2f m%s: his hands in the end %+.2f and %+.2f m over his shoulders\n", h.r.step, h.r.hands ? ", hands on the mat" : "", h.hand[0], h.hand[1]);
        check(show[0].r.step == 0 && show[0].hand[0] > 0.35 && show[0].hand[1] < 0 && show[0].hand[1] > -0.3, "stuck: he throws one arm up");
        check(show[1].r.step > 0 && !show[1].r.hands && std::max(std::fabs(show[1].hand[0] - 0.15), std::fabs(show[1].hand[1] - 0.15)) < 0.12, "... with a step both arms are out to the sides");
        check(show[2].r.hands && std::max(show[2].hand[0], show[2].hand[1]) < -0.4, "... after hands on the mat they stay down");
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
    // on the mat he squats down over his feet, with his knees well clear of it, however he comes in
    {
        std::vector<std::vector<El>> jobs;
        for (double l : {0.0, 1.0, 2.0}) for (double off : {-0.06, 0.0, 0.06}) for (const El& e : {salto(Shape::Tuck, 2, off), salto(Shape::Pike, 2, off), salto(Shape::Tight, 2, off), salto(Shape::Tuck, 3, off), salto(Shape::Open, 0)}) jobs.push_back(level(pass(6, {e, END}), l));
        const auto f = flyAll(jobs);
        note(f);
        double low = 9; size_t at = 0; int stood = 0;
        for (size_t i = 0; i < f.size(); ++i) { stood += !f[i].crashed; if (f[i].knees < low) { low = f[i].knees; at = i; } }
        std::printf("     knees above the mat: at least %.0f cm (%s, level %zu); the three triples let go in time %.0f, %.0f and %.0f\n", 100 * low, saltoName(f[at].r[7]).c_str(), at / 15, 100 * f[8].knees, 100 * f[23].knees, 100 * f[38].knees);
        check(stood == (int)f.size() && low > 0.15, "the last landing: he never comes down on his knees");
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
        const auto f = flyAll({pass(3, {salto(Shape::Tight, 2), salto(Shape::Tuck, 2), W, W}), pass(3, {salto(Shape::Tight, 2), salto(Shape::Tight, 2), END}), pass(3, {salto(Shape::Tuck, 2), salto(Shape::Open, 0), W}), pass(0, {salto(Shape::Tuck, 2), W}), pass(2, {{SkillId::BackHandspring}, salto(Shape::Tuck, 2), W}),
                               pass(6, {salto(Shape::Tight, 2), held(Shape::Tuck, 1.0), W}), pass(6, {salto(Shape::Tight, 2), held(Shape::Tuck, 1.0), END})});
        note(f);
        tell("double straight,", f[0], 4); tell("... then", f[0], 5);
        check(round(f[0], 4, SkillId::DoubleLayout, 2) && round(f[0], 5, SkillId::DoubleBackTuck, 2) && f[0].r[5].came == 0 && !f[0].crashed && f[0].r[5].peakCom < f[0].r[4].peakCom - 0.1, "a double straight straight into a double back, lower than the first one, and on");
        check(round(f[1], 5, SkillId::DoubleLayout, 2) && f[1].r.back().stuck, "... or into another double straight onto the mat");
        check(f[5].crashed && f[6].crashed && f[5].r[8].flightTime < 1.25 && f[6].r[8].flightTime < 1.3, "... never into a triple: the first one has used up his speed");
        check(round(f[2], 5, SkillId::BackLayout, 1) && !f[2].crashed, "a double back into a layout");
        check(round(f[3], 1, SkillId::DoubleBackTuck, 2) && round(f[4], 4, SkillId::DoubleBackTuck, 2), "a double back out of the round-off, and out of a handspring");
    }
    // Shift twists, for as long as it is held, and Up or Left turn him over: which
    // of them are down, and when, makes it any skill there is
    {
        struct Want { int whips; const char* keys; const char* name; int twists; const char* what; };
        const std::vector<Want> want = {
            {1, "shift 0-9", "Double full", 2, "Shift alone, held to the end: two twists after one whip"},
            {3, "shift 0-9", "Triple full", 3, "... three after three"},
            {5, "shift 0-9", "Quad full", 4, "... four after five"},
            {5, "shift 0-0.1", "Full twist", 1, "... just tapped: a full"},
            {5, "shift 0-0.45", "Double full", 2, "... held for 0.45 s: a double full"},
            {5, "shift 0.3-0.4", "Full twist", 1, "... tapped later: a full as well"},
            {3, "up 0-0.82, shift 0-0.82", "Full-full (straight)", 2, "Up and Shift: a full-full"},
            {5, "up 0-0.82, shift 0-0.8", "Full-full (straight)", 2, "... Shift let go a moment before Up"},
            {5, "up 0-0.80, shift 0-0.83", "Full-full (straight)", 2, "... or after it"},
            {5, "up 0-0.87, shift 0.12-0.85", "Full-full (straight)", 2, "... Shift pressed late"},
            {5, "up 0-0.82, shift 0-0.7", "Full-full (straight)", 2, "... Shift let go well before Up, but in the second turn"},
            {5, "up 0-0.6, shift 0-9", "Miller", 3, "Up let go of half-way, Shift held on: a Miller"},
            {5, "up 0-0.8, shift 0-0.1", "Full-in (straight)", 1, "Shift tapped at the takeoff of a double straight: a full-in"},
            {5, "up 0-0.95, shift 0.5-0.6", "Full-out (straight)", 1, "... tapped half-way: a full-out"},
            {5, "left 0-0.76, shift 0-0.1", "Full-in (tuck)", 1, "... in a tuck: a full-in"},
            {5, "left 0-0.68, shift 0.5-0.6", "Full-out (tuck)", 1, "... and a full-out"},
            {5, "left 0-0.74, shift 0-0.74", "Full-full (tuck)", 2, "Left and Shift: a full-full tucked"},
            {5, "left 0-0.85, down 0-0.85, shift 0-0.2", "Full-in (pike)", 1, "a pike with Shift: straight for the twist, and then he folds"},
            {5, "left 0-0.85, down 0-0.85, shift 0.02-0.08", "Full-in (pike)", 1, "... Shift just tapped"},
            {5, "left 0-0.7, down 0-0.7, shift 0-0.7", "Triple full", 3, "... held all along: he stays straight and twists"},
            {5, "left 0-0.7", "Double back tuck", 0, "Left: a double back"},
            {5, "left 0-0.7, down 0-0.7", "Double back pike", 0, "Left and Down: a double pike"},
            {5, "left 0-0.72, down 0.04-0.68", "Double back pike", 0, "... two fingers never go down or up together"},
            {3, "left 0-0.74, down 0-0.71", "Double back pike", 0, "... nor does that make a tuck of it at the last moment"},
            {5, "up 0-0.88", "Double layout", 0, "Up: a double straight"},
            {5, "up 0-0.4, left 0.4-0.68", "Double back tuck", 0, "... tucked in on the way: it counts as a tuck"},
            {5, "shift 0-0.1, left 0.2-0.75", "Full-in (tuck)", 1, "a full in the straight shape, then tucked in: a full-in"},
            {5, "left 0-0.7, shift 1.15-9", "Double back tuck", 0, "Shift pressed much too late: he doesn't begin"},
        };
        std::vector<std::vector<El>> jobs;
        for (const auto& w : want) { jobs.push_back(pass(w.whips, {keys(w.keys), W, W})); jobs.push_back(pass(w.whips, {keys(w.keys), END})); }
        const auto f = flyAll(jobs);
        note(f);
        for (size_t i = 0; i < want.size(); ++i) {
            const auto &a = f[2 * i], &b = f[2 * i + 1];
            const auto &ra = a.r[want[i].whips + 1], &rb = b.r[want[i].whips + 1];
            // (on the mat he is up longer: there it may be one twist more, and a tap of a single is a half)
            const bool same = saltoName(rb) == want[i].name, half = !std::string(want[i].name).rfind("Full twist", 0) && saltoName(rb) == "Half twist", more = std::string(want[i].keys).find("-9") != std::string::npos && rb.twist > want[i].twists - 0.03;
            const bool ok = saltoName(ra) == want[i].name && std::fabs(ra.twist - want[i].twists) < 0.03 && !a.crashed && ra.came == 0 && (same || half || more) && !b.crashed;
            if (!ok) std::printf("     %s: %s, %.2f twists %+.2f (%+d) %s, on the mat %s, %.2f twists %+.2f (%+d) %s\n", want[i].keys, saltoName(ra).c_str(), ra.twist, ra.kickOut, ra.came, a.why.c_str(), saltoName(rb).c_str(), rb.twist, rb.kickOut, rb.came, b.why.c_str());
            check(ok, want[i].what);
        }
        // (both keys let go at once: the same twist whichever finger comes up first)
        const auto h = flyAll({pass(6, {keys("up 0-0.82, shift 0-0.82"), END}), pass(6, {keys("up 0-0.79, shift 0-0.82"), END}), pass(6, {keys("up 0-0.82, shift 0-0.79"), END})});
        note(h);
        double apart = 0;
        for (int i : {1, 2}) for (size_t k = 0; k < std::min(h[0].twist.size(), h[i].twist.size()); ++k) apart = std::max(apart, std::fabs(h[i].twist[k] - h[0].twist[k]));
        std::printf("     Up or Shift let go 0.03 s before the other one: at most %.2f turns apart\n", apart);
        check(h[0].twist.size() > 100 && apart < 0.12, "... whichever of the two comes up first, he twists the same");
        // (both of them down as he lands: his hips are coming round as he leaves the
        // floor, and he does the second twist at about the pace of the first)
        {
            std::vector<double> w;   // (turns since the takeoff)
            for (double a : h[0].twist) w.push_back(std::fabs(a - h[0].twist[0]));
            const size_t tenth = w.size() / 10;
            double by[2] = {0, 0};   // the most in a tenth of the flight, in either twist
            for (size_t i = tenth; i < w.size(); ++i) { double& v = by[w[i] > 1]; v = std::max(v, w[i] - w[i - tenth]); }
            std::printf("     full-full: %.2f turns in the first tenth of the flight; %.2f and %.2f in the fastest tenth of either twist\n", w[tenth], by[0], by[1]);
            check(w[tenth] > 0.2 && by[1] < 1.3 * by[0], "... he leaves the floor twisting, and twists on evenly");
        }
        // the Killer: four twists in a double straight, by letting go of Up early, or by going into it again
        const auto g = flyAll({pass(5, {keys("up 0-0.3, shift 0-9"), END}), pass(7, {keys("up 0-0.33, shift 0-9"), END}), pass(5, {keys("up 0-0.25, shift 0-9, up 0.5-0.7"), END}), pass(7, {keys("up 0-0.55, shift 0-9"), END}),
                               pass(7, {keys("up 0-0.08, shift 0-9"), END}), pass(7, {keys("up 0-0.25, shift 0-9, up 0.5-0.95"), END}), pass(7, {keys("up 0-0.65, shift 0-9"), END}),
                               pass(5, {keys("up 0-0.2, shift 0-9"), END}), pass(7, {keys("up 0-0.2, shift 0-9"), END}), pass(7, {keys("up 0-0.2, shift 0-0.9"), END})});
        note(g);
        std::vector<std::string> names;
        for (const auto& x : g) names.push_back(saltoName(x.r[x.r.size() - 2]));
        std::printf("     four twists: %s, %s; pressed again: %s; later: %s; just tapped: %s; again for long: %s; let go too late: %s\n", names[0].c_str(), names[1].c_str(), names[2].c_str(), names[3].c_str(), names[4].c_str(), names[5].c_str(), names[6].c_str());
        bool four = true;
        for (int i = 0; i < 4; ++i) four &= names[i] == (i < 3 ? "Killer" : "Miller") && !g[i].crashed && g[i].r[g[i].r.size() - 2].came == 0;
        check(four, "the Killer: Up let go early, Shift all along, also with Up pressed again on the way; let go later, a Miller");
        check(names[4] == "Quad full" && names[5] == "Killer" && names[6] == "Miller", "... Up just tapped it is four twists in a single; pressed again for long still a Killer; let go later a Miller");
        bool spread = names[7] == "Killer" && names[8] == "Killer" && names[9] == "Miller";
        for (int i = 7; i < 10; ++i) {
            const auto& x = g[i].r[g[i].r.size() - 2];
            std::printf("     %s: %.2f of %.2f twists in the first somersault\n", names[i].c_str(), x.twistFirst, std::fabs(x.twist));
            spread &= !g[i].crashed && x.came == 0 && std::fabs(x.twistFirst - 2) < 0.25;
        }
        check(spread, "... Up let go early the twists are spread as on film: two in the first somersault, then two (Killer) or one (Miller)");
        // (Shift let go early in a Miller: the last twist takes until late in the flight, as on film, instead of stopping at 0.7 of it)
        const auto m = flyAll({pass(7, {keys("up 0-0.25, shift 0-0.75"), END}), pass(7, {keys("up 0-0.35, shift 0-0.8"), END}), pass(7, {keys("up 0-0.45, shift 0-0.85"), END})});
        note(m);
        bool late = true;
        std::printf("     Miller, Shift let go at 0.75, 0.80, 0.85 s: his twist is done at");
        for (const auto& x : m) {
            const double end = x.twist.back();
            size_t i = 0;
            while (i < x.twist.size() && std::fabs(x.twist[i] - end) > 0.03) ++i;
            const double at = double(i) / x.twist.size();
            std::printf(" %.2f", at);
            late &= saltoName(x.r[x.r.size() - 2]) == "Miller" && !x.crashed && x.r[x.r.size() - 2].came == 0 && at > 0.73 && at < 0.92;
        }
        std::printf(" of the flight\n");
        check(late, "... Shift let go early he eases off and finishes the last twist late");
        // (Shift held until late, or to the end: the last turn runs out in its own time, whenever he lets go)
        const auto l = flyAll({pass(6, {keys("up 0-0.55, shift 0-1.15"), END}), pass(6, {keys("up 0-0.55, shift 0-1.25"), END}), pass(6, {keys("up 0-0.3, shift 0-1.25"), END}), pass(6, {keys("left 0-0.62, shift 0-1.25"), END}),
                               pass(6, {keys("up 0-0.85, shift 0-1.22"), END}), pass(3, {keys("up 0-0.85, shift 0-1.05"), END}), pass(3, {keys("left 0-0.72, shift 0-1.1"), END})});
        note(l);
        double stop = 0;   // the largest part of his fastest twist that is gone within 0.05 s
        for (const auto& x : l) {
            std::vector<double> w;   // (turns per second, every 5 ms)
            for (size_t i = 2; i + 2 < x.twist.size(); ++i) w.push_back(std::fabs(x.twist[i + 2] - x.twist[i - 2]) / 0.02);
            const double most = *std::max_element(w.begin(), w.end());
            for (size_t i = 0; i + 10 < w.size(); ++i) stop = std::max(stop, (w[i] - w[i + 10]) / most);
        }
        std::printf("     Shift let go late: he loses at most %.2f of his fastest twist within 0.05 s\n", stop);
        check(stop < 0.75, "... let go late the last twist runs out as softly, and never stops dead");
    }
    // he may change his shape at any time, as often as he likes; the last key let go is the kick-out
    {
        const auto f = flyAll({pass(1, {keys("up 0-0.5"), W, W}), pass(1, {keys("up 0-0.5, left 0.5-0.85"), W, W}), pass(2, {keys("up 0-0.6, left 0.6-0.88"), W, W}),
                               pass(5, {keys("left 0-0.3, left 0.4-0.72"), W, W}), pass(5, {keys("up 0-0.3, up 0.4-0.76"), W, W}), pass(5, {keys("left 0-0.15, left 0.25-0.4, left 0.5-0.85"), W, W}),
                               pass(5, {keys("left 0-0.3, up 0.3-0.75"), W, W}), pass(5, {keys("left 0-0.3, down 0.3-0.7, left 0.3-0.7"), W, W}), pass(3, {keys("up 0-0.5, left 0.5-0.75, shift 0-0.1"), W, W}),
                               pass(1, {keys("left 0-0.45"), W, W}), pass(1, {keys("left 0-0.45, left 0.55-0.85"), W, W})});
        note(f);
        for (int i = 0; i < 11; ++i) tell("", f[i], i < 2 ? 2 : i == 2 ? 3 : i == 8 ? 4 : i > 8 ? 2 : 6);
        check(f[0].r[2].came != 0 && f[1].r[2].came == 0 && skillSomersaults(f[1].r[2].id) == 2 && !f[1].crashed && f[1].r.size() > 4, "a double straight without the rotation for it: he tucks it in and lands it");
        check(round(f[2], 3, SkillId::DoubleBackTuck, 2) && f[2].r[3].came == 0, "... later as well with more height");
        check(f[3].r[6].came == 0 && f[4].r[6].came == 0 && skillSomersaults(f[3].r[6].id) == 2 && f[4].r[6].id == SkillId::DoubleLayout, "let go of and pressed again: he closes again and goes on");
        check(!f[5].crashed && skillSomersaults(f[5].r[6].id) == 2, "... twice");
        check(f[6].r[6].id == SkillId::DoubleLayout && !f[6].crashed && skillSomersaults(f[7].r[6].id) == 2 && !f[7].crashed, "out of a tuck into the straight shape, or into a pike");
        check(saltoName(f[8].r[4]).rfind("Full-in", 0) == 0 && !f[8].crashed, "... with a twist in the first somersault");
        check(f[9].r[2].id == SkillId::BackTuck && f[9].r[2].came > 0 && skillSomersaults(f[10].r[2].id) == 2, "a forced handspring is taken back when he closes again: it becomes a double");
        for (int i : {10}) { bool hand = false; for (size_t k = 3; k < f[i].r.size(); ++k) hand |= f[i].r[k].id == SkillId::BackHandspring && f[i].r[2].came <= 0; check(!hand, "... and no handspring follows"); }
        // (a twisting one was planned as a fall or into a handspring as he let go of the first key, and stayed so: he
        // landed it cleanly, and the pass was over)
        const auto g = flyAll({pass(3, {keys("left 0-0.25, shift 0-9"), W, W}), pass(3, {keys("left 0-0.35, shift 0-9"), W, W}), pass(3, {keys("left 0-0.95, shift 0.12-0.95"), W, W}),
                               pass(3, {keys("left 0-0.95, shift 0-0.95"), W, W}), pass(3, {keys("up 0-0.27, left 0.25-0.65, shift 0-0.65"), W, W}), pass(3, {keys("left 0-0.45, left 0.6-0.9, shift 0-0.45, shift 0.6-0.9"), W, W})});
        note(g);
        bool on = true;
        for (const auto& x : g) {
            const auto& r = x.r[4];
            tell("", x, 4);
            on &= !x.crashed && r.twist > 1 && x.r.size() > 6 && x.r[5].id == (r.came > 0 ? SkillId::BackHandspring : SkillId::Whip);
        }
        check(on, "... and after a twisting one that he lands the pass goes on, too");
    }
    // Keys tapped as fast as fingers can: he never turns faster than with the key held.
    // (With Shift down every tap on Left once gave him the push of a twisting tuck
    // anew: three somersaults a second, and a clean triple with four twists.)
    {
        auto tapped = [](const char* key, double every, double part, double from, double to = 1.6) {   // (down for that part of every so many seconds)
            std::string k;
            for (double t = from; t < to; t += every) { char b[64]; std::snprintf(b, sizeof b, "%s%s %.3f-%.3f", k.empty() ? "" : ", ", key, std::max(0.0, t), t + part * every); k += b; }
            return k;
        };
        std::vector<std::vector<El>> jobs;
        std::vector<std::string> how;
        auto add = [&](const std::string& k) { how.push_back(k); jobs.push_back(pass(6, {keys(k), END})); };
        for (const auto& [every, part] : {std::pair{0.1, 0.5}, std::pair{0.14, 0.35}, std::pair{0.2, 0.65}}) {
            add("shift 0-9, " + tapped("left", every, part, 0));
            add(tapped("left", every, part, 0) + ", " + tapped("shift", every, part, 0));
            add(tapped("left", every, part, 0) + ", " + tapped("shift", every, part, 0.5 * every));
            add("left 0-9, " + tapped("shift", every, part, 0));
            add("shift 0-9, " + tapped("up", every, part, 0));
            add(tapped("left", every, part, 0) + ", " + tapped("up", every, part, 0.5 * every));
            add("left 0-9, " + tapped("down", every, part, 0));
            add("shift 0-9, " + tapped("left", every, part, 0) + ", " + tapped("up", every, part, 0.75 * every));
        }
        const size_t last = jobs.size();
        for (double every : {0.08, 0.12, 0.2}) { how.push_back("shift 0-1.2, " + tapped("left", every, 0.5, 0, 1.2)); jobs.push_back(pass(3, {keys(how.back()), W, W})); }
        const auto f = flyAll(jobs);
        note(f);
        double fast = 0, back = 0;
        int three = 0, four = 0;
        for (size_t i = 0; i < f.size(); ++i) {
            const auto& r = f[i].r[i < last ? 7 : 4];
            // (with Left down all along a third one is a full-full-full, but not a clean one)
            const bool gift = skillSomersaults(r.id) == 3 && r.twist > 0.5 && !f[i].crashed && (r.came == 0 || how[i].rfind("left 0-9", 0) != 0), more = i >= last && skillSomersaults(r.id) == 2 && r.twist > 3.5;
            if (f[i].spin > 2.8 || f[i].back > 0.2 || gift || more) std::printf("     %.60s ..: %.2f somersaults/s, %.2f back, %s %+d\n", how[i].c_str(), f[i].spin, f[i].back, saltoName(r).c_str(), r.came);
            fast = std::max(fast, f[i].spin);
            back = std::max(back, f[i].back);
            three += gift;
            four += more;
        }
        std::printf("     keys tapped fast, %zu ways: at most %.2f somersaults/s, and %.2f back before he lands\n", how.size(), fast, back);
        check(fast < 2.8, "keys tapped fast: he turns no faster than in a triple with Left held");
        check(three == 0, "... and it makes no twisting triple");
        check(four == 0, "... nor four twists in a tucked double in the middle of a pass");
        check(back < 0.2, "... and tapped down to the floor he doesn't turn back in the air");
    }
    // what the screen says he gets for letting go now is what he gets
    {
        std::vector<std::vector<El>> jobs;
        std::vector<int> at;
        for (int w : {1, 3, 5}) for (const char* k : {"up 0-%.2f", "left 0-%.2f", "left 0-%.2f, down 0-%.2f", "shift 0-%.2f", "up 0-%.2f, shift 0-0.3", "up 0-0.5, shift 0-%.2f"}) for (double t = 0.2; t < 1.06; t += 0.12) {
            char b[80]; std::snprintf(b, sizeof b, k, t, t);
            jobs.push_back(pass(w, {keys(b), W, W})); at.push_back(w + 1);
        }
        // (before the mat a tap of Shift is only a half twist)
        for (int w : {1, 3}) for (double from : {0.05, 0.35}) for (double t : {0.06, 0.1, 0.12, 0.15, 0.25}) {
            char b[80]; std::snprintf(b, sizeof b, from > 0.3 ? "left 0-0.25, shift %.2f-%.2f" : "shift %.2f-%.2f", from, from + t);
            jobs.push_back(pass(w, {keys(b), END})); at.push_back(w + 1);
        }
        const auto f = flyAll(jobs);
        note(f);
        int right = 0, names = 0;
        for (size_t i = 0; i < f.size(); ++i) {
            const auto& r = f[i].r[at[i]];
            const bool falls = f[i].crashed && (int)f[i].r.size() == at[i] + 2, same = f[i].said.came == r.came && f[i].said.falls == falls && std::fabs(f[i].said.twistTo - std::fabs(r.twist)) < 0.03, name = f[i].said.name == saltoName(r);
            right += same; names += name;
            if (!same || !name) std::printf("     %s after %d whips: said %s%+d%s %.1f twists, was %s%+d%s %.2f\n", jobs[i][at[i] - 1].keys.c_str(), at[i] - 1, f[i].said.name.c_str(), f[i].said.came, f[i].said.falls ? " a fall" : "", f[i].said.twistTo, saltoName(r).c_str(), r.came, falls ? " a fall" : "", r.twist);
        }
        std::printf("     %d of %zu as said just before, %d with the same name\n", right, f.size(), names);
        check(right >= (int)f.size() * 97 / 100 && names >= (int)f.size() * 95 / 100, "the screen says beforehand what he gets");
    }
    // Shift never let go: the arms open by themselves in time for the landing
    {
        std::vector<std::vector<El>> jobs;
        for (int w : {0, 1, 2, 3, 4, 5, 7}) for (const char* k : {"shift 0-9", "shift 0.2-9", "up 0-0.5, shift 0-9", "up 0-0.8, shift 0-9", "left 0-0.6, shift 0.3-9"}) for (const El& e : {W, END}) jobs.push_back(pass(w, {keys(k), e}));
        const auto f = flyAll(jobs);
        note(f);
        int falls = 0, odd = 0;
        for (size_t i = 0; i < f.size(); ++i) { const auto& r = f[i].r[std::vector<int>{0, 1, 2, 3, 4, 5, 7}[i / 10] + 1]; falls += f[i].crashed; odd += std::fabs(r.twist - std::round(r.twist)) > 0.03; }
        std::printf("     Shift never let go: %d falls of %zu\n", falls, f.size());
        check(falls <= 4 && odd == 0, "Shift held to the end: whole twists, and he lands");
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
            const bool strange = !w.finished || (w.crashed && w.why != "came down short" && w.why != "over-rotated") || w.joint > 3000 || w.jump > 0.2 || w.under > 0.05;
            odd += strange;
            if (strange) std::printf("     seed %u: finished %d, %s, joint %.0f deg/s (%s), a jerk of %.3f deg, %.3f m under the floor: %s\n", w.seed, w.finished, w.why.c_str(), w.joint, w.where.c_str(), w.jump, w.under, w.skills.c_str());
            fast = std::max(fast, w.joint); step = std::max(step, w.jump);
            feet.add(w.feet);
        }
        std::printf("     %zu passes with keys at random, %d saltos, %d falls; fastest joint %.0f deg/s, largest jerk %.3f deg\n", wild.size(), saltos, falls, fast, step);
        check(ended == (int)wild.size() && odd == 0, "keys pressed at random: every pass ends on the feet or in a fall that belongs to it");
        check(whole == saltos, "... and every twist ends on a half or a whole turn");
        double wrong = 0, cross = 0, slide = 0;
        int low = 0;
        for (const auto& w : wild) {
            wrong = std::max(wrong, w.wrong); cross = std::max(cross, w.cross);
            if (w.why == "came down short") { ++low; slide += w.slide; }
        }
        std::printf("     %d of the falls onto hands and knees: the hands slide %.2f m on average, the feet %.3f m past each other at most; knees and elbows %.1f deg past straight at most\n", low, slide / std::max(1, low), cross, wrong);
        check(wrong < 2, "... no knee and no elbow bends the wrong way");
        check(low > 50 && slide < 0.15 * low && cross < 0.03, "... and short, his hands stay about where he puts them and his legs don't cross");
    }
    std::printf("     fastest joint in the air %.0f deg/s, largest jerk of the body %.3f deg in 0.4 ms, slowest key %.1f ms\n", joint, jump, slowest);
    check(joint < kJoint && jump < kJump, "no joint jerks and the body never jumps");
    check(slowest < 60, "a key is worked out within a few pictures");
    std::printf("     his feet as they are drawn, %d landings: ankles at %.0f deg or straighter in the air, the sole at %.0f deg or steeper as he comes down, ankles bent %.0f deg at most and no faster than %.0f deg/s\n", feet.landings, feet.point, feet.hang, feet.bent, feet.fast);
    check(feet.point < -40, "his feet are pointed in the air, over the hands too");
    check(feet.landings > 4000 && feet.hang < -15 && feet.late < 0.5, "his feet hang until the toes touch, and he is on the whole foot soon after");
    check(feet.bent < 45 && feet.fast < kJoint, "... no ankle bends further than a person's, and none jerks");
    check(feet.same, "... nothing else is drawn in another place than it is, and nothing at all in the round-off");
    std::printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
