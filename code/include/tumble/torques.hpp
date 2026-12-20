// Muscle torque generators for the torque-driven joints.
//
// Each free joint is driven by a pair of torque generators (flexor/extensor).
// Activation tracks the motor-program target with a PD law; the resulting
// torque is limited by a Hill-type torque-velocity relation (as in the
// torque-driven tumbling model of Yeadon & King 2002 / King & Yeadon 2004):
//   concentric:  T <= T0 * (wmax - w) / (wmax + G w)          (w = shortening speed)
//   eccentric:   T <= ecc * T0                                (lengthening)
// plus passive end-of-range stops (ligaments/bone).
#pragma once
#include <array>
#include "tumble/body.hpp"

namespace tumble {

struct JointStrength {
    double T0pos = 0, T0neg = 0;  // max isometric torque for + / - anatomical direction (N m)
    double lo = -1, hi = 1;       // passive range of motion (rad)
    double kSec = 0;              // series elastic stiffness (N m/rad); 0 = rigid tendon
};

struct MuscleModel {
    // [GUESS: elite male gymnast, order of magnitude from isovelocity
    // dynamometry used in Yeadon & King 2002 / King & Yeadon 2004 and
    // general strength literature. Index = joint.]
    std::array<JointStrength, kNumSeg> joint{};
    double wmax = 20.0;   // rad/s, max shortening speed
    double G = 3.0;       // curvature of the torque-velocity relation
    double ecc = 1.4;     // eccentric / isometric ratio
    double kp = 3000.0;   // N m/rad: activation gain toward the target (high = stiff tracking)
    double kd = 60.0;     // N m s/rad
    double kStop = 3000.0, cStop = 30.0;  // passive stops (N m/rad, N m s/rad); more damping is unstable at 0.4 ms with light feet
    // Per-joint scaling of kp / kd: the athlete can make a joint compliant
    // (e.g. yielding knees on landing) or stiff. 1 = default.
    std::array<double, kNumSeg> kpScale, kdScale;
    void resetGains() { kpScale.fill(1.0); kdScale.fill(1.0); }
    MuscleModel();

    // Net joint torque (anatomical sign) for current angle/rate and target angle/rate.
    double torque(int j, double q, double qd, double qT, double qdT) const;
    bool hasSec(int j) const { return joint[j].kSec > 0; }
    // Joint with a series elastic element (SEC): the contractile element (CE)
    // has its own angle qce; the joint torque is the SEC torque kSec (qce - q).
    // Activation comes from the same PD law on the joint angle; the CE then
    // shortens or lengthens at the speed at which the Hill relation carries the
    // SEC torque. Returns the joint torque (incl. passive stops) and dqce.
    double secTorque(int j, double q, double qd, double qce, double qT, double qdT, double& dqce) const;
    double aMin = 0.05;   // minimum activation used to invert the Hill relation (numerical floor)
};

}  // namespace tumble
