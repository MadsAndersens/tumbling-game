// Export the physics skeleton (bind pose) and, optionally, a simulated pass as
// per-segment world transforms, for tools/make_figure.py and the preview.
// usage: export_rig skeleton.json [--poses poses.json] [--anim anim.json [--speed v] skill1 skill2 ...]
// --poses writes a clip that blends through the reference poses (for checking skinning).
#include <cstdio>
#include <cstring>
#include <string>
#include "tumble/skills.hpp"
#include "tumble_figure/bone_pose.hpp"
using namespace tumble;

static void quatFromMat(const Mat3& R, double q[4]) {  // x y z w
    const double tr = R(0, 0) + R(1, 1) + R(2, 2);
    if (tr > 0) { double s = std::sqrt(tr + 1) * 2; q[3] = s / 4; q[0] = (R(2, 1) - R(1, 2)) / s; q[1] = (R(0, 2) - R(2, 0)) / s; q[2] = (R(1, 0) - R(0, 1)) / s; }
    else if (R(0, 0) > R(1, 1) && R(0, 0) > R(2, 2)) { double s = std::sqrt(1 + R(0, 0) - R(1, 1) - R(2, 2)) * 2; q[3] = (R(2, 1) - R(1, 2)) / s; q[0] = s / 4; q[1] = (R(0, 1) + R(1, 0)) / s; q[2] = (R(0, 2) + R(2, 0)) / s; }
    else if (R(1, 1) > R(2, 2)) { double s = std::sqrt(1 + R(1, 1) - R(0, 0) - R(2, 2)) * 2; q[3] = (R(0, 2) - R(2, 0)) / s; q[0] = (R(0, 1) + R(1, 0)) / s; q[1] = s / 4; q[2] = (R(1, 2) + R(2, 1)) / s; }
    else { double s = std::sqrt(1 + R(2, 2) - R(0, 0) - R(1, 1)) * 2; q[3] = (R(1, 0) - R(0, 1)) / s; q[0] = (R(0, 2) + R(2, 0)) / s; q[1] = (R(1, 2) + R(2, 1)) / s; q[2] = s / 4; }
}

// Reference tuck as seen in elite footage (Worlds 2025, end view): knees about
// shoulder width apart, hands gripping the shins from the outside, elbows wide.
// Arm angles by a small search: hand centre on the outer face of the upper shin,
// elbows pushed out. Figure reference only; the physics' own tuckPose() is unchanged.
static Pose gripTuck(const Body& body) {
    Pose p = tuckPose();
    for (int h : {HipL, HipR}) p[h].y = 0.22;   // knees apart [estimate from video]
    auto cost = [&](const Pose& q) {
        const auto f = body.fk(q);
        double c = 0;
        for (int side = 0; side < 2; ++side) {
            const int sh = side ? ShankR : ShankL, ha = side ? HandR : HandL, fo = side ? ForearmR : ForearmL, ua = side ? UpperArmR : UpperArmL;
            const double sg = side ? -1 : 1;
            const Vec3 target = f.o[sh] + f.R[sh] * Vec3{0.01, sg * 0.065, -0.14};
            const Vec3 hand = f.o[ha] + f.R[ha] * Vec3{0, 0, -0.07};
            const Vec3 d = hand - target;
            c += dot(d, d);
            const double elbowOut = sg * (f.o[fo].y - f.o[ua].y);   // elbow outside the shoulder
            c += 0.02 * std::max(0.0, 0.10 - elbowOut);
        }
        return c;
    };
    const int dofs[][2] = {{ShoulderL, 0}, {ShoulderL, 1}, {ShoulderL, 2}, {ElbowL, 0}, {WristL, 0}, {WristL, 1}};
    double best = cost(p), step = 0.3;
    for (int it = 0; it < 400 && step > 1e-3; ++it) {
        bool improved = false;
        for (auto& d : dofs)
            for (double sgn : {1.0, -1.0}) {
                Pose q = p;
                auto set = [&](Pose& r, int j, int c, double v) { (c == 0 ? r[j].x : c == 1 ? r[j].y : r[j].z) += v; };
                set(q, d[0], d[1], sgn * step);
                const int mirror = d[0] == ShoulderL ? ShoulderR : d[0] == ElbowL ? ElbowR : WristR;   // symmetric
                set(q, mirror, d[1], sgn * step);
                const double c = cost(q);
                if (c < best) { best = c; p = q; improved = true; }
            }
        if (!improved) step *= 0.5;
    }
    fprintf(stderr, "grip tuck: residual %.3f m; shoulder (%.2f %.2f %.2f) elbow %.2f wrist (%.2f %.2f)\n", std::sqrt(best / 2),
            p[ShoulderL].x, p[ShoulderL].y, p[ShoulderL].z, p[ElbowL].x, p[WristL].x, p[WristL].y);
    return p;
}

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: export_rig skeleton.json [--anim anim.json [--speed v] skills...]\n"); return 2; }
    Body body;
    const auto bind = tumble_figure::bindFrames(body);
    {
        FILE* f = fopen(argv[1], "w");
        fprintf(f, "{\"note\":\"segment frames in tumble_figure::bindPose(); local quantities (jointPos, distal, com, inertia) in segment frame\",\"mass\":%.3f,\"height\":%.3f,\"segments\":[\n", body.totalMass(), body.params().height);
        for (int i = 0; i < kNumSeg; ++i) {
            const auto& s = body.segments()[i];
            const Mat3& R = bind.R[i];
            fprintf(f, "%s{\"name\":\"%s\",\"parent\":%d,\"origin\":[%.6f,%.6f,%.6f],\"R\":[%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f],"
                       "\"jointPos\":[%.6f,%.6f,%.6f],\"distal\":[%.6f,%.6f,%.6f],\"com\":[%.6f,%.6f,%.6f],\"mass\":%.5f,\"inertia\":[%.6f,%.6f,%.6f]}",
                    i ? ",\n" : "", segName(i), s.parent, bind.o[i].x, bind.o[i].y, bind.o[i].z,
                    R(0, 0), R(0, 1), R(0, 2), R(1, 0), R(1, 1), R(1, 2), R(2, 0), R(2, 1), R(2, 2),
                    s.jointPos.x, s.jointPos.y, s.jointPos.z, s.distal.x, s.distal.y, s.distal.z,
                    s.com.x, s.com.y, s.com.z, s.mass, s.inertia(0, 0), s.inertia(1, 1), s.inertia(2, 2));
        }
        fprintf(f, "],\"contacts\":[");
        for (size_t c = 0; c < body.contacts().size(); ++c) {
            const auto& cp = body.contacts()[c];
            fprintf(f, "%s{\"name\":\"%s\",\"seg\":%d,\"local\":[%.5f,%.5f,%.5f]}", c ? "," : "", cp.name.c_str(), cp.seg, cp.local.x, cp.local.y, cp.local.z);
        }
        fprintf(f, "],\"helpers\":[");
        for (int j = 0; j < tumble_figure::kNumHelpers; ++j) {
            const auto& h = tumble_figure::kHelpers[j];
            double q[4]; quatFromMat(bind.R[h.parent].transpose() * bind.R[h.child], q);   // reference = bind
            fprintf(f, "%s{\"parent\":%d,\"child\":%d,\"qref\":[%.8f,%.8f,%.8f,%.8f]}", j ? "," : "", h.parent, h.child, q[0], q[1], q[2], q[3]);
        }
        fprintf(f, "]}\n");
        fclose(f);
    }
    std::string animOut, posesOut; double speed = 6.5; std::vector<SkillId> pass;
    // --set i.key=value : technique parameter of element i (as tumble_cli)
    // --until k         : stop once element k starts (e.g. round_off alone: --until 1)
    // --tail s          : keep s seconds after that
    std::vector<std::pair<int, std::pair<std::string, double>>> sets;
    int until = -1; double tail = 0;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--set") && i + 1 < argc) {
            std::string a = argv[++i]; auto d = a.find('.'), e = a.find('=');
            sets.push_back({std::stoi(a.substr(0, d)), {a.substr(d + 1, e - d - 1), std::stod(a.substr(e + 1))}});
            continue;
        }
        if (!strcmp(argv[i], "--until") && i + 1 < argc) { until = atoi(argv[++i]); continue; }
        if (!strcmp(argv[i], "--tail") && i + 1 < argc) { tail = atof(argv[++i]); continue; }
        if (!strcmp(argv[i], "--anim") && i + 1 < argc) animOut = argv[++i];
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) speed = atof(argv[++i]);
        else if (!strcmp(argv[i], "--poses") && i + 1 < argc) posesOut = argv[++i];
        else pass.push_back(skillFromName(argv[i]));
    }
    if (!posesOut.empty()) {
        Pose arch = armsUpPose();
        arch[Lumbar].x = -0.45; arch[Thoracic].x = -0.30; arch[Neck].x = -0.4;
        for (int h : {HipL, HipR}) arch[h].x = -0.25;
        Pose twist = armsUpPose();   // twisting wrap: arms in, slight lateral bend
        // the physics' own wrap (skills.cpp, Input::Twist): forearms crossed in front of the chest
        twist[ShoulderL] = {0.20, 0.35, -0.90}; twist[ShoulderR] = {0.20, 0.35, -0.90};
        twist[ElbowL].x = twist[ElbowR].x = 2.25; twist[Lumbar].y = 0.12;
        const std::vector<std::pair<const char*, Pose>> P = {{"bind", tumble_figure::bindPose()}, {"standing", standingPose()},
            {"arms_up", armsUpPose()}, {"tuck", gripTuck(body)}, {"pike", pikePose()}, {"arch", arch}, {"twist_wrap", twist},
            {"bind", tumble_figure::bindPose()}};
        FILE* f = fopen(posesOut.c_str(), "w");
        FILE* fs = fopen((posesOut + ".skin.json").c_str(), "w");   // C++ skin matrices at each hold, for check_figure.py
        fprintf(fs, "[");
        fprintf(f, "{\"fps\":60,\"skills\":[");
        for (size_t i = 0; i < P.size(); ++i) fprintf(f, "%s\"%s\"", i ? "," : "", P[i].first);
        fprintf(f, "],\"crashed\":false,\"frames\":[\n");
        int n = 0;
        for (size_t seg = 0; seg + 1 < P.size(); ++seg)
            for (int k = 0; k < 60; ++k) {
                const double u = k < 30 ? 0.0 : (k - 30) / 30.0;   // hold 0.5 s, blend 0.5 s
                const auto fr = body.fk(Pose::lerp(P[seg].second, P[seg + 1].second, u * u * (3 - 2 * u)));
                if (k == 15) {
                    Kinematics km;
                    for (int i = 0; i < kNumSeg; ++i) { km.R[i] = fr.R[i]; km.origin[i] = fr.o[i] + Vec3{0, 0, 1.0}; }
                    const auto M = tumble_figure::skinMatrices(km, bind);
                    fprintf(fs, "%s[", seg ? "," : "");
                    for (int b = 0; b < tumble_figure::kNumBones; ++b)
                        for (int e = 0; e < 16; ++e) fprintf(fs, "%s%.7f", b || e ? "," : "", M[b][e]);
                    fprintf(fs, "]");
                }
                fprintf(f, "%s{\"t\":%.4f,\"skill\":%d,\"b\":[", n ? ",\n" : "", n / 60.0, int(seg));
                ++n;
                for (int i = 0; i < kNumSeg; ++i) {
                    double q[4]; quatFromMat(fr.R[i], q);
                    fprintf(f, "%s%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.5f", i ? "," : "", fr.o[i].x, fr.o[i].y, fr.o[i].z + 1.0, q[0], q[1], q[2], q[3]);
                }
                fprintf(f, "]}");
            }
        fprintf(f, "]}\n");
        fclose(f);
        fprintf(fs, "]\n");
        fclose(fs);
    }
    if (animOut.empty()) return 0;
    if (pass.empty()) pass = {SkillId::RoundOff, SkillId::BackHandspring, SkillId::BackLayout};
    Simulator sim(body);
    std::vector<Params> prm(pass.size() + 1);
    for (auto& st : sets) prm[st.first][st.second.first] = st.second.second;
    PassController pc(sim, pass, prm);
    pc.reset(speed);
    FILE* f = fopen(animOut.c_str(), "w");
    fprintf(f, "{\"fps\":60,\"skills\":[");
    for (size_t i = 0; i < pass.size(); ++i) fprintf(f, "%s\"%s\"", i ? "," : "", skillName(pass[i]));
    fprintf(f, "],\"frames\":[\n");
    const double dt = 4e-4, frameDt = 1.0 / 60; double next = sim.state().t; int n = 0;
    double maxErr = 0;
    auto dump = [&]() {
        const auto k = sim.kinematics();
        // check: skinning matrices map every bind joint onto the simulated joint
        const auto M = tumble_figure::skinMatrices(k, bind);
        for (int i = 0; i < kNumSeg; ++i) {
            const auto& m = M[i]; const Vec3 b = bind.o[i];
            Vec3 p{m[0] * b.x + m[4] * b.y + m[8] * b.z + m[12], m[1] * b.x + m[5] * b.y + m[9] * b.z + m[13], m[2] * b.x + m[6] * b.y + m[10] * b.z + m[14]};
            maxErr = std::max(maxErr, norm(p - k.origin[i]));
        }
        fprintf(f, "%s{\"t\":%.4f,\"skill\":%d,\"b\":[", n++ ? ",\n" : "", sim.state().t, pc.currentSkill());
        for (int i = 0; i < kNumSeg; ++i) {
            double q[4]; quatFromMat(k.R[i], q);
            fprintf(f, "%s%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.5f", i ? "," : "", k.origin[i].x, k.origin[i].y, k.origin[i].z, q[0], q[1], q[2], q[3]);
        }
        fprintf(f, "]}");
    };
    double tStop = 1e9;
    while (!pc.finished() && sim.state().t < 12.0 && sim.state().t < tStop + tail) {
        if (until >= 0 && tStop > 1e8 && pc.currentSkill() >= until) tStop = sim.state().t;
        if (sim.state().t >= next) { dump(); next += frameDt; }
        pc.step(dt);
    }
    dump();
    fprintf(f, "],\"crashed\":%s}\n", pc.crashed() ? "true" : "false");
    fclose(f);
    fprintf(stderr, "%d frames, crashed=%d, max skin-matrix joint error %.2e m\n", n, pc.crashed(), maxErr);
    return 0;
}
