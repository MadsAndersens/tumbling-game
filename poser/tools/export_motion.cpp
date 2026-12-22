// Dump passes as joint angles for the pose tool (poser/): every 1/120 s the pelvis position and
// quaternion (w,x,y,z), the 48 tumble::Pose angles (rad, Seg order, flex/abd/rot) and which
// hands/feet touch the floor.
// usage: export_motion out.json [--speed v] skill1 skill2 ...
#include <cstdio>
#include <cstring>
#include <string>
#include "tumble/skills.hpp"
using namespace tumble;

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: export_motion out.json [--speed v] skills...\n"); return 2; }
    double speed = 5.0;
    std::vector<SkillId> pass;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--speed") && i + 1 < argc) speed = atof(argv[++i]);
        else pass.push_back(skillFromName(argv[i]));
    }
    Body body;
    Simulator sim(body);
    PassController pc(sim, pass);
    pc.reset(speed);
    FILE* f = fopen(argv[1], "w");
    if (!f) { perror(argv[1]); return 1; }
    fprintf(f, "{\"skills\":[");
    for (size_t i = 0; i < pass.size(); ++i) fprintf(f, "%s\"%s\"", i ? "," : "", skillName(pass[i]));
    fprintf(f, "],\"frames\":[\n");
    const double dt = 4e-4, frameDt = 1.0 / 120;
    double next = sim.state().t;
    int n = 0, touch = 0;   // touch: contacts seen since the last frame (bit 0 hand_l, 1 hand_r, 2 foot_l, 3 foot_r)
    auto dump = [&]() {
        const auto& x = sim.xstate();
        const auto k = sim.kinematics();
        fprintf(f, "%s{\"t\":%.5f,\"skill\":%d,\"c\":%d,\"p\":[%.5f,%.5f,%.5f],\"q\":[%.6f,%.6f,%.6f,%.6f],\"a\":[", n++ ? ",\n" : "",
                x.t, pc.currentSkill(), touch, x.p0.x, x.p0.y, x.p0.z, x.q.w, x.q.x, x.q.y, x.q.z);
        for (int j = 0; j < kNumSeg; ++j)
            for (int c = 0; c < 3; ++c) fprintf(f, "%s%.5f", j || c ? "," : "", j ? sim.jointAngle(j, c) : 0.0);
        fprintf(f, "],\"com\":[%.5f,%.5f,%.5f],\"L\":[%.3f,%.3f,%.3f],\"o\":[", k.com.x, k.com.y, k.com.z, sim.state().L.x, sim.state().L.y, sim.state().L.z);
        for (int j = 0; j < kNumSeg; ++j) fprintf(f, "%s%.5f,%.5f,%.5f", j ? "," : "", k.origin[j].x, k.origin[j].y, k.origin[j].z);
        fprintf(f, "]}");
        touch = 0;
    };
    while (!pc.finished() && sim.state().t < 14.0) {
        const auto& cs = sim.contacts();
        for (size_t c = 0; c < cs.size(); ++c)
            if (cs[c].force.z > 20) {
                const int s = body.contacts()[c].seg;
                touch |= s == HandL ? 1 : s == HandR ? 2 : s == FootL ? 4 : s == FootR ? 8 : 0;
            }
        if (sim.state().t >= next) { dump(); next += frameDt; }
        pc.step(dt);
    }
    dump();
    fprintf(f, "],\"crashed\":%s}\n", pc.crashed() ? "true" : "false");
    fclose(f);
    fprintf(stderr, "%d frames, %s\n", n, pc.crashed() ? pc.crashReason().c_str() : "landed");
    return 0;
}
