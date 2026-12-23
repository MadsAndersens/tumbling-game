// Hybrid multibody simulation.
// - Prescribed joints (arms, spine, neck, hip abduction/rotation) follow the
//   MotorProgram exactly (angle-driven, Yeadon 1990 style).
// - Free joints (hip, knee and ankle flexion of both legs by default) are
//   torque-driven: muscle torque generators track the MotorProgram targets with
//   limited, velocity-dependent strength (torques.hpp), so legs yield on impact.
// Equations of motion are built with Kane's method from numerically evaluated
// velocity Jacobians of every segment: M(q) u' = Q, with generalized speeds
// u = (root linear velocity, root angular velocity, free joint rates).
// Ground (tumbling track) = series sole springs on one lumped track spring
// (Yeadon & King 2002) with Coulomb-limited tangential springs.
#pragma once
#include <array>
#include <functional>
#include <vector>
#include "tumble/body.hpp"
#include "tumble/motor.hpp"
#include "tumble/torques.hpp"

namespace tumble {

struct TrackParams {
    // Feet: the track is a lumped pair of damped linear springs (vertical and
    // horizontal) acting at the feet, as in Yeadon & King (2002), whose values
    // were fitted to an elite gymnast on a tumbling track. The total stiffness
    // is shared equally among the foot contact points currently touching.
    double kVert = 75528;      // N/m  (Yeadon & King 2002)
    double cVert = 124;        // N s/m
    double kHoriz = 57052;     // N/m
    double cHoriz = 226;       // N s/m
    double kSole = 2.0e5;      // N/m per foot point: heel pad / forefoot soft tissue [GUESS]
    double dampRamp = 0.01;    // m: damping ramps in over the first cm of depression
    double mu = 1.0;           // friction coefficient bare feet/hands on carpet [GUESS]
    // Hands: one point per hand on the same sprung track. Per hand: half the
    // track's vertical stiffness (Yeadon & King 2002; the track rebounds under
    // the hands as under the feet) and light damping. The old near-critically
    // damped 22.5 kN/m let the hands sink 15-19 cm and gave no repulsion
    // (visual QA, 2026-12-20). [Track values sourced; sharing between hands
    // and the small extra arm/wrist compliance are GUESSES]
    double kHand = 37764;      // N/m per hand (75528 / 2)
    double cHand = 150;        // N s/m per hand
    // Landing mat (FIG: 0.3 m thick landing area at the end of the track).
    // [GUESS: soft, heavily damped; typical of 20-30 cm gymnastics landing mats]
    double kMat = 100000;       // N/m (lumped, feet)
    double cMat = 2500;        // N s/m
    double kMatH = 100000;      // N/m horizontal (foam shear) [GUESS]
    double cMatH = 2500;       // N s/m: foam is lossy, so near-critical damping [GUESS]
    // The mat surface is a massless node between the sole springs (kSole) and
    // the foam (kMat parallel to cMat), with its depression as a state
    // variable. The damper therefore acts through the sole, not directly on
    // the light foot, and the foam recovers slowly after unloading (natural
    // hysteresis, little rebound). The earlier lumped model put cMat straight
    // on the foot points; with a ~1 kg foot that time constant (0.4 ms) was the
    // step size, and the feet chattered and catapulted the body off the mat.
    double matUnload = 0.3;    // unloading spring force / loading spring force (foam hysteresis) [GUESS]
};

struct State {
    double t = 0;
    Vec3 com, vcom;     // world
    Quat q;             // root (pelvis) orientation, world
    Vec3 L;             // angular momentum about COM, world
};

struct ContactState {
    bool active = false;
    Vec3 anchor;        // tangential spring anchor (world, z ignored)
    Vec3 force;         // last force
};

struct Kinematics {
    // World-frame results of one evaluation.
    std::array<Mat3, kNumSeg> R;
    std::array<Vec3, kNumSeg> origin;    // joint positions
    std::array<Vec3, kNumSeg> segCom;
    std::array<Vec3, kNumSeg> segVel;     // segment COM velocity
    std::array<Vec3, kNumSeg> segOmega;   // segment angular velocity
    std::vector<Vec3> cp, cpVel;         // contact points
    Vec3 omegaRoot;                      // world
    Mat3 inertia;                        // whole-body about COM, world
    Vec3 com;
};

class Simulator {
public:
    // torqueDrivenLegs = false gives the purely angle-driven model.
    Simulator(const Body& body, TrackParams track = {}, bool torqueDrivenLegs = true);

    const State& state() const { return s_; }     // derived view (COM, L, ...)
    double time() const { return x_.t; }
    void setTime(double t) { x_.t = t; refresh(); }
    void shift(const Vec3& d) { x_.p0 += d; refresh(); }
    MotorProgram& motor() { return motor_; }
    const MotorProgram& motor() const { return motor_; }
    const Body& body() const { return body_; }
    const TrackParams& track() const { return track_; }
    void setOnLandingMat(bool on) { onMat_ = on; }
    const std::vector<ContactState>& contacts() const { return cs_; }
    MuscleModel& muscles() { return muscles_; }
    const std::vector<int>& freeJoints() const { return free_; }
    // Switch a joint's flexion DOF between torque-driven (free) and prescribed
    // by the motor program, keeping angle and rate continuous.
    void setJointFree(int joint, bool free);
    bool isFree(int joint) const;
    // Actual angle / rate of a joint DOF (free joints from the state).
    double jointAngle(int joint, int comp) const;
    double jointRate(int joint, int comp) const;
    const std::vector<double>& muscleTorques() const { return lastTau_; }

    // Place the body: root orientation, COM position/velocity and root angular
    // velocity; joints (free ones too) start at the motor program's values.
    void place(const Vec3& com, const Quat& q, const Vec3& vcom, const Vec3& omegaRoot);
    // Place body so its lowest contact point touches z=0.
    void placeOnGround(double comX, const Quat& q, const Vec3& vcom, const Vec3& omegaRoot);

    void step(double dt);
    // Free flight with every joint prescribed (no contact, no external force):
    // the COM follows its parabola and the root turns so that the angular
    // momentum about the COM stays the same. The motion step() gives, for a
    // hundredth of its cost (one step may take several ms, or go back in
    // time). contacts: also note what touches the floor (without force).
    // plan: the direction of the root is taken from there on, so that a long
    // flight ends where its plan did (a straight body turning head over heels
    // is unstable: rounding errors alone would twist him off his feet).
    // direction of the root every h from t0; given: as recorded (played as it
    // is), else worked out from the momentum (which then fills in between)
    struct FlightPlan { double t0 = 0, h = 0; std::vector<Quat> q; bool given = false; };
    void stepFlight(double dt, bool contacts = false, const FlightPlan* plan = nullptr);
    // What the joints do in the next T seconds of such a flight, at the ends
    // and in the middle of n steps: the body's inertia and the angular momentum
    // of the joint motion alone, in the root's axes. How the root turns for any
    // spin at the start follows from this in microseconds.
    struct FlightShape { double h = 0; std::vector<Mat3> I; std::vector<Vec3> L; };
    FlightShape flightShape(double T, int n) const;
    // Kinematic step: the root (pelvis origin position/velocity, orientation,
    // angular velocity) is set from outside, joints from the motor program;
    // contacts are updated (forces reported) but do not move the body.
    void stepKinematic(double dt, const Vec3& p0, const Vec3& v0, const Quat& q, const Vec3& w0);
    Kinematics kinematics() const;

    // Extra external torque (world) on the pelvis, e.g. hand-support yaw torque
    // in the round-off (see skills.cpp). Called during each derivative evaluation.
    std::function<Vec3(const State&, const Kinematics&, const std::vector<Vec3>& forces)> extTorque;
    // Extra external force (world) at the pelvis centre of mass, e.g. the
    // landing balance assist (see skills.cpp). Called in each derivative
    // evaluation with the contact forces of that evaluation.
    std::function<Vec3(const State&, const Kinematics&, const std::vector<Vec3>& forces)> extForce;
    // Contact guidance (skills.cpp, PassController::installGuide): force at the
    // pelvis COM and torque, added to extForce / extTorque.
    std::function<Vec3(const State&, const Kinematics&, const std::vector<Vec3>& forces)> guideForce, guideTorque;

    bool inContact() const;
    bool handsInContact() const;
    bool feetInContact() const;
    double kineticEnergy() const;
    double totalEnergy() const;   // KE + gravitational PE + spring PE (muscle work not included)
    Vec3 gravity{0, 0, -9.81};

    // Full generalized state
    struct XState {
        double t = 0;
        Vec3 p0, v0, w0;            // pelvis origin position/velocity, angular velocity (world)
        Quat q;                     // pelvis orientation
        std::vector<double> qf, qfd;  // free joint angles/rates
        std::vector<double> qce;      // contractile-element angles (joints with a series elastic element)
        double sMat = 0;              // landing-mat surface depression (m)
    };
    const XState& xstate() const { return x_; }

private:
    struct Deriv { Vec3 dp, dv, dw; Quat dq; std::vector<double> dqf, dqfd, dqce; double dsMat = 0; };
    // Kinematics for state x. withPrescribedRates=false zeroes the motor's joint
    // rates (used for Jacobian columns). Pose angles always from motor+state.
    void kinAt(const XState& x, bool withPrescribedRates, Kinematics& k, bool points = true) const;   // points: the contact points as well
    Deriv deriv(const XState& x, std::vector<Vec3>* forcesOut = nullptr, std::vector<double>* tauOut = nullptr) const;
    void contactForces(const Kinematics& k, double sMat, std::vector<Vec3>& F) const;
    void footSolve(const Kinematics& k, double sMat, std::vector<double>& f, double& sDep, double& vFloor) const;
    Vec3 rootSpin(const XState& x, const Vec3& L) const;   // root angular velocity that gives the momentum L
    Vec3 jointMomentum(const XState& x, Mat3& I) const;    // angular momentum of the joint motion alone (root at rest), and the inertia
    void refresh();                 // recompute s_ from x_
    void contactBookkeeping();      // contact anchors/forces at x_, then refresh
    Pose currentPose(const XState& x, Pose* rates, bool withPrescribedRates) const;

    const Body& body_;
    TrackParams track_;
    bool onMat_ = false;
    MotorProgram motor_;
    MuscleModel muscles_;
    std::vector<int> free_;         // joint index of each free DOF (flexion component)
    XState x_;
    State s_;
    std::vector<ContactState> cs_;
    std::vector<double> lastTau_;
};

}  // namespace tumble
