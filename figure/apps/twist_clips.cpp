// Physics-driven twisting clips with an arms-to-chest wrap (the technique most
// power tumblers use), including a twisting tuck. The takeoff is the sim's own
// full_twist skill (contact twist + layout takeoff from the measured touchdown);
// once the feet leave the track this program takes over the motor program and
// performs the flight technique below. Physics is unchanged: angular momentum
// is conserved and the twist comes only from tilt + inertia changes.
//
// usage: twist_clips out.json <technique> [key=value ...]
//   technique: tuck_full (twisting tuck: tucked legs, arms across the chest)
//              layout_full / layout_double (straight body, arms to chest)
//   keys: speed contactTwist tWrap armLag bend twists openAngle unwrapLead
//   cutAfter=s : stop the clip s seconds after touchdown (the sim's landing can't
//                absorb leftover twist momentum yet and "bounces off")
//   --search  : random-search contactTwist and bend for a clean 1 or 2 twists
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include "tumble/skills.hpp"
#include "tumble_figure/bone_pose.hpp"
using namespace tumble;

struct Opt {
    std::map<std::string, double> simParams;   // p.key=value : physics technique parameter of the twist element
    std::string tech = "tuck_full";
    double speed = 4.46, contactTwist = 60, tWrap = 0.05, armLag = 0.06, bend = 0.15, twists = 1,
           openAngle = 4.6, unwrapLead = 0.25, wrapTime = 0.14, tuckBase = 0, cutAfter = 0,
           hipFlex = 2.2, kneeFlex = 2.3, wristFlex = 0.2, wristAbd = 0, armRot = 0, armFlex = 0.55, armAdd = 0.35, elbowFlex = 2.3, neckFlex = -1, startVz = 0, hipAbd = 0;
};

static Pose chestWrap(Pose p, double flex, double adduct, double elbow, double wflex = 0.2, double wabd = 0, double rot = 0) {
    // Upper arms forward and across, elbows bent: forearms across the chest.
    for (int s : {ShoulderL, ShoulderR}) p[s] = {flex, -adduct, rot};
    for (int e : {ElbowL, ElbowR}) p[e] = {elbow, 0, 0};
    for (int w : {WristL, WristR}) p[w] = {wflex, wabd, 0};
    return p;
}

struct Result { double somersault, twist, twistErr, landErr; bool crashed; double vLand, peak; std::string why; };

static Result run(const Opt& o, FILE* out) {
    static Body body;
    Simulator sim(body);
    std::vector<Params> prm(2);
    if (o.contactTwist >= 0) prm[0]["contactTwist"] = o.contactTwist;
    if (o.startVz != 0) prm[0]["startVz"] = o.startVz;
    for (auto& kv : o.simParams) prm[0][kv.first] = kv.second;
    if ((o.tech == "tuck_full" || o.tech == "tuck_sim") && o.tuckBase > 0.5) {
        // takeoff technique of the sim's (tuned) back tuck: lower and faster
        // rotating than a layout; the full_twist skill only adds the contact twist
        const Params bt = defaultParams(SkillId::BackTuck), ft = defaultParams(SkillId::FullTwist);
        for (auto& kv : bt) if (ft.count(kv.first) && kv.first != "landShoulder") prm[0][kv.first] = kv.second;
    }
    PassController pc(sim, {SkillId::FullTwist}, prm);
    pc.reset(o.speed);
    const bool simArms = o.tech == "tuck_sim";   // v3 physics: autopilot twists (arm wrap, unwrap, spotting, landing)
    const bool tuck = o.tech == "tuck_full";
    const double dt = 4e-4, frameDt = 1.0 / 60;
    double next = sim.state().t, tTO = -1, th0 = 0, ps0 = 0, peak = 0;
    double somTD = 0, twTD = 0, tTD = 0;
    bool touched = false, wrapped = false, unwrapped = false, opened = false;
    int n = 0;
    auto& m = sim.motor();
    if (out) fprintf(out, "{\"fps\":60,\"skills\":[\"%s\"],\"frames\":[\n", o.tech.c_str());
    auto dump = [&]() {
        if (!out) return;
        const auto k = sim.kinematics();
        fprintf(out, "%s{\"t\":%.4f,\"skill\":0,\"b\":[", n ? ",\n" : "", sim.state().t);
        ++n;
        for (int i = 0; i < kNumSeg; ++i) {
            const auto q = tumble_figure::detail::quatOf(k.R[i]);
            fprintf(out, "%s%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.5f", i ? "," : "", k.origin[i].x, k.origin[i].y, k.origin[i].z, q.x, q.y, q.z, q.w);
        }
        fprintf(out, "]}");
    };
    while (!pc.finished() && sim.state().t < 6.0 && !(somTD != 0 && o.cutAfter > 0 && sim.state().t > tTD + o.cutAfter)) {
        if (sim.state().t >= next) { dump(); next += frameDt; }
        const double t = sim.state().t;
        if (sim.feetInContact()) touched = true;
        if (touched && tTO < 0 && !sim.inContact()) {   // takeoff: take over the flight technique
            tTO = t; th0 = pc.somersaultAngle(); ps0 = pc.twistAngle();
            if (!simArms) pc.autopilot = false;
        }
        if (tTO >= 0 && t - tTO > 0.1 && sim.feetInContact() && somTD == 0) { somTD = pc.somersaultAngle() - th0; twTD = pc.twistAngle() - ps0; tTD = t; }
        if (simArms) {
            if (tTO >= 0 && !wrapped && t - tTO > o.tWrap) {
                wrapped = true;   // legs into an open tuck; the autopilot opens them again when it spots the landing
                for (int h : {HipL, HipR}) { m.moveDof(h, 0, o.hipFlex, t, o.wrapTime); if (o.hipAbd != 0) m.moveDof(h, 1, o.hipAbd, t, o.wrapTime); }
                for (int kn : {KneeL, KneeR}) m.moveDof(kn, 0, o.kneeFlex, t, o.wrapTime);
            }
            if (tTO >= 0) peak = std::max(peak, sim.state().com.z);
        } else if (tTO >= 0 && !opened) {
            peak = std::max(peak, sim.state().com.z);
            const double rot = pc.somersaultAngle() - th0, tw = pc.twistAngle() - ps0;
            if (!wrapped && t - tTO > o.tWrap) {
                wrapped = true;
                Pose target = m.pose(t);
                if (tuck) {
                    target = tuckPose();
                    for (int h : {HipL, HipR}) target[h].x = o.hipFlex;
                    for (int kn : {KneeL, KneeR}) target[kn].x = o.kneeFlex;
                    target = chestWrap(target, o.armFlex, o.armAdd, o.elbowFlex, o.wristFlex, o.wristAbd, o.armRot);
                    if (o.neckFlex >= 0) target[Neck] = {o.neckFlex, 0, 0};
                } else {
                    target = chestWrap(target, 0.35, 0.40, 2.4);
                    for (int h : {HipL, HipR}) target[h].x = 0.0;
                    for (int kn : {KneeL, KneeR}) target[kn].x = 0.0;
                    for (int a : {AnkleL, AnkleR}) target[a].x = 0.7;
                }
                target[Lumbar].y = o.bend;   // lateral bend toward the first arm: tilt
                // left arm first, right follows armLag later (asymmetric arm action, Yeadon 1993)
                std::vector<int> left{ShoulderL, ElbowL, WristL, Lumbar, Thoracic, Neck, HipL, HipR, KneeL, KneeR, AnkleL, AnkleR},
                    right{ShoulderR, ElbowR, WristR};
                m.moveTo(target, t, o.wrapTime, &left);
                m.moveTo(target, t + o.armLag, o.wrapTime, &right);
            }
            if (wrapped && !unwrapped && tuck && tw > (o.twists - o.unwrapLead) * 2 * kPi) {
                unwrapped = true;   // tuck: kill the tilt (bend off) but keep the arms in, so the somersault keeps its speed
                m.moveDof(Lumbar, 1, -0.5 * o.bend, t, 0.1);
            }
            if (wrapped && !unwrapped && tw > (o.twists - o.unwrapLead) * 2 * kPi) {
                unwrapped = true;   // arms out and bend removed: stops the twist
                for (int s : {ShoulderL, ShoulderR}) { m.moveDof(s, 0, 1.3, t, 0.12); m.moveDof(s, 1, 0.9, t, 0.12); }
                for (int e : {ElbowL, ElbowR}) m.moveDof(e, 0, 0.2, t, 0.12);
                m.moveDof(Lumbar, 1, 0.0, t, 0.1);
            }
            if (rot > o.openAngle) {   // kick out for the landing
                opened = true;
                Pose land = m.pose(t);
                land[Lumbar] = {0.09, 0, 0}; land[Thoracic] = {0.06, 0, 0}; land[Neck] = {0, 0, 0};
                for (int h : {HipL, HipR}) land[h] = {0.35, 0, 0};
                for (int kn : {KneeL, KneeR}) land[kn] = {0.25, 0, 0};
                for (int a : {AnkleL, AnkleR}) land[a] = {0.3, 0, 0};
                if (!unwrapped) for (int s : {ShoulderL, ShoulderR}) land[s] = {1.4, 0.9, 0};
                m.moveTo(land, t, 0.14);
            }
        }
        pc.step(dt);
    }
    dump();
    if (out) fprintf(out, "],\"crashed\":%s}\n", pc.crashed() ? "true" : "false");
    Result r{};
    r.crashed = pc.crashed();
    r.somersault = (pc.somersaultAngle() - th0) / (2 * kPi);
    r.twist = (pc.twistAngle() - ps0) / (2 * kPi);
    r.peak = peak;
    r.why = pc.crashReason();
    r.twistErr = std::fabs(r.twist - o.twists);
    r.landErr = pc.reports().size() > 1 ? std::fabs(pc.reports().back().comOverFeet) : 9;
    // somersault/twist at touchdown are what matter; record them when the feet land
    r.somersault = somTD / (2 * kPi); r.twist = twTD / (2 * kPi); r.twistErr = std::fabs(r.twist - o.twists);
    return r;
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: twist_clips out.json technique [key=value ...] [--search]\n"); return 2; }
    Opt o; o.tech = argv[2];
    if (o.tech == "layout_double") { o.twists = 2; o.tech = "layout_full"; }
    bool search = false;
    std::map<std::string, double*> keys = {{"speed", &o.speed}, {"contactTwist", &o.contactTwist}, {"tWrap", &o.tWrap}, {"armLag", &o.armLag},
        {"bend", &o.bend}, {"twists", &o.twists}, {"openAngle", &o.openAngle}, {"unwrapLead", &o.unwrapLead}, {"wrapTime", &o.wrapTime}, {"tuckBase", &o.tuckBase}, {"cutAfter", &o.cutAfter},
        {"hipFlex", &o.hipFlex}, {"kneeFlex", &o.kneeFlex}, {"wristFlex", &o.wristFlex}, {"wristAbd", &o.wristAbd}, {"armRot", &o.armRot},
        {"armFlex", &o.armFlex}, {"armAdd", &o.armAdd}, {"elbowFlex", &o.elbowFlex}, {"neckFlex", &o.neckFlex}, {"startVz", &o.startVz}, {"hipAbd", &o.hipAbd}};
    for (int i = 3; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--search") { search = true; continue; }
        auto e = a.find('=');
        if (a.rfind("p.", 0) == 0 && e != std::string::npos) { o.simParams[a.substr(2, e - 2)] = std::stod(a.substr(e + 1)); continue; }
        if (e == std::string::npos || !keys.count(a.substr(0, e))) { fprintf(stderr, "bad arg %s\n", a.c_str()); return 2; }
        *keys[a.substr(0, e)] = std::stod(a.substr(e + 1));
    }
    if (search) {
        Opt best = o; double bestCost = 1e9;
        // random search (fixed seed) over the technique timing
        unsigned seed = 12345;
        auto rnd = [&](double lo, double hi) { seed = seed * 1103515245u + 12345u; return lo + (hi - lo) * ((seed >> 8) & 0xFFFF) / 65535.0; };
        for (int it = 0; it < (o.tech == "tuck_sim" ? 400 : 2500); ++it) {
            Opt c = o;
            c.contactTwist = rnd(0, o.contactTwist); c.bend = rnd(0, 0.3); c.openAngle = rnd(2.6, 6.2);
            c.tWrap = rnd(0.0, 0.3); c.wrapTime = rnd(0.1, 0.22); c.unwrapLead = rnd(0.05, 0.5); c.armLag = rnd(0.0, 0.12);
            if (o.tech == "tuck_sim") {   // the autopilot owns arms and landing: search its twist timing, the entry and the tuck
                c.simParams["armLagTime"] = rnd(0.0, 0.1); c.simParams["unwrapLead"] = rnd(0.1, 1.2); c.simParams["twistStart"] = rnd(0.0, 0.2);
                c.speed = rnd(4.4, 5.2); c.hipFlex = rnd(1.4, 1.75); c.kneeFlex = rnd(1.9, 2.2); c.tWrap = rnd(0.0, 0.15);
            }
            if (it == 0) c = o;
            const Result r = run(c, nullptr);
            const bool bad = r.crashed && !(o.cutAfter > 0 && r.why.find("bounced") != std::string::npos);
            const double cost = bad ? 1e3 + r.twistErr : r.twistErr * 4 + 2 * r.landErr + 2 * std::fabs(r.somersault - 1.0) + c.contactTwist / 1000;
            if (cost < bestCost) { bestCost = cost; best = c; }
        }
        o = best;
        if (o.tech == "tuck_sim") {
            fprintf(stderr, "search: speed=%.3f contactTwist=%.1f tWrap=%.3f wrapTime=%.3f hipFlex=%.3f kneeFlex=%.3f", o.speed, o.contactTwist, o.tWrap, o.wrapTime, o.hipFlex, o.kneeFlex);
            for (auto& kv : o.simParams) fprintf(stderr, " p.%s=%.3f", kv.first.c_str(), kv.second);
            fprintf(stderr, " (cost %.3f)\n", bestCost);
        } else
        fprintf(stderr, "search: contactTwist=%.1f bend=%.3f openAngle=%.3f tWrap=%.3f unwrapLead=%.3f armLag=%.3f (cost %.3f)\n", o.contactTwist, o.bend, o.openAngle, o.tWrap, o.unwrapLead, o.armLag, bestCost);
    }
    FILE* f = fopen(argv[1], "w");
    const Result r = run(o, f);
    fclose(f);
    fprintf(stderr, "%s: somersault %.2f rev, twist %.2f rev, peak COM %.2f m, landing COM offset %.2f m, %s\n", argv[2], r.somersault, r.twist, r.peak,
            r.landErr, r.crashed ? ("CRASHED: " + r.why).c_str() : "landed");
    // a crash only after the cut point (cutAfter) still gives a usable clip; report it but succeed
    return (r.crashed && o.cutAfter <= 0) ? 1 : 0;
}
