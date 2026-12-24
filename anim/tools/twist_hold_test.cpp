// Hold-to-twist check on the engine alone: what a salto does when Shift is held in the air.
//
//   g++ -O2 -std=c++17 -I code/include anim/tools/twist_hold_test.cpp code/build/libtumble.a -o twist_hold_test
//   ./twist_hold_test hold(0|1) release_s [coach(0|1)] [skill] [press_s] [quiet(0|1)] [frames.json|-] [punch] [punchDir]
//
// Pass: round_off whip whip <skill> (default full_twist; in the environment WHIPS=n for n whips and WHIP_PUNCH=q
// for their timing grade, WEAK_LAST=1 for a missed last whip as the game fills it in; or PASS="round_off whip
// back_layout whip full_twist" for any pass, with REC_FROM=k to record from element k: frames.json then has an event
// e<index> at each element's touchdown, for looking at the hand-overs; ALL_PUNCH=1 gives every element the grade of
// a well-timed Space, as in the game's free play; PICK_LEAD=0.06 instead picks each element only that long before
// the touchdown it takes off from, which is how a player decides as he goes; GRADE="4:0.2:-1" then gives element 4
// a badly timed press, punch 0.2, early; AUTO_WHIP=1 sets a weak whip after every element as it begins, which is
// what a pick replaces in the game; SET="3:reach:3.75,4:reach:3.75" gives single elements a parameter of the
// engine, here how far two whips are to go, in every way of picking; ATHLETE=0.5 or ATHLETE="speed,strength,rotation,
// technique,style" says who is tumbling on engines that have Athlete, 0 a beginner and 1 world class, which is the
// default; SURFACE=air puts him on the air track on engines that have one). hold 0: the clip plays. hold 1: Input::TwistHold is given
// press_s after the takeoff (press_s < 0: before the feet leave, as the game does when Shift is already down) and
// Input::TwistRelease release_s after the takeoff. coach = PassController::twistSnap. Without quiet it prints the
// motor's shoulder and elbow angles every 1/60 s of the flight; the last line is the result. frames.json: the last
// element as the engine played it, in the clip format (120 per second), for tools/clipsheet.py and the renderer.
// punch (0..1) and punchDir (-1 early, +1 late) give the last element the timing grade of a badly timed Space, as
// the game does (Perfect 1, Good 0.6, Early or Late 0.2); a fall is played to its end and recorded too.
// The game itself: tumbling_game --live --free --seq "whip,whip,full" --script "1.40:shift:1,1.90:shift:0" --fps 0 --shots DIR
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <vector>
#include <cstring>
#include <string>
#include "tumble/skills.hpp"
#include "tumble/io.hpp"
using namespace tumble;
int main(int argc, char** argv) {
    // usage: twist_test hold(0|1) release_s [coach(0|1)] [skill] [press_s] [quiet(0|1)]
    //   press_s < 0: Shift is already down when the feet leave; otherwise it goes down press_s after takeoff
    const bool hold = argc > 1 && atoi(argv[1]);
    const double rel = argc > 2 ? atof(argv[2]) : 0.45;
    const bool snap = argc > 3 ? atoi(argv[3]) : true;
    SkillId sk = argc > 4 ? skillFromName(argv[4]) : SkillId::FullTwist;
    const double press = argc > 5 ? atof(argv[5]) : -1;
    const bool quiet = argc > 6 && atoi(argv[6]);
    const char* framesOut = argc > 7 && strcmp(argv[7], "-") ? argv[7] : nullptr;
    const double punch = argc > 8 ? atof(argv[8]) : -1, punchDir = argc > 9 ? atof(argv[9]) : -1;
    std::string fr; double t0 = -1, nextF = 0, tLand = -1; int nF = 0;
    Body body; Simulator sim(body);
    int whips = getenv("WHIPS") ? atoi(getenv("WHIPS")) : 2;      // whips before the skill (more whips = more speed)
    std::vector<SkillId> pass = {SkillId::RoundOff};
    for (int i = 0; i < whips; ++i) pass.push_back(SkillId::Whip);
    pass.push_back(sk);
    if (const char* ps = getenv("PASS")) {      // any pass, e.g. PASS="round_off whip back_layout whip full_twist"; the last one is the skill
        pass.clear();
        std::string w;
        for (const char* c = ps;; ++c) {
            if (*c && *c != ' ' && *c != ',') { w += *c; continue; }
            if (!w.empty()) { pass.push_back(skillFromName(w)); w.clear(); }
            if (!*c) break;
        }
        sk = pass.back(); whips = (int)pass.size() - 2;
    }
    const int recFrom = getenv("REC_FROM") ? atoi(getenv("REC_FROM")) : whips + 1;   // first element in frames.json
    std::string evs; int evAt = -1;
    // PICK_LEAD=s: free play as the game's test driver plays it. The pass starts as round-off + first element, and
    // each later element is picked s seconds before the touchdown it takes off from (0.06 = a Perfect press).
    // PICK_LEAD="0.06,-0.03": one value per element from the third on (the last one repeats); a negative value
    // picks that long after the touchdown, which the engine allows for a few hundredths of a second.
    std::vector<double> leads;
    if (const char* pl = getenv("PICK_LEAD")) for (const char* c = pl; *c;) { char* e; leads.push_back(strtod(c, &e)); c = *e ? e + 1 : e; }
    const double pickLead = leads.empty() ? -1 : 1;      // >= 0: late picks are on
    auto leadOf = [&](int el) { return leads[std::min((int)leads.size() - 1, el - 2)]; };
    // GRADE="4:0.2:-1,6:0.6:1": with PICK_LEAD, the timing grade of single elements (index:punch:punchDir), for a
    // badly timed skill in the middle of a pass (a double that comes down short or over-rotated and goes on).
    std::map<int, std::pair<double, double>> grades;
    if (const char* gr = getenv("GRADE")) for (const char* c = gr; *c;) {
        char* e; const int k = (int)strtol(c, &e, 10); const double q = strtod(e + 1, &e), d = strtod(e + 1, &e);
        grades[k] = {q, d}; c = *e ? e + 1 : e;
    }
    // SET="3:reach:3.75,5:level:0": any parameter of the engine for single elements (index:key:value), on top of
    // whatever grade the element gets.
    std::map<int, Params> sets;
    if (const char* st = getenv("SET")) for (const char* c = st; *c;) {
        char* e; const int k = (int)strtol(c, &e, 10); const char* key = e + 1; const char* colon = strchr(key, ':');
        if (!colon) { printf("SET: cannot read %s (wanted index:key:value)\n", c); return 1; }
        sets[k][std::string(key, colon)] = strtod(colon + 1, &e); c = *e ? e + 1 : e;
    }
    auto graded = [&](int el, Params& g) { auto it = grades.find(el); if (it != grades.end()) { g["punch"] = it->second.first; g["punchDir"] = it->second.second; } };
    auto withSet = [&](int el, Params& g) { auto it = sets.find(el); if (it != sets.end()) for (const auto& kv : it->second) g[kv.first] = kv.second; };
    double touchT = -1;
    int picked = 1, filled = 0;
    const bool autoWhip = getenv("AUTO_WHIP") && atoi(getenv("AUTO_WHIP"));
    PassController pc(sim, pickLead >= 0 ? std::vector<SkillId>{pass[0], pass[1]} : pass);
    pc.twistSnap = snap;
#ifdef TUMBLE_HAS_ATHLETE
    if (const char* at = getenv("ATHLETE")) {      // who is tumbling: "0.5" for all five, or "speed,strength,rotation,technique,style" (0 beginner, 1 world class)
        double v[5]; const int n = sscanf(at, "%lf,%lf,%lf,%lf,%lf", v, v + 1, v + 2, v + 3, v + 4);
        if (n == 1) v[1] = v[2] = v[3] = v[4] = v[0];
        if (n == 1 || n == 5) { pc.athlete.speed = v[0]; pc.athlete.strength = v[1]; pc.athlete.rotation = v[2]; pc.athlete.technique = v[3]; pc.athlete.style = v[4]; }
        else { fprintf(stderr, "ATHLETE takes one number or five\n"); return 2; }
    }
#else
    if (getenv("ATHLETE")) { fprintf(stderr, "this engine has no Athlete: ATHLETE cannot be set\n"); return 2; }
#endif
#ifdef TUMBLE_HAS_AIR_TRACK
    if (const char* on = getenv("SURFACE")) {      // what he tumbles on: "track" (the competition track, the default) or "air" (the air track)
        if (!strcmp(on, "air")) pc.surface = Surface::AirTrack;
        else if (strcmp(on, "track")) { fprintf(stderr, "SURFACE takes track or air\n"); return 2; }
    }
#else
    if (getenv("SURFACE") && strcmp(getenv("SURFACE"), "track")) { fprintf(stderr, "this engine has no air track: SURFACE cannot be set\n"); return 2; }
#endif
    pc.reset(6.5);
    if (pickLead >= 0) { Params g; g["punch"] = 1.0; withSet(1, g); pc.setElement(1, pass[1], g); }
    const int idx = whips + 1;
    if (pickLead < 0 && getenv("ALL_PUNCH")) {       // every element chosen the way the game does it, with this timing grade (1 = Perfect)
        for (int i = 1; i <= idx; ++i) {
            Params g; g["punch"] = atof(getenv("ALL_PUNCH")); withSet(i, g);
            if (!pc.setElement(i, pass[i], g)) printf("setElement refused for element %d\n", i);
        }
    }
    if (pickLead < 0 && getenv("WHIP_PUNCH")) {      // the whips' own timing grade (1 = each one hit on the beat, which builds speed)
        for (int i = 1; i < idx; ++i) {
            Params g; g["punch"] = atof(getenv("WHIP_PUNCH")); withSet(i, g);
            if (!pc.setElement(i, SkillId::Whip, g)) printf("setElement refused for whip %d\n", i);
        }
        if (getenv("WEAK_LAST")) {   // the last whip as the game fills it in when no key came: weak and late
            Params w; w["punch"] = 0.2; w["punchDir"] = 1.0; withSet(idx - 1, w); pc.setElement(idx - 1, SkillId::Whip, w);
        }
        if (punch < 0) { Params g; withSet(idx, g); if (!(g.empty() ? pc.setElement(idx, sk) : pc.setElement(idx, sk, g))) printf("setElement refused\n"); }
    }
    if (pickLead < 0 && punch >= 0) { Params ov; ov["punch"] = punch; ov["punchDir"] = punchDir; withSet(idx, ov); if (!pc.setElement(idx, sk, ov)) printf("setElement refused\n"); }
    bool sent = false, released = false, was = false;
    double tTo = -1, last = -1, psi0 = 0;
    const double R2D = 180 / 3.14159265358979;
    while ((!pc.finished() || pc.settling()) && sim.state().t < 14) {
        const bool cur = pc.currentSkill() == idx;
        const bool air = cur && (int)pc.reports().size() > idx && pc.reports()[idx].tTakeoff > 0 && !sim.inContact();
        if (cur && hold && !sent && press < 0) { pc.input(Input::TwistHold); sent = true; }
        if (cur && air && !was && tTo < 0 && sim.state().t > 0) { tTo = sim.state().t; psi0 = pc.twistAngle(); }
        if (tLand < 0 && tTo >= 0 && sim.state().t > tTo + 0.2 && (pc.currentSkill() > idx || sim.inContact() || pc.crashed())) tLand = sim.state().t;
        was = air;
        if (framesOut && pc.currentSkill() >= recFrom) {
            if (t0 < 0) t0 = sim.state().t;
            if (pc.currentSkill() != evAt) {      // one event per element: e<index> at its touchdown
                evAt = pc.currentSkill();
                char b[64]; snprintf(b, sizeof b, "\"e%d\":%.5f,", evAt, sim.state().t - t0); evs += b;
            }
            if (sim.state().t - t0 >= nextF - 1e-9) {
                const auto& x = sim.xstate();
                char b[256]; snprintf(b, sizeof b, "%s{\"t\":%.5f,\"p\":[%.5f,%.5f,%.5f],\"q\":[%.6f,%.6f,%.6f,%.6f],\"tw\":%.4f,\"floor\":0,\"a\":[[0,0,0]", nF ? "," : "", nF / 120.0, x.p0.x, x.p0.y, x.p0.z, x.q.w, x.q.x, x.q.y, x.q.z, (pc.twistAngle() - psi0) / (2 * 3.14159265358979));
                fr += b;
                for (int j = 1; j < kNumSeg; ++j) { snprintf(b, sizeof b, ",[%.5f,%.5f,%.5f]", sim.jointAngle(j, 0), sim.jointAngle(j, 1), sim.jointAngle(j, 2)); fr += b; }
                fr += "]}\n";
                ++nF; nextF = nF / 120.0;
            }
        }
        if (tTo >= 0 && cur) {
            const double t = sim.state().t - tTo;
            if (hold && !sent && t >= press) { pc.input(Input::TwistHold); sent = true; }
            if (hold && sent && !released && t >= rel) { pc.input(Input::TwistRelease); released = true; }
            if (!quiet && t - last >= 1.0 / 60 - 1e-9) {
                last = t;
                const Pose p = sim.motor().pose(sim.state().t);
                printf("%.3f  L %4.0f %4.0f %4.0f  elb %4.0f | R %4.0f %4.0f %4.0f  elb %4.0f | lumbar side %4.1f | twist %.2f turns  target %.1f\n", t,
                       p.q[ShoulderL].x * R2D, p.q[ShoulderL].y * R2D, p.q[ShoulderL].z * R2D, p.q[ElbowL].x * R2D,
                       p.q[ShoulderR].x * R2D, p.q[ShoulderR].y * R2D, p.q[ShoulderR].z * R2D, p.q[ElbowR].x * R2D,
                       p.q[Lumbar].y * R2D, (pc.twistAngle() - psi0) / (2 * 3.14159265358979), pc.twistTarget());
            }
        }
        // AUTO_WHIP=1: as the game does it, a weak whip ("Missed": punch 0.2, late) is set after an element as soon as
        // that element begins, so he goes on by himself; the pick then replaces that whip instead of a last landing.
        if (autoWhip && pickLead >= 0 && pc.currentSkill() == picked && filled < picked && picked + 1 < (int)pass.size()) {
            Params w; w["punch"] = 0.2; w["punchDir"] = 1.0; withSet(picked + 1, w);
            pc.setElement(picked + 1, SkillId::Whip, w);
            filled = picked;
        }
        if (pickLead >= 0 && picked + 1 < (int)pass.size() && pc.currentSkill() == picked + 1 && touchT < 0) touchT = sim.state().t;
        if (pickLead >= 0 && picked + 1 < (int)pass.size() && leadOf(picked + 1) < 0 && touchT >= 0 && sim.state().t - touchT >= -leadOf(picked + 1)) {
            Params g; g["punch"] = 1.0;      // after the touchdown: the landing that had begun goes on into this element
            graded(picked + 1, g); withSet(picked + 1, g);
            if (!pc.canChoose(picked + 1) || !pc.setElement(picked + 1, pass[picked + 1], g)) printf("late pick of element %d refused\n", picked + 1);
            ++picked; touchT = -1;
        }
        if (pickLead >= 0 && picked + 1 < (int)pass.size() && leadOf(picked + 1) >= 0 && pc.currentSkill() == picked && !sim.inContact() &&
            (int)pc.reports().size() > picked && pc.reports()[picked].tTakeoff > 0) {
            const auto& st = sim.state();
            const double v = st.vcom.z, toFloor = (v + std::sqrt(std::max(0.0, v * v + 2 * 9.81 * (st.com.z - 0.95)))) / 9.81;
            if (toFloor <= leadOf(picked + 1)) {
                Params g; g["punch"] = picked + 1 == idx && punch >= 0 ? punch : 1.0;
                if (picked + 1 == idx && punch >= 0) g["punchDir"] = punchDir;
                graded(picked + 1, g); withSet(picked + 1, g);
                if (!pc.setElement(picked + 1, pass[picked + 1], g)) printf("pick of element %d refused\n", picked + 1);
                ++picked; touchT = -1;
            }
        }
        pc.step(4e-4);
    }
    if (!quiet) printReports(pc, stdout);
    const auto& r = pc.reports()[idx];
    const double R2 = 180 / 3.14159265358979;
    const Mat3 Rm = sim.state().q.toMat();
    printf("RESULT %s: somersault %.2f, twist %.2f turns, flight %.3f s, %s\n", skillName(sk), r.somersault, r.twist, r.flightTime,
           pc.crashed() ? ("FALL (" + pc.crashReason() + ")").c_str() : (pc.reports().back().stuck ? "stuck" : "landed, not stuck"));
    (void)R2; (void)Rm;
    if (framesOut) {
        FILE* f = fopen(framesOut, "w");
        fprintf(f, "{\"format\":\"tumble-skill-clip/1\",\"clip\":\"engine %s\",\"dt\":%.10f,\"events\":{%s\"feetDown\":0,\"takeoff\":%.5f,\"land\":%.5f,\"end\":%.5f},\"meta\":{\"source\":\"played by the engine: hold %d, press %.2f s, release %.2f s after takeoff\"},\"frames\":[\n%s]}\n",
                skillName(sk), 1 / 120.0, evs.c_str(), tTo - t0, (tLand < 0 ? sim.state().t : tLand) - t0, (nF - 1) / 120.0, (int)hold, press, rel, fr.c_str());
        fclose(f);
    }
    return 0;
}
