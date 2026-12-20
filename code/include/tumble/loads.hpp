// Inverse dynamics: net joint moments implied by the prescribed motion and the
// ground forces. Used as a realism check: an angle-driven model will execute
// any motion, so techniques must be checked against human strength.
#pragma once
#include <array>
#include "tumble/sim.hpp"

namespace tumble {

// Peak net joint moment an elite male tumbler can produce (N m, per joint).
// [GUESS: order of magnitude from isovelocity dynamometry of gymnasts used in
// torque-driven tumbling models (King & Yeadon) and general strength data;
// eccentric moments can exceed these by ~40%.] Index = joint (child segment).
struct StrengthLimits {
    std::array<double, kNumSeg> maxMoment{};
    StrengthLimits();
};

class JointLoadMonitor {
public:
    explicit JointLoadMonitor(const Body& body);
    void reset();
    // Call once after every simulator step.
    void update(const Simulator& sim, double dt);
    // Moment about the joint's flexion axis for hinges (elbow, knee, ankle,
    // wrist) and full magnitude for ball joints.
    const std::array<double, kNumSeg>& current() const { return cur_; }
    const std::array<double, kNumSeg>& peak() const { return peak_; }
    void clearPeak() { peak_.fill(0); }
    // Highest ratio of peak moment to strength limit, and which joint.
    double worstRatio(const StrengthLimits& lim, int* joint = nullptr) const;

private:
    const Body& body_;
    std::array<std::array<bool, kNumSeg>, kNumSeg> inSub_{};  // inSub_[j][i]: seg i in subtree of joint j
    std::array<Vec3, kNumSeg> prevH_{}, prevV_{};
    bool havePrev_ = false;
    std::array<double, kNumSeg> cur_{}, peak_{};
};

}  // namespace tumble
