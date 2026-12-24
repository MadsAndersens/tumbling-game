// Motor program: each joint DOF follows smooth (C1) cubic Hermite transitions
// toward targets. New targets start from the current angle AND angular velocity,
// so joint motion stays continuous whatever the player does.
#pragma once
#include <vector>
#include "tumble/body.hpp"

namespace tumble {

struct DofLimits {
    // Peak joint angular speed the athlete can produce (rad/s). A transition is
    // never shorter than needed to respect this. [GUESS: order of magnitude from
    // gymnastics kinematics literature; hips/knees ~ 15-20 rad/s peak]
    double maxSpeed = 18.0;
};

class MotorProgram {
public:
    MotorProgram();
    explicit MotorProgram(const Pose& initial, double t0 = 0);

    // Move all DOFs to `target` starting at time t, taking `duration` seconds
    // (lengthened if required by speed limits). `mask` selects joints (nullptr = all).
    void moveTo(const Pose& target, double t, double duration, const std::vector<int>* joints = nullptr);
    // Single joint, single component (0=flex,1=abd,2=rot)
    // Kinematic playback: from t the dof moves linearly from q at rate v
    // (no speed limit; overrides later transitions). setPose does all joints.
    void setLinear(int j, int c, double t, double q, double v);
    void setPose(const Pose& q, const Pose& v, double t);
    // Cubic Hermite from the current state to target, arriving with rate
    // targetRate (no speed limit; overrides later transitions). Chained, it
    // gives a C1 path through samples, so the prescribed accelerations stay
    // bounded (rest-to-rest steps between samples give momentum errors).
    void moveThrough(const Pose& target, const Pose& targetRate, double t, double duration, const std::vector<int>* joints = nullptr);
    void moveDof(int joint, int comp, double target, double t, double duration);
    // Restart a DOF from a given angle and rate (used when a torque-driven
    // joint hands control back to the program), heading to its current goal.
    void restartDof(int joint, int comp, double t, double q, double v, double duration);
    double goal(int joint, int comp) const { return dofs_[joint * 3 + comp].back().q1; }

    Pose pose(double t) const;
    Pose velocity(double t) const;  // analytic joint rates
    void both(double t, Pose& angles, Pose& rates) const;   // the two in one go
    double dof(int joint, int comp, double t) const;
    double dofRate(int joint, int comp, double t) const;

    void prune(double tKeep);  // drop transitions fully superseded before tKeep
    DofLimits limits;

private:
    struct Seg { double t0, T, q0, v0, q1, v1 = 0; };   // v1: end rate (Hermite)
    // [joint][comp] -> list of transitions, sorted by t0
    std::vector<std::vector<Seg>> dofs_;
    const Seg* active(int idx, double t) const;
    static void eval(const Seg& s, double t, double& q, double& v);
};

}  // namespace tumble
