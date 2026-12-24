// The pass as a player drives it: every element is picked around the landing
// before it, well or badly timed. Checks that late picks are taken (and too late
// ones refused), that he turns and twists as often as the skill says, lands
// square, sticks when all was well timed, and comes down on hands and knees,
// not through the floor or on his head, when a big skill was mistimed.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <deque>
#include <initializer_list>
#include <string>
#include <thread>
#include <vector>
#include "tumble/skills.hpp"
using namespace tumble;

struct Play {
    std::vector<SkillId> before;   // after the round-off, picked in good time
    SkillId last;                  // picked at `at`
    double at = -0.06;             // s after the touchdown before it (negative: before)
    double punch = 1.0;            // timing of that press: 1 perfect, 0.6 good, 0.2 early or late
    bool afterLanding = false;     // nothing was picked, so that touchdown is a landing (else a weak whip), as in the game after a salto
    double shift = -1;             // Shift goes down this long after he takes off for `last` (s; 0: before it; negative: not used)
    double letGo = 9;              // ... and is let go this long after the takeoff (9: held to the end)
    double dir = -1;               // which way a badly timed press goes: early (-1) or late (+1)
    bool brief = false;            // only until he has taken off for `last`, with a weak whip after it, as in the game
    double shiftLast = -1;         // Shift goes down this long before he lands `last` (s; negative: not used)
};

struct Result {
    bool taken = false, crashed = false, stuck = false, finished = false;
    std::string why;
    SkillId id = SkillId::Landing;   // the element it became
    double som = 0, twist = 0, yaw = 0, roll = 0;
    double twistBefore = 0;  // twists of the element before
    int done = 0;            // elements after the round-off
    double pelvisLow = 9;    // lowest pelvis after the last touchdown (m)
    double under = 0;        // how far a hand, knee, elbow, hip or the head was under the floor by then (m)
    double after = 0;        // s from the last touchdown to the end
    double arms = 0;         // fastest elbow or shoulder after the last touchdown, over 5 ms (deg/s)
    double back = 0;         // fastest turn against the twist (rad/s)
    double spin = 0;         // fastest turn about his long axis after Shift went down with shiftLast (rad/s)
    double hip = 0, knee = 0, shoulder = 0;   // fastest over 5 ms, from 0.15 s before the touchdown before `last` to 0.12 s after it (deg/s)
    double peak = 0;         // height of the COM in `last` (m)
    double in = 0, out = 0, slowest = 99, fastest = 0;   // speed along the track: coming down for `last`, leaving the floor for it, and in between (m/s)
};

static Result play(const Play& a) {
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    const int at = (int)a.before.size() + 1;
    Params good, press, weak;
    good["punch"] = 1.0; press["punch"] = a.punch; press["punchDir"] = a.dir; weak["punch"] = 0.2;
    for (int i = 1; i < at; ++i) pc.setElement(i, a.before[i - 1], good);
    if (!a.afterLanding) pc.setElement(at, SkillId::Whip, weak);
    Result r;
    bool pressed = false, filled = false;
    double touch = -1, land = -1, off = -1, turned = 0;
    bool shift = false, letGo = false;
    struct Moving { double t, hip, knee, shoulder; };
    std::vector<Moving> moving;
    std::deque<Pose> last, down;
    while (!pc.finished() && sim.state().t < 14) {
        pc.step(4e-4);
        const double t = sim.state().t;
        const int cur = pc.currentSkill();
        if (cur >= at && touch < 0) touch = t;
        if (touch < 0) r.in = sim.state().vcom.x;
        else if (cur == at && r.out == 0) {
            r.slowest = std::min(r.slowest, sim.state().vcom.x);
            r.fastest = std::max(r.fastest, sim.state().vcom.x);
            if ((int)pc.reports().size() > at && pc.reports()[at].tTakeoff > 0) r.out = sim.state().vcom.x;
        }
        if (a.brief) {
            if (touch >= 0 && pressed && !filled) filled = pc.setElement(at + 1, SkillId::Whip, weak);
            if (touch >= 0 && t - touch > 0.2) break;
        }
        if (cur >= at - 1 && (touch < 0 || t - touch < 0.12)) {
            Pose q;
            for (int j : {HipL, HipR, KneeL, KneeR, ShoulderL, ShoulderR}) q[j] = {sim.jointAngle(j, 0), sim.jointAngle(j, 1), sim.jointAngle(j, 2)};
            last.push_back(q);
            if (last.size() > 13) last.pop_front();
            auto speed = [&](int j) { return norm(last.back()[j] - last.front()[j]) / 0.0048 * 57.2958; };
            moving.push_back({t, std::max(speed(HipL), speed(HipR)), std::max(speed(KneeL), speed(KneeR)), std::max(speed(ShoulderL), speed(ShoulderR))});
        }
        if (a.shift >= 0 && cur == at && pressed) {
            if (off < 0 && !sim.inContact() && (int)pc.reports().size() > at && pc.reports()[at].tTakeoff > 0) { off = t; turned = pc.twistAngle(); }
            if (!shift && (a.shift == 0 || (off >= 0 && t - off >= a.shift))) { shift = true; pc.input(Input::TwistHold); }
            if (shift && !letGo && off >= 0 && t - off >= a.letGo) { letGo = true; pc.input(Input::TwistRelease); }
            if (off >= 0 && !sim.inContact()) { r.back = std::max(r.back, (turned - pc.twistAngle()) / 4e-4); turned = pc.twistAngle(); }
        }
        if (a.shiftLast >= 0 && cur == at && pressed && !pc.onFeet()) {
            const double was = turned;
            turned = pc.twistAngle();
            if (shift) r.spin = std::max(r.spin, std::fabs(turned - was) / 4e-4);
            else if (pc.timeToLanding() <= a.shiftLast) { shift = true; pc.input(Input::TwistHold); }
        }
        if (!pressed) {
            if (touch >= 0 ? t - touch >= a.at : a.at < 0 && cur == at - 1 && !pc.onFeet() && pc.timeToLanding() <= -a.at) {
                pressed = true;
                r.taken = pc.canChoose(at) && pc.setElement(at, a.last, press);
            }
        }
        if (pressed && r.taken && cur == at + 1) {
            if (land < 0) land = t;
            const auto k = sim.kinematics();
            r.pelvisLow = std::min(r.pelvisLow, k.origin[0].z);
            Pose q;
            for (int j : {ElbowL, ElbowR, ShoulderL, ShoulderR}) q[j] = {sim.jointAngle(j, 0), sim.jointAngle(j, 1), 0};
            down.push_back(q);
            if (down.size() > 13) down.pop_front();
            for (int j : {ElbowL, ElbowR, ShoulderL, ShoulderR}) r.arms = std::max(r.arms, norm(down.back()[j] - down.front()[j]) / 0.0048 * 57.2958);
            for (int s : std::initializer_list<int>{Head, ElbowL, ElbowR, HandL, HandR, KneeL, KneeR, HipL, HipR}) r.under = std::max(r.under, -k.origin[s].z);
        }
    }
    for (const auto& m : moving)
        if (m.t > touch - 0.15) { r.hip = std::max(r.hip, m.hip); r.knee = std::max(r.knee, m.knee); r.shoulder = std::max(r.shoulder, m.shoulder); }
    r.finished = pc.finished();
    r.crashed = pc.crashed();
    r.why = pc.crashReason();
    r.stuck = !r.crashed && pc.reports().back().stuck;
    r.after = land < 0 ? 0 : sim.state().t - land;
    for (const auto& rep : pc.reports()) r.done += rep.id != SkillId::RoundOff && rep.id != SkillId::Landing;
    if ((int)pc.reports().size() >= at) r.twistBefore = pc.reports()[at - 1].twist;
    if ((int)pc.reports().size() > at) {
        const auto& rep = pc.reports()[at];
        r.id = rep.id; r.som = rep.somersault; r.twist = rep.twist; r.yaw = rep.yawLand; r.roll = rep.rollLand; r.peak = rep.peakCom;
    }
    return r;
}

static std::vector<Result> playAll(const std::vector<Play>& jobs) {
    std::vector<Result> out(jobs.size());
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    const unsigned n = std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
    for (unsigned i = 0; i < n; ++i) pool.emplace_back([&] { for (size_t j; (j = next++) < jobs.size();) out[j] = play(jobs[j]); });
    for (auto& t : pool) t.join();
    return out;
}

// The end of a pass without a salto: a whip or a handspring onto the mat. That it is the last one he learns
// `lead` s before he lands it.
struct MatEnd {
    SkillId last; bool good = true; double lead = 9; std::vector<SkillId> before = {SkillId::Whip, SkillId::Whip};
    bool taken = false, finished = false, crashed = false, stuck = false;
    double off = -1, down = -1;   // the jump out of it: feet off the floor and on it again (s after the touchdown)
    double top = 0;               // height of the COM in it (m)
    double slide = 0;             // how far a foot moves while it stands on the floor (m; not the one that steps after a missed one)
    double joint = 0;             // fastest joint, over 5 ms (deg/s)
};
static void endOnMat(MatEnd& e) {
    Body body; Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.reset(6.5);
    Params good, weak;
    good["punch"] = 1.0; weak["punch"] = 0.2; weak["punchDir"] = 1.0;
    int at = 1;
    for (SkillId id : e.before) pc.setElement(at++, id, good);
    pc.setElement(at++, e.last, e.good ? good : weak);
    pc.setElement(at, SkillId::Whip, weak);   // (what the game plans)
    double t0 = -1;
    Vec3 put[2];
    bool down[2] = {false, false};
    double moved[2] = {0, 0};
    std::deque<Pose> past;
    const std::vector<int> joints = {Lumbar, Thoracic, HipL, KneeL, AnkleL, HipR, KneeR, AnkleR, ShoulderL, ShoulderR};
    while (!pc.finished() && sim.state().t < 14) {
        pc.step(4e-4);
        const double t = sim.state().t;
        if (!e.taken && pc.currentSkill() == at - 1 && !pc.onFeet() && pc.timeToLanding() < e.lead) e.taken = pc.setElement(at, SkillId::Landing);
        if (pc.currentSkill() != at) continue;
        const auto k = sim.kinematics();
        if (t0 < 0) t0 = t;
        double low = 9;
        Vec3 ball[2];
        for (size_t i = 0; i < body.contacts().size(); ++i) {
            const auto& c = body.contacts()[i];
            low = std::min(low, k.cp[i].z);
            if (c.name.rfind("ball", 0) == 0) ball[c.seg == FootR] = k.cp[i];
        }
        if (e.off < 0 && low > 0.02) e.off = t - t0;
        if (e.off >= 0 && e.down < 0 && low < 0.0) e.down = t - t0;
        e.top = std::max(e.top, sim.state().com.z);
        const double on = e.off < 0 ? t - t0 : e.down < 0 ? -1 : t - t0 - e.down;   // on the floor since
        for (int i : {0, 1}) {
            if (on < 0) down[i] = false;
            else if (!down[i] && ball[i].z < -0.002) { down[i] = true; put[i] = ball[i]; }
            if (down[i] && ball[i].z < (e.off < 0 ? -0.002 : 0.005)) {
                const double m = std::hypot(ball[i].x - put[i].x, ball[i].y - put[i].y);
                if (e.good || on < 0.1) e.slide = std::max(e.slide, m);
                else if (on < 0.55) moved[i] = std::max(moved[i], m);   // (one foot steps, the other stands until that one has caught him)
            }
        }
        Pose q;
        for (int j : joints) q[j] = {sim.jointAngle(j, 0), sim.jointAngle(j, 1), sim.jointAngle(j, 2)};
        past.push_back(q);
        if (past.size() > 13) past.pop_front();
        for (int j : joints) e.joint = std::max(e.joint, norm(past.back()[j] - past.front()[j]) / 0.0048 * 57.2958);
    }
    e.slide = std::max(e.slide, std::min(moved[0], moved[1]));
    e.finished = pc.finished(); e.crashed = pc.crashed(); e.stuck = !e.crashed && pc.reports().back().stuck;
}

struct Salto { SkillId id; int somersaults; double twists; };
static const std::vector<Salto> kSaltos = {
    {SkillId::BackTuck, 1, 0}, {SkillId::BackPike, 1, 0}, {SkillId::BackLayout, 1, 0}, {SkillId::HalfTwist, 1, 0.5}, {SkillId::FullTwist, 1, 1},
    {SkillId::OneHalfTwist, 1, 1.5}, {SkillId::DoubleFull, 1, 2}, {SkillId::DoubleBackTuck, 2, 0}, {SkillId::FullInTuck, 2, 1}, {SkillId::FullOutTuck, 2, 1},
    {SkillId::FullFullTuck, 2, 2}, {SkillId::DoubleLayout, 2, 0}, {SkillId::FullFullLayout, 2, 2}, {SkillId::Miller, 2, 3}, {SkillId::TripleBackTuck, 3, 0},
    {SkillId::FullInLayout, 2, 1}, {SkillId::FullOutLayout, 2, 1}};

int main() {
    int fails = 0;
    auto check = [&](bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str()); fails += !ok; };
    const std::vector<SkillId> run = {SkillId::Whip, SkillId::Whip};

    // every salto after two whips and after another salto, picked 0.06 s before and 0.03 s after the touchdown
    {
        std::vector<Play> jobs; std::vector<std::pair<const Salto*, std::string>> name;
        for (const auto& s : kSaltos)
            for (bool salto : {false, true})
                for (double at : {-0.06, 0.03}) {
                    if (salto && at > 0) continue;
                    auto b = run; if (salto) b.push_back(SkillId::BackTuck);
                    jobs.push_back({b, s.id, at});
                    name.push_back({&s, std::string(skillName(s.id)) + (salto ? " after a tuck, " : " after two whips, ") + (at < 0 ? "0.06 s before" : "0.03 s after")});
                }
        const auto res = playAll(jobs);
        int taken = 0, count = 0, square = 0, stuck = 0, floor = 0;
        for (size_t i = 0; i < res.size(); ++i) {
            const auto& r = res[i]; const Salto& s = *name[i].first;
            const bool half = std::fmod(s.twists, 1.0) != 0;
            const bool okCount = std::lround(r.som) == s.somersaults && std::fabs(r.twist - s.twists) < 0.1;
            // (a half and a 1 1/2 land facing the other way)
            const double yaw = std::fabs(std::remainder(r.yaw - (half ? 180.0 : 0.0), 360.0));
            const bool okSquare = yaw < 8 && std::fabs(r.roll) < 8;
            taken += r.taken; count += okCount; square += okSquare; stuck += r.stuck; floor += r.under < 0.03;
            if (!r.taken || !okCount || !okSquare || !r.stuck || r.under >= 0.03)
                std::printf("     %-45s taken %d somersaults %.2f twists %.2f yaw %.1f roll %.1f stuck %d %s under the floor %.3f m\n", name[i].second.c_str(), r.taken, r.som, r.twist, r.yaw, r.roll, r.stuck, r.why.c_str(), r.under);
        }
        const int n = (int)res.size();
        check(taken == n, std::to_string(kSaltos.size()) + " saltos picked at the landing: all taken");
        check(count == n, "... as many somersaults and twists as the skill says");
        check(square == n, "... land square to the track");
        check(stuck == n, "... stuck with well-timed presses");
        check(floor == n, "... nothing but the feet goes under the floor");
    }
    // he comes in to stand, as nothing is picked yet, and is sent on into a whip or a salto at the last moment
    {
        std::vector<Play> jobs; std::vector<std::pair<const Salto*, SkillId>> what;
        for (const auto& s : kSaltos)
            if (std::fmod(s.twists, 1.0) == 0)   // (a half and a 1 1/2 end the pass)
                for (SkillId next : {SkillId::Whip, SkillId::DoubleBackTuck}) {
                    auto b = run; b.push_back(s.id);
                    jobs.push_back({b, next, -0.06, 1.0, true});
                    what.push_back({&s, next});
                }
        const auto res = playAll(jobs);
        int good = 0;
        for (size_t i = 0; i < res.size(); ++i) {
            const auto& r = res[i]; const Salto& s = *what[i].first;
            const bool ok = r.taken && r.done == 4 && !r.crashed && std::fabs(r.twistBefore - s.twists) < 0.15 && (what[i].second == SkillId::Whip || r.stuck);
            good += ok;
            if (!ok) std::printf("     %s, then %s: taken %d, %d elements, %.2f twists in the first, stuck %d %s\n", skillName(s.id), skillName(what[i].second), r.taken, r.done, r.twistBefore, r.stuck, r.why.c_str());
        }
        check(good == (int)res.size(), "picked 0.06 s before the landing of a salto: the pass goes on, that salto still counts as itself");
    }
    // no joint goes faster than a gymnast can, however late he learns what is next
    {
        std::vector<Play> jobs;
        for (const auto& s : kSaltos)
            if (std::fmod(s.twists, 1.0) == 0)
                for (SkillId next : {SkillId::Whip, SkillId::BackLayout})
                    for (double at : {-0.25, -0.1, -0.06, -0.02}) {
                        Play a{run, next, at, 1.0, true};
                        a.before.push_back(s.id);
                        a.brief = true;
                        jobs.push_back(a);
                    }
        const auto res = playAll(jobs);
        int calm = 0;
        for (size_t i = 0; i < res.size(); ++i) {
            const auto& r = res[i];
            const bool ok = r.taken && r.hip < 1300 && r.knee < 1500 && r.shoulder < 1900;
            calm += ok;
            if (!ok) std::printf("     %s, then %s picked %.2f s before the landing: hip %.0f, knee %.0f, shoulder %.0f deg/s\n", skillName(jobs[i].before.back()), skillName(jobs[i].last), -jobs[i].at, r.hip, r.knee, r.shoulder);
        }
        check(calm == (int)res.size(), "picked 0.25 to 0.02 s before a landing: he isn't folded or stretched in one picture");
    }
    // ... and he goes over his feet evenly, neither pulled along nor stopping on them
    {
        using S = SkillId;
        const std::vector<double> when = {-0.25, -0.06, -0.02, 0.005, 0.03, 0.044};
        std::vector<Play> jobs;
        for (S from : {S::Whip, S::BackLayout, S::DoubleBackTuck, S::DoubleLayout, S::Miller})
            for (S to : {S::Whip, S::BackTuck, S::DoubleLayout, S::FullOutTuck, S::FullFullTuck, S::TripleBackTuck})
                for (double at : when) {
                    Play a{run, to, at};
                    a.before.push_back(from);
                    a.brief = true;
                    jobs.push_back(a);
                }
        const auto res = playAll(jobs);
        int even = 0, calm = 0;
        for (size_t i = 0; i < res.size(); ++i) {
            const auto &r = res[i], &early = res[i - i % when.size()];
            const bool e = r.taken && r.slowest > 0.4 * std::min(r.in, r.out) && r.fastest < 1.6 * std::max(r.in, r.out);
            const bool c = r.taken && r.hip < std::max(1100.0, 1.5 * early.hip) && r.knee < std::max(1700.0, 1.5 * early.knee) && r.shoulder < std::max(1750.0, 1.5 * early.shoulder);
            even += e; calm += c;
            if (!e || !c) std::printf("     %s, then %s picked %.3f s %s the landing: comes in at %.2f m/s, %.2f to %.2f over his feet, leaves at %.2f; hip %.0f, knee %.0f, shoulder %.0f deg/s\n", skillName(jobs[i].before.back()), skillName(jobs[i].last),
                                      std::fabs(jobs[i].at), jobs[i].at < 0 ? "before" : "after", r.in, r.slowest, r.fastest, r.out, r.hip, r.knee, r.shoulder);
        }
        check(even == (int)res.size(), "picked 0.25 s before to 0.044 s after a landing, " + std::to_string(res.size() / when.size()) + " pairs: he goes over his feet evenly");
        check(calm == (int)res.size(), "... and no joint goes much faster than when he knows it early");
    }
    // a big skill in the middle spends speed
    {
        using S = SkillId;
        const auto r = playAll({{{S::Whip, S::Whip, S::Whip, S::Whip}, S::DoubleBackTuck, -0.2}, {{S::Whip, S::Whip, S::DoubleLayout}, S::DoubleBackTuck, -0.2},
                                {{S::Whip, S::Whip, S::DoubleLayout}, S::TripleBackTuck, -0.2}, {{S::Whip, S::Whip, S::FullInLayout}, S::TripleBackTuck, -0.2}, {{S::Whip, S::Whip, S::FullOutLayout}, S::TripleBackTuck, -0.2}});
        check(r[0].peak > r[1].peak + 0.1, "a double back after four whips goes higher than after two whips and a double straight");
        // (the game plans a weak whip after every element right at its touchdown)
        double along[2];
        for (int go : {0, 1}) {
            Body body; Simulator sim(body);
            PassController pc(sim, {S::RoundOff, S::Whip, S::Whip, S::DoubleLayout});
            pc.reset(5.4);
            Params weak; weak["punch"] = 0.2; weak["punchDir"] = 1.0;
            bool set = false;
            while ((int)pc.reports().size() < 5 && !pc.finished()) {
                pc.step(4e-4);
                if (go && !set && pc.currentSkill() == 3) set = pc.setElement(4, S::Whip, weak);
            }
            along[go] = pc.reports()[3].vTakeoff.x;
        }
        check(along[1] > along[0] + 0.5 && along[1] > 3.0 && along[1] < 4.0, "a double straight he goes on from travels faster than a last one");
        check(std::fabs(r[2].peak - r[3].peak) < 0.05 && std::fabs(r[2].peak - r[4].peak) < 0.05, "a triple goes as high after a straight full-in or full-out as after a double straight");
    }
    // how late a pick still counts
    {
        const auto r = playAll({{run, SkillId::DoubleBackTuck, 0.07}, {run, SkillId::DoubleBackTuck, 0.095},
                                {{SkillId::Whip, SkillId::BackTuck}, SkillId::BackLayout, 0.07, 1.0, true}, {{SkillId::Whip, SkillId::BackTuck}, SkillId::BackLayout, 0.10, 1.0, true}});
        check(r[0].taken && r[0].stuck, "a double back picked 0.07 s into the contact is done");
        check(!r[1].taken && r[1].finished, "picked 0.095 s into it is too late: the pass goes on without it");
        check(r[2].taken && !r[2].crashed, "a layout picked 0.07 s after he landed a tuck is done");
        check(!r[3].taken && r[3].stuck, "picked 0.10 s after it is too late: he stays standing");
    }
    // out of a back handspring, picked anywhere in it: over the hands he is still on his way to the landing
    {
        using S = SkillId;
        const std::vector<double> when = {-0.4, -0.25, -0.15, -0.08, -0.03, 0.03};
        std::vector<Play> jobs;
        for (S to : {S::BackTuck, S::BackLayout, S::FullTwist, S::DoubleLayout, S::TripleBackTuck})
            for (double at : when) jobs.push_back({{S::Whip, S::Whip, S::BackHandspring}, to, at});
        const auto res = playAll(jobs);
        int good = 0;
        for (size_t i = 0; i < res.size(); ++i) {
            const auto &r = res[i], &early = res[i - i % when.size()];
            const bool ok = r.taken && r.stuck && std::fabs(r.peak - early.peak) < 0.2 && r.hip < 1300 && r.knee < 1800 && r.shoulder < 2000;
            good += ok;
            if (!ok) std::printf("     %s picked %.2f s %s the landing of a handspring: taken %d, stuck %d %s, %.2f m high (picked early: %.2f); hip %.0f, knee %.0f, shoulder %.0f deg/s\n", skillName(jobs[i].last), std::fabs(jobs[i].at), jobs[i].at < 0 ? "before" : "after",
                                 r.taken, r.stuck, r.why.c_str(), r.peak, early.peak, r.hip, r.knee, r.shoulder);
        }
        check(good == (int)res.size(), "a salto picked anywhere in the back handspring before it: done, stuck, and as high as when he knew it early");
        // (round-off, whip, handspring, layout in the reference video: 1.1 s in the air)
        std::printf("     a layout after a handspring is %.2f m high\n", res[when.size()].peak);
        check(res[when.size()].peak > 2.0, "... a layout as high as after a whip");
        const auto slow = playAll({{{S::Whip, S::BackTuck, S::BackHandspring}, S::FullFullLayout, -0.06}, {{S::Whip, S::BackTuck, S::BackHandspring}, S::Miller, -0.06}, {{S::Whip, S::BackTuck, S::BackHandspring}, S::TripleBackTuck, -0.06}});
        check(slow[0].stuck && slow[1].stuck && slow[2].stuck, "... and with little speed left, after a tuck and a handspring, the big ones still go round");
    }
    // the time to the next landing is right all along, over the hands too
    {
        using S = SkillId;
        Params good; good["punch"] = 1.0;
        const std::vector<S> pass = {S::RoundOff, S::Whip, S::BackHandspring, S::Whip, S::BackLayout, S::Whip, S::DoubleBackTuck, S::Landing};
        Body body; Simulator sim(body);
        PassController pc(sim, pass, std::vector<Params>(pass.size(), good));
        pc.reset(6.0);
        std::vector<std::pair<double, double>> said;   // when, what
        double worst = 0; int landings = 0;
        while (!pc.finished()) {
            pc.step(4e-4);
            const double t = sim.state().t;
            if (!pc.onFeet()) { said.push_back({t, pc.timeToLanding()}); continue; }
            landings += !said.empty();
            for (const auto& w : said) if (t - w.first < 0.4) worst = std::max(worst, std::fabs(w.first + w.second - t));
            said.clear();
        }
        std::printf("     at most %.3f s off in the last 0.4 s before %d landings\n", worst, landings);
        check(landings == 7 && worst < 0.03, "the time to the next landing is known from 0.4 s before it");
    }
    // Shift in the last moment, for the next skill: too late to turn him in this one
    {
        using S = SkillId;
        std::vector<Play> jobs;
        for (S s : {S::BackLayout, S::FullTwist, S::DoubleBackTuck, S::DoubleLayout, S::FullFullLayout})
            for (double lead : {0.12, 0.08, 0.055, 0.03}) { Play a{run, s, -0.06}; a.shiftLast = lead; jobs.push_back(a); }
        const auto res = playAll(jobs);
        int calm = 0;
        for (size_t i = 0; i < res.size(); ++i) {
            const auto& r = res[i];
            const bool ok = r.stuck && std::fabs(r.twist - skillTwists(jobs[i].last)) < 0.05 && r.spin < 12;
            calm += ok;
            if (!ok) std::printf("     %s, Shift %.3f s before the landing: %.2f twists, turns at up to %.0f rad/s, stuck %d %s\n", skillName(jobs[i].last), jobs[i].shiftLast, r.twist, r.spin, r.stuck, r.why.c_str());
        }
        check(calm == (int)res.size(), "Shift pressed 0.12 to 0.03 s before a landing doesn't spin him around in it");
    }
    // over-rotated out of a double he has to do a back handspring: a pick is for the element after it
    {
        using S = SkillId;
        Params good, late; good["punch"] = 1.0; late["punch"] = 0.2; late["punchDir"] = 1.0;
        Body body; Simulator sim(body);
        PassController pc(sim, {S::RoundOff});
        pc.reset(6.5);
        for (int i : {1, 2, 3}) pc.setElement(i, S::Whip, good);
        pc.setElement(4, S::DoubleBackTuck, late);
        pc.setElement(5, S::Whip, good);
        bool forced = false, refused = false, after = false;
        while (!pc.finished()) {
            pc.step(4e-4);
            if (!after && pc.currentSkill() == 4 && !pc.onFeet() && pc.timeToLanding() < 0.1) {
                forced = pc.forcedHandspring(5);
                refused = !pc.canChoose(5) && !pc.setElement(5, S::BackLayout, good);
                after = pc.setElement(6, S::BackLayout, good);
            }
        }
        const auto& rep = pc.reports();
        check(forced && refused, "over-rotated out of a double: no way around the back handspring");
        check(after && rep.size() > 6 && rep[5].id == S::BackHandspring && rep[6].id == S::BackLayout && !pc.crashed(), "... and a layout picked there comes after it");
    }
    // Shift held: he twists as long as it is down, and always ends on a half turn (in a double on a whole one)
    {
        struct Set { SkillId id; double least; };
        std::vector<Play> jobs; std::vector<double> least;
        const std::vector<double> single = {0.05, 0.12, 0.2, 0.28, 0.36, 0.44, 0.52, 0.6, 9}, twice = {0.05, 0.2, 0.34, 0.5, 0.68, 9};
        for (const Set& s : {Set{SkillId::FullTwist, 1}, Set{SkillId::BackLayout, 0.5}, Set{SkillId::DoubleLayout, 1}, Set{SkillId::FullFullLayout, 2}, Set{SkillId::DoubleBackTuck, 1}})
            for (double down : {0.0, 0.15, 0.3})
                for (double h : skillSomersaults(s.id) == 1 ? single : twice) { jobs.push_back({run, s.id, -0.06, 1.0, false, down, h > 5 ? h : down + h}); least.push_back(h == 0.05 ? s.least : 0); }
        const auto res = playAll(jobs);
        int good = 0, more = 0, turns = 0, named = 0;
        double before = 0;
        for (size_t i = 0; i < res.size(); ++i) {
            const auto& r = res[i];
            const double saltos = skillSomersaults(jobs[i].last), part = saltos > 1 ? 1 : 2, n = std::round(r.twist * part) / part;
            const double yaw = std::fabs(std::remainder(r.yaw - (std::fmod(n, 1.0) != 0 ? 180.0 : 0.0), 360.0));
            const bool ok = std::fabs(r.twist - n) < 0.05 && yaw < 8 && std::fabs(r.roll) < 8 && r.stuck && std::lround(r.som) == saltos && r.under < 0.03;
            const bool rising = least[i] > 0 ? n == least[i] : n >= before && !(jobs[i].letGo > 5 && std::fmod(n, 1.0) != 0);
            const bool name = skillTwists(r.id) == n && skillSomersaults(r.id) == saltos;
            good += ok; more += rising; turns += r.back < 0.5; named += name;
            if (!ok || !rising || r.back >= 0.5 || !name)
                std::printf("     %s, Shift %.2f s after the takeoff to %.2f: %s, twists %.2f (before %.1f) somersaults %.2f yaw %.1f roll %.1f stuck %d %s, back at %.1f rad/s\n", skillName(jobs[i].last), jobs[i].shift, jobs[i].letGo, skillName(r.id), r.twist, before, r.som, r.yaw, r.roll, r.stuck, r.why.c_str(), r.back);
            before = n;
        }
        const int n = (int)res.size();
        check(good == n, "Shift held for any time in a layout, a full twist or a double: ends on a half or whole twist (a double on a whole one), square and stuck");
        check(more == n, "... the longer it is held the more he twists; tapped it is the number that was picked, or the least there is; held to the end it is whole twists");
        check(turns == n, "... and he never turns back");
        check(named == n, "... and it counts as the skill he did");
        const auto late = playAll({{run, SkillId::BackLayout, -0.06, 1.0, false, 0.75, 9}, {run, SkillId::FullTwist, -0.06, 1.0, false, 0.75, 9}, {run, SkillId::DoubleLayout, -0.06, 1.0, false, 0.85, 9},
                                   {run, SkillId::DoubleLayout, -0.06, 1.0, false, 0.45, 9}, {run, SkillId::DoubleBackTuck, -0.06, 1.0, false, 0.45, 0.6}, {run, SkillId::DoubleLayout, -0.06, 1.0, false, 0.05, 0.1}, {run, SkillId::DoubleBackTuck, -0.06, 1.0, false, 0.05, 0.1}});
        check(late[0].stuck && std::fabs(late[0].twist) < 0.05 && late[1].stuck && std::fabs(late[1].twist - 1) < 0.05 && late[2].stuck && std::fabs(late[2].twist) < 0.05, "Shift pressed just before the landing (for the next one) leaves this one as it is");
        check(late[3].id == SkillId::FullOutLayout && late[4].id == SkillId::FullOutTuck, "Shift late in a double: a full-out");
        check(late[5].id == SkillId::FullInLayout && late[6].id == SkillId::FullInTuck, "... and tapped early: a full-in");
    }
    // the pass ends with a whip or a handspring onto the mat: he jumps out of it
    {
        std::vector<MatEnd> ends;
        for (SkillId last : {SkillId::Whip, SkillId::BackHandspring})
            for (bool good : {true, false})
                for (double lead : {9.0, 0.25, 0.1, 0.02}) ends.push_back({last, good, lead});
        for (bool good : {true, false}) {
            ends.push_back({SkillId::Whip, good, 9, std::vector<SkillId>(6, SkillId::Whip)});
            ends.push_back({SkillId::Whip, good, 9, {SkillId::Whip, SkillId::BackTuck}});
            ends.push_back({SkillId::Whip, good, 9, {SkillId::Whip, SkillId::DoubleLayout}});
        }
        std::atomic<size_t> next{0};
        std::vector<std::thread> pool;
        for (int i = 0; i < 4; ++i) pool.emplace_back([&] { for (size_t j; (j = next++) < ends.size();) endOnMat(ends[j]); });
        for (auto& t : pool) t.join();
        int jumps = 0, graded = 0, clean = 0;
        double low = 9, high = 0;   // lowest jump out of a good one, highest out of a missed one after the same start
        for (const auto& e : ends) {
            const double air = e.down - e.off;
            const bool ok = e.taken && e.finished && !e.crashed && e.off > 0.1 && e.off < 0.25 && air > 0.45 && air < 0.85 && e.top > 1.3 && e.top < 1.8;
            jumps += ok; graded += e.stuck == e.good; clean += e.slide < 0.005 && e.joint < 2000;
            if (e.last == SkillId::Whip && e.before.size() == 2 && e.before[1] == SkillId::Whip) { if (e.good) low = std::min(low, e.top); else high = std::max(high, e.top); }
            if (!ok || e.stuck != e.good || e.slide >= 0.005 || e.joint >= 2000)
                std::printf("     %s %s, known %.2f s before, after %zu: taken %d, in the air %.2f to %.2f s, %.2f m high, feet slide %.3f m, fastest joint %.0f deg/s, stuck %d fell %d\n", e.good ? "good" : "missed", skillName(e.last), e.lead, e.before.size(), e.taken, e.off, e.down, e.top, e.slide, e.joint, e.stuck, e.crashed);
        }
        const int n = (int)ends.size();
        check(jumps == n, "a whip or a handspring onto the mat: he jumps straight up out of it and lands on his feet, however late he learns that it is the last");
        check(graded == n && low > high + 0.05, "... higher and stuck when it was well timed, with a step when it was missed");
        check(clean == n, "... his feet stay where he puts them down and no joint jerks");
    }
    // timing: singles get away with a step, a triple or Miller doesn't
    {
        const auto r = playAll({{run, SkillId::BackLayout, -0.06, 0.2}, {run, SkillId::DoubleBackTuck, -0.06, 0.6}, {run, SkillId::TripleBackTuck, -0.06, 0.2}, {run, SkillId::Miller, -0.06, 0.2},
                                {{SkillId::Whip, SkillId::Whip, SkillId::Whip, SkillId::Whip, SkillId::Whip}, SkillId::DoubleLayout, -0.06, 1.0}, {run, SkillId::BackTuck, -0.06, 1.0}});
        check(!r[0].crashed && !r[0].stuck, "a badly timed layout: a step");
        check(!r[1].crashed && !r[1].stuck, "a double back that is only well timed: a step");
        for (int i : {2, 3}) {
            std::printf("     %s: %s, %.2f s from the touchdown to the end, %.3f m under the floor\n", i == 2 ? "triple" : "Miller", r[i].why.c_str(), r[i].after, r[i].under);
            check(r[i].crashed && r[i].why == "came down short" && r[i].after > 1.5 && r[i].after < 2.3 && r[i].under < 0.03, i == 2 ? "a badly timed triple: down on hands and knees" : "a badly timed Miller: down on hands and knees");
        }
        std::printf("     arms at most %.0f and %.0f deg/s\n", r[2].arms, r[3].arms);
        check(r[2].arms < 2000 && r[3].arms < 2000, "... his arms give way, they don't snap");
        std::printf("     lowest hips: %.2f m after a double straight out of five whips, %.2f m after a tuck out of two\n", r[4].pelvisLow, r[5].pelvisLow);
        check(r[4].pelvisLow < r[5].pelvisLow - 0.05, "the harder he comes down, the deeper he goes");
    }
    // ... pressed late he turns too far: a step backward, and the hardest sit down and roll back
    {
        const std::vector<SkillId> fast(5, SkillId::Whip);
        const auto r = playAll({{run, SkillId::BackLayout, -0.06, 0.2, false, -1, 9, 1}, {fast, SkillId::DoubleBackTuck, -0.06, 0.2, false, -1, 9, 1}, {fast, SkillId::FullFullLayout, -0.06, 0.2, false, -1, 9, 1}, {fast, SkillId::Miller, -0.06, 0.2, false, -1, 9, 1}});
        check(!r[0].crashed && !r[0].stuck && !r[1].crashed && !r[1].stuck, "a layout and a double back pressed late: a step");
        for (int i : {2, 3}) {
            std::printf("     %s: %s, %.2f s from the touchdown to the end, hips down to %.2f m, %.3f m under the floor\n", i == 2 ? "full-full" : "Miller", r[i].why.c_str(), r[i].after, r[i].pelvisLow, r[i].under);
            check(r[i].crashed && r[i].why == "over-rotated" && r[i].after > 1.5 && r[i].after < 2.3 && r[i].pelvisLow < 0.25 && r[i].under < 0.03, i == 2 ? "a straight full-full pressed late: he sits down" : "a Miller pressed late: he sits down");
        }
    }
    std::printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
