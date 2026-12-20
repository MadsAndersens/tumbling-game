#include "tumble/io.hpp"
#include <cmath>
namespace tumble {
void printReports(const PassController& pc, FILE* out) {
    fprintf(out, "%-17s %6s %6s %7s %6s %6s %6s %7s %6s %6s %6s %6s %7s\n", "skill", "tTD", "tc[s]", "GRFpk",
            "vx", "vz", "Ly", "flight", "peakZ", "somer", "twist", "vLand", "trunkL");
    fprintf(out, "  (strength: worst peak joint moment / limit)\n");
    for (auto& r : pc.reports()) {
        fprintf(out, "%-17s %6.3f %6.3f %7.0f %6.2f %6.2f %6.1f %7.3f %6.2f %6.2f %6.2f %6.2f %7.1f\n", skillName(r.id),
                r.tStart, r.contactTime, r.peakGrf, r.vTakeoff.x, r.vTakeoff.z, r.LTakeoff.y, r.flightTime, r.peakCom,
                r.somersault, r.twist, r.vLandVert, r.trunkAngleLand);
        fprintf(out, "  strength %.2f at %s (%.0f N m), facing at landing %.0f deg, pre-hand flight %.3f s\n", r.strengthRatio,
                segName(r.worstJoint), r.peakMoment[r.worstJoint], r.facingLand, r.preHandFlight);
    }
    const auto& last = pc.reports().back();
    if (!pc.crashed() && last.id == SkillId::Landing)
        fprintf(out, "Landing: COM %.2f m from middle of feet -> %s\n", last.comOverFeet,
                last.stuck ? "stuck" : (last.comOverFeet > 0 ? "steps/falls backward" : "steps/falls forward"));
    if (pc.crashed()) fprintf(out, "CRASH: %s\n", pc.crashReason().c_str());
    else fprintf(out, "Pass completed.\n");
}
void writeFramesJson(const std::string& path, const Body& body, const std::vector<Frame>& frames, const PassController& pc) {
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return;
    fprintf(f, "{\"segments\":[");
    for (int i = 0; i < kNumSeg; ++i) fprintf(f, "%s\"%s\"", i ? "," : "", segName(i));
    fprintf(f, "],\"parents\":[");
    for (int i = 0; i < kNumSeg; ++i) fprintf(f, "%s%d", i ? "," : "", body.segments()[i].parent);
    fprintf(f, "],\"skills\":[");
    for (size_t i = 0; i < pc.reports().size(); ++i) fprintf(f, "%s\"%s\"", i ? "," : "", skillName(pc.reports()[i].id));
    fprintf(f, "],\"crashed\":%s,\"frames\":[\n", pc.crashed() ? "true" : "false");
    for (size_t n = 0; n < frames.size(); ++n) {
        const auto& fr = frames[n];
        fprintf(f, "%s{\"t\":%.4f,\"skill\":%d,\"com\":[%.4f,%.4f,%.4f],\"seg\":[", n ? ",\n" : "", fr.t, fr.skill, fr.com.x, fr.com.y, fr.com.z);
        for (int i = 0; i < kNumSeg; ++i)
            fprintf(f, "%s[%.4f,%.4f,%.4f,%.4f,%.4f,%.4f]", i ? "," : "", fr.origin[i].x, fr.origin[i].y, fr.origin[i].z,
                    fr.distal[i].x, fr.distal[i].y, fr.distal[i].z);
        double fz = 0; for (auto& g : fr.grf) fz += g.z;
        fprintf(f, "],\"grf\":%.1f}", fz);
    }
    fprintf(f, "]}\n");
    fclose(f);
}
}
