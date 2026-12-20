#include "tumble/loads.hpp"
#include <cmath>

namespace tumble {

StrengthLimits::StrengthLimits() {
    auto& m = maxMoment;
    m[Lumbar] = 600; m[Thoracic] = 600; m[Neck] = 120;
    m[ShoulderL] = m[ShoulderR] = 250;
    m[ElbowL] = m[ElbowR] = 150;
    m[WristL] = m[WristR] = 120;
    m[HipL] = m[HipR] = 500;
    m[KneeL] = m[KneeR] = 450;
    m[AnkleL] = m[AnkleR] = 350;
}

JointLoadMonitor::JointLoadMonitor(const Body& body) : body_(body) {
    const auto& segs = body.segments();
    for (int j = 1; j < kNumSeg; ++j)
        for (int i = 0; i < kNumSeg; ++i) {
            int a = i;
            while (a != -1 && a != j) a = segs[a].parent;
            inSub_[j][i] = (a == j);
        }
    reset();
}

void JointLoadMonitor::reset() { havePrev_ = false; cur_.fill(0); peak_.fill(0); }

void JointLoadMonitor::update(const Simulator& sim, double dt) {
    const auto& segs = body_.segments();
    const Kinematics k = sim.kinematics();
    std::array<Vec3, kNumSeg> H, V;
    for (int i = 0; i < kNumSeg; ++i) {
        const Mat3 Iw = k.R[i] * segs[i].inertia * k.R[i].transpose();
        H[i] = Iw * k.segOmega[i];
        V[i] = k.segVel[i];
    }
    if (havePrev_) {
        const auto& cps = body_.contacts();
        const auto& cs = sim.contacts();
        for (int j = 1; j < kNumSeg; ++j) {
            const Vec3 pj = k.origin[j];
            Vec3 M;
            for (int i = 0; i < kNumSeg; ++i) {
                if (!inSub_[j][i]) continue;
                const Vec3 dH = (H[i] - prevH_[i]) / dt;
                const Vec3 a = (V[i] - prevV_[i]) / dt;
                M += dH + cross(k.segCom[i] - pj, (a - sim.gravity) * segs[i].mass);
            }
            for (size_t c = 0; c < cps.size(); ++c)
                if (inSub_[j][cps[c].seg] && cs[c].active) M -= cross(k.cp[c] - pj, cs[c].force);
            const bool hinge = (j == ElbowL || j == ElbowR || j == KneeL || j == KneeR || j == AnkleL || j == AnkleR ||
                                j == WristL || j == WristR);
            const Vec3 axis = k.R[segs[j].parent].col(1);
            const double raw = hinge ? std::fabs(dot(M, axis)) : norm(M);
            // Low-pass (15 ms): impact transients are carried passively by soft
            // tissue and bones; muscles cannot respond faster than this anyway.
            const double a = dt / (0.015 + dt);
            cur_[j] += a * (raw - cur_[j]);
            peak_[j] = std::max(peak_[j], cur_[j]);
        }
    }
    prevH_ = H; prevV_ = V; havePrev_ = true;
}

double JointLoadMonitor::worstRatio(const StrengthLimits& lim, int* joint) const {
    double w = 0;
    for (int j = 1; j < kNumSeg; ++j) {
        if (lim.maxMoment[j] <= 0) continue;
        const double r = peak_[j] / lim.maxMoment[j];
        if (r > w) { w = r; if (joint) *joint = j; }
    }
    return w;
}

}  // namespace tumble
