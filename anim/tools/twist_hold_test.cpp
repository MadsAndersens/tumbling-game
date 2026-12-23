// Hold-to-twist check on the engine alone: what a salto does when Shift is held in the air.
//
//   g++ -O2 -std=c++17 -I code/include anim/tools/twist_hold_test.cpp code/build/libtumble.a -o twist_hold_test
//   ./twist_hold_test hold(0|1) release_s [coach(0|1)] [skill] [press_s] [quiet(0|1)] [frames.json|-] [punch] [punchDir]
//
// Pass: round_off whip whip <skill> (default full_twist; in the environment WHIPS=n for n whips and WHIP_PUNCH=q
// for their timing grade, WEAK_LAST=1 for a missed last whip as the game fills it in). hold 0: the clip plays. hold 1: Input::TwistHold is given
// press_s after the takeoff (press_s < 0: before the feet leave, as the game does when Shift is already down) and
// Input::TwistRelease release_s after the takeoff. coach = PassController::twistSnap. Without quiet it prints the
// motor's shoulder and elbow angles every 1/60 s of the flight; the last line is the result. frames.json: the last
// element as the engine played it, in the clip format (120 per second), for tools/clipsheet.py and the renderer.
// punch (0..1) and punchDir (-1 early, +1 late) give the last element the timing grade of a badly timed Space, as
// the game does (Perfect 1, Good 0.6, Early or Late 0.2); a fall is played to its end and recorded too.
// The game itself: tumbling_game --live --free --seq "whip,whip,full" --script "1.40:shift:1,1.90:shift:0" --fps 0 --shots DIR
#include <cstdio>
#include <cstdlib>
#include <cmath>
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
    const int whips = getenv("WHIPS") ? atoi(getenv("WHIPS")) : 2;      // whips before the skill (more whips = more speed)
    std::vector<SkillId> pass = {SkillId::RoundOff};
    for (int i = 0; i < whips; ++i) pass.push_back(SkillId::Whip);
    pass.push_back(sk);
    PassController pc(sim, pass);
    pc.twistSnap = snap;
    pc.reset(6.5);
    const int idx = whips + 1;
    if (getenv("WHIP_PUNCH")) {      // the whips' own timing grade (1 = each one hit on the beat, which builds speed)
        Params g; g["punch"] = atof(getenv("WHIP_PUNCH"));
        for (int i = 1; i < idx; ++i) if (!pc.setElement(i, SkillId::Whip, g)) printf("setElement refused for whip %d\n", i);
        if (getenv("WEAK_LAST")) {   // the last whip as the game fills it in when no key came: weak and late
            Params w; w["punch"] = 0.2; w["punchDir"] = 1.0; pc.setElement(idx - 1, SkillId::Whip, w);
        }
        if (punch < 0 && !pc.setElement(idx, sk)) printf("setElement refused\n");
    }
    if (punch >= 0) { Params ov; ov["punch"] = punch; ov["punchDir"] = punchDir; if (!pc.setElement(idx, sk, ov)) printf("setElement refused\n"); }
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
        if (framesOut && pc.currentSkill() >= idx) {
            if (t0 < 0) t0 = sim.state().t;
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
        fprintf(f, "{\"format\":\"tumble-skill-clip/1\",\"clip\":\"engine %s\",\"dt\":%.10f,\"events\":{\"feetDown\":0,\"takeoff\":%.5f,\"land\":%.5f,\"end\":%.5f},\"meta\":{\"source\":\"played by the engine: hold %d, press %.2f s, release %.2f s after takeoff\"},\"frames\":[\n%s]}\n",
                skillName(sk), 1 / 120.0, tTo - t0, (tLand < 0 ? sim.state().t : tLand) - t0, (nF - 1) / 120.0, (int)hold, press, rel, fr.c_str());
        fclose(f);
    }
    return 0;
}
