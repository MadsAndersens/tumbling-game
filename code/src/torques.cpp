#include "tumble/torques.hpp"
#include <algorithm>
#include <cmath>

namespace tumble {

MuscleModel::MuscleModel() {
    resetGains();
    // + direction = anatomical + (hip flexion, knee flexion, ankle plantarflexion)
    for (int j : {HipL, HipR}) joint[j] = {250, 450, -0.6, 2.7};      // flexors / extensors
    for (int j : {KneeL, KneeR}) joint[j] = {180, 450, -0.05, 2.6};   // flexors / extensors
    for (int j : {AnkleL, AnkleR}) joint[j] = {350, 100, -0.6, 1.3};  // plantar / dorsiflexors (dorsiflexion to ~34 deg with the knee bent)
    // Shoulder flexion (torque-driven during hand support only): flexors /
    // extensors per side. [GUESS: order of Wilson, King & Yeadon 2006 shoulder
    // flexion T0 190 N m for an elite athlete; gymnasts are stronger.] Range
    // allows the arm behind the head (flexion > pi) as in support phases.
    for (int j : {ShoulderL, ShoulderR}) joint[j] = {200, 220, -1.2, 3.9};
    // Ankle series elastic stiffness of the tumbling model of Yeadon & King
    // (2002), 465 N m/rad [SOURCED; reference JSON track_model_yeadon_king_2002].
    for (int j : {AnkleL, AnkleR}) joint[j].kSec = 465;
}

double MuscleModel::secTorque(int j, double q, double qd, double qce, double qT, double qdT, double& dqce) const {
    const auto& s = joint[j];
    const double tSec = s.kSec * (qce - q);           // transmitted torque
    const double pd = kp * kpScale[j] * (qT - q) + kd * kdScale[j] * (qdT - qd);
    const double sgn = pd >= 0 ? 1.0 : -1.0;          // active group's direction
    const double T0 = sgn > 0 ? s.T0pos : s.T0neg;
    const double a = std::clamp(std::fabs(pd) / T0, aMin, 1.0);
    // load of the active group relative to its activated isometric strength
    const double r = std::max(0.0, sgn * tSec) / (a * T0);
    double w;  // CE shortening speed of the active group
    if (r <= 1.0) w = wmax * (1.0 - r) / (1.0 + G * r);
    else w = -std::min(wmax, (r - 1.0) / (ecc - 1.0) + (r > ecc ? 50.0 * (r - ecc) : 0.0));
    dqce = sgn * w;
    // Overload (load above the eccentric maximum): the muscle gives way. Its CE
    // lengthens at least as fast as the joint does, so the tendon (SEC) cannot
    // wind up further and store a large spring torque during an impact, and it
    // relaxes back towards ecc * a * T0. (Before this, the CE lengthening speed
    // was capped at wmax; a hard landing drove the joint faster than that and
    // the ankle SEC wound up to ~2.6 kN m, then catapulted the body off the mat.)
    if (r > ecc) {
        const double relax = std::min(wmax, 50.0 * (r - ecc));
        dqce = sgn * std::min(-1.0, sgn * qd) - sgn * relax;
    }
    double tau = tSec;
    if (q < s.lo) tau += kStop * (s.lo - q) - cStop * std::min(0.0, qd);
    if (q > s.hi) tau -= kStop * (q - s.hi) + cStop * std::max(0.0, qd);
    return tau;
}

double MuscleModel::torque(int j, double q, double qd, double qT, double qdT) const {
    const auto& s = joint[j];
    double tau = kp * kpScale[j] * (qT - q) + kd * kdScale[j] * (qdT - qd);
    const double T0 = tau >= 0 ? s.T0pos : s.T0neg;
    const double w = tau >= 0 ? qd : -qd;  // shortening speed of the active muscle group
    double Tmax;
    if (w >= 0) Tmax = std::max(0.0, T0 * (wmax - w) / (wmax + G * w));
    else Tmax = T0 * (1.0 + (ecc - 1.0) * std::min(1.0, -w / 1.0));
    tau = std::clamp(tau, -Tmax, Tmax);
    // passive end-of-range stops
    if (q < s.lo) tau += kStop * (s.lo - q) - cStop * std::min(0.0, qd);
    if (q > s.hi) tau -= kStop * (q - s.hi) + cStop * std::max(0.0, qd);
    return tau;
}

}  // namespace tumble
