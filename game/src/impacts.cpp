#include "impacts.hpp"

#include "tumble/body.hpp"

#include <algorithm>
#include <cmath>

using namespace tumble;

namespace {
constexpr double kTouchForce = 60;    // N on a limb: it is down (lower, and the run-up's soft edges count twice)
constexpr double kRearm = 0.05;       // s off the floor before a limb can sound again
constexpr double kTogether = 0.045;   // s: two feet this close are one sound
constexpr double kBigFall = 3.3;      // m/s: down from a big salto, not from a whip
}

std::vector<audio::Hit> ImpactDetector::step(const Sample& s, const Layout& on) {
    static const Body body;
    const auto& cps = body.contacts();
    std::array<double, kLimbs> load{};
    std::array<double, kLimbs> x{};
    for (size_t j = 0; j < s.cp.size() && j < s.cpForce.size() && j < cps.size(); ++j) {
        const int seg = cps[j].seg;
        const int limb = seg == FootL ? FootLeft : seg == FootR ? FootRight : seg == HandL ? HandLeft : HandRight;
        load[limb] += s.cpForce[j];
        x[limb] = s.cp[j].x;
    }
    // the trunk has no contact points: a fall is heard when hips or chest get down to the floor
    load[Trunk] = std::min(s.o[Pelvis].z, s.o[Thorax].z) - on.ground(s.o[Pelvis].x, s.o[Pelvis].y) + (on.setup ? s.sMat : 0.f) < 0.22 ? 1e3 : 0;
    x[Trunk] = s.o[Pelvis].x;

    std::vector<audio::Hit> hits;
    const bool jump = !started_ || s.t < t_ || s.t - t_ > 0.25;
    for (int i = 0; i < kLimbs; ++i) {
        const bool now = load[i] > kTouchForce;
        if (jump) { down_[i] = now; lastDown_[i] = now ? s.t : -1e9; lastHit_[i] = -1e9; continue; }
        const bool hit = now && !down_[i] && s.t - lastDown_[i] > kRearm;
        down_[i] = now;
        if (now) lastDown_[i] = s.t;
        if (!hit) continue;
        lastHit_[i] = s.t;
        const bool foot = i == FootLeft || i == FootRight;
        const int other = i ^ 1;
        if (i != Trunk && s.t - lastHit_[other] < kTogether) continue;
        bool mat = x[i] > on.trackEnd, air = on.air;
        if (on.setup) {
            const int p = on.setup->at(x[i] - on.setupX);
            const PieceKind k = p < 0 ? PieceKind::Mat : on.setup->pieces[size_t(p)].kind;
            mat = k == PieceKind::Mat;
            air = k == PieceKind::AirTrack || k == PieceKind::MiniTramp || k == PieceKind::DoubleMini;   // (a bed: no recording of one, the dull thump comes nearest)
        }
        const double fall = std::max(0.0, fall_);
        audio::Hit h;
        if (i == Trunk) {
            h = {audio::Impact::Mat, 0.8f, 0.75f};
        } else if (foot && s.t < 0) {      // run-up: louder as he gets faster
            h = {audio::Impact::Step, float(0.12 + 0.05 * std::min(7.0, std::fabs(s.vcom.x)))};
        } else if (!foot) {
            h = {mat ? audio::Impact::Mat : audio::Impact::Hand, mat ? 0.4f : 0.5f};
        } else if (mat) {
            h = {audio::Impact::Mat, float(std::clamp(fall / 5.0, 0.12, 1.1))};
        } else if (fall > kBigFall) {
            h = {audio::Impact::Big, float(std::clamp(fall / 4.8, 0.8, 1.25))};
        } else {
            h = {audio::Impact::Feet, float(std::clamp(0.5 + 0.15 * fall, 0.5, 0.95))};
        }
        if (air && !mat && s.t >= 0 && i != Trunk) {   // air, no rods: a dull, deep thump
            h.kind = audio::Impact::Mat;
            h.gain *= 0.75f;
            h.rate = 0.8f;
        }
        // no two hits in a row sound alike: next recording, pitch up to 3% off
        h.variant = count_;
        h.rate *= 1.f + 0.015f * float((count_ * 3) % 5 - 2);
        ++count_;
        hits.push_back(h);
    }
    // the speed he comes down with, before the floor takes it
    fall_ = -s.vcom.z;
    t_ = s.t;
    started_ = true;
    return hits;
}
