// Physics unit tests: anthropometrics, conservation laws, analytic cases,
// track model, motor program and inverse dynamics. Plain asserts, no framework.
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "tumble/loads.hpp"
#include "tumble/sim.hpp"
using namespace tumble;

static int failures = 0, checks = 0;
static void check(bool ok, const std::string& what, double got, double want) {
    ++checks;
    printf("%s  %-62s got %12.6g  want %12.6g\n", ok ? "PASS" : "FAIL", what.c_str(), got, want);
    if (!ok) ++failures;
}
static void near(const std::string& what, double got, double want, double tol) {
    check(std::fabs(got - want) <= tol, what, got, want);
}
static void rel(const std::string& what, double got, double want, double relTol) {
    check(std::fabs(got - want) <= relTol * std::fabs(want), what, got, want);
}

static void testAnthropometrics() {
    BodyParams bp; bp.mass = 62; bp.height = 1.68;
    Body b(bp);
    near("total mass equals athlete mass", b.totalMass(), 62.0, 1e-9);
    Simulator sim(b);
    sim.motor() = MotorProgram(standingPose(), 0);
    sim.placeOnGround(0, Quat{}, {}, {});
    auto k = sim.kinematics();
    double vertex = -1;
    for (int i = 0; i < kNumSeg; ++i) vertex = std::max(vertex, (k.origin[i] + k.R[i] * b.segments()[i].distal).z);
    near("standing vertex height = stature (m)", vertex, 1.68, 1e-6);
    // Standing COM height is ~55-57% of stature in adult males (e.g. Winter 2009).
    check(sim.state().com.z / 1.68 > 0.54 && sim.state().com.z / 1.68 < 0.585, "standing COM height / stature in [0.54,0.585]",
          sim.state().com.z / 1.68, 0.56);
    // Whole-body transverse moments of inertia vs the research thread's values for
    // a 1.65 m 60 kg tumbler (de Leva based), scaled by m*h^2 to 62 kg 1.68 m.
    const double sc = (62.0 * 1.68 * 1.68) / (60.0 * 1.65 * 1.65);
    struct { const char* n; Pose p; double ref; } cases[] = {
        {"layout arms overhead", armsUpPose(), 12.09}, {"layout arms by side", standingPose(), 9.13},
        {"pike", pikePose(), 4.07}, {"tuck", tuckPose(), 2.97}};
    for (auto& c : cases) {
        auto a = b.aggregate(b.fk(c.p));
        rel(std::string("I_transverse ") + c.n + " (kg m^2, +-15%)", a.inertia(1, 1), c.ref * sc, 0.15);
    }
}

// The quick flight used for planning (stepFlight) is the motion of the dynamics.
static void testQuickFlight() {
    Body b;
    Simulator sim(b, {}, false);
    sim.motor() = MotorProgram(armsUpPose(), 0);
    sim.place({0, 0, 3}, Quat::fromAxisAngle({1, 0.3, 0.2}, 0.7), {2, 0.5, 5}, {0.5, 6, 1.5});
    sim.motor().moveTo(tuckPose(), 0.1, 0.2);
    sim.motor().moveDof(ShoulderL, 1, 2.5, 0.2, 0.15);
    sim.motor().moveTo(armsUpPose(), 0.5, 0.2);
    Simulator quick = sim;
    const Vec3 L0 = sim.state().L;
    for (int i = 0; i < 8000; ++i) sim.step(1e-4);
    for (int i = 0; i < 160; ++i) quick.stepFlight(5e-3);
    const Mat3 d = quick.state().q.toMat() * sim.state().q.toMat().transpose();
    near("quick flight, 0.8 s: orientation against the dynamics (deg)", std::acos(std::min(1.0, (d(0, 0) + d(1, 1) + d(2, 2) - 1) / 2)) * 180 / M_PI, 0, 0.2);
    near("quick flight: COM against the dynamics (m)", norm(quick.state().com - sim.state().com), 0, 1e-3);
    near("quick flight: angular momentum kept (kg m^2/s)", norm(quick.state().L - L0), 0, 1e-6);
    quick.stepFlight(-0.8);
    near("quick flight: back to the start (m)", norm(quick.state().com - Vec3{0, 0, 3}), 0, 1e-9);
}

// Flight with arbitrary joint motion: L and linear momentum must be conserved.
static void testFlightConservation() {
    Body b;
    Simulator sim(b);
    sim.motor() = MotorProgram(armsUpPose(), 0);
    sim.place({0, 0, 3}, Quat::fromAxisAngle({1, 0.3, 0.2}, 0.7), {2, 0.5, 5}, {0.5, 6, 1.5});
    sim.motor().moveTo(tuckPose(), 0.1, 0.2);
    sim.motor().moveDof(ShoulderL, 1, 2.5, 0.2, 0.15);
    sim.motor().moveDof(Lumbar, 2, 0.4, 0.25, 0.2);
    sim.motor().moveTo(armsUpPose(), 0.5, 0.2);
    const Vec3 L0 = sim.state().L, v0 = sim.state().vcom, c0 = sim.state().com;
    double maxDL = 0;
    const double dt = 2e-4;
    for (int i = 0; i < 5000; ++i) {
        sim.step(dt);
        maxDL = std::max(maxDL, norm(sim.state().L - L0));
    }
    const double T = sim.state().t;
    near("flight: |L - L0| / |L0| (3D, joints moving, RK4 0.2 ms)", maxDL / norm(L0), 0.0, 1e-3);
    const Vec3 cExp = c0 + v0 * T + Vec3{0, 0, -9.81} * (0.5 * T * T);
    near("flight: COM follows the ballistic parabola over 1 s (m)", norm(sim.state().com - cExp), 0.0, 1e-3);
    // angular momentum computed from segment velocities must equal the state's L
    auto k = sim.kinematics();
    Vec3 Lseg;
    for (int i = 0; i < kNumSeg; ++i) {
        const Mat3 Iw = k.R[i] * b.segments()[i].inertia * k.R[i].transpose();
        Lseg += Iw * k.segOmega[i] + cross(k.segCom[i] - sim.state().com, (k.segVel[i] - sim.state().vcom) * b.segments()[i].mass);
    }
    near("kinematics: sum of segment momenta reproduces L (rel)", norm(Lseg - sim.state().L) / norm(L0), 0.0, 1e-9);
    Vec3 P;
    for (int i = 0; i < kNumSeg; ++i) P += k.segVel[i] * b.segments()[i].mass;
    near("kinematics: sum of segment momenta reproduces M v_com (rel)", norm(P - sim.state().vcom * b.totalMass()) / norm(P), 0.0, 1e-9);
}

// Rigid (no joint motion) torque-free body in 3D: energy and L conserved,
// including the unstable intermediate-axis tumbling.
static void testRigidTorqueFree() {
    Body b;
    Simulator sim(b);
    sim.motor() = MotorProgram(armsUpPose(), 0);
    sim.place({0, 0, 50}, Quat{}, {0, 0, 0}, {0.05, 7, 0.02});  // near the intermediate (somersault) axis
    sim.gravity = {0, 0, 0};
    const double E0 = sim.kineticEnergy();
    const Vec3 L0 = sim.state().L;
    double maxDE = 0, minWy = 1e9;
    for (int i = 0; i < 20000; ++i) {
        sim.step(2e-4);
        if (i % 50 == 0) {
            maxDE = std::max(maxDE, std::fabs(sim.kineticEnergy() - E0));
            minWy = std::min(minWy, sim.kinematics().omegaRoot.y);
        }
    }
    near("torque-free body: relative energy drift over 4 s", maxDE / E0, 0.0, 1e-4);
    near("torque-free body: |L - L0| / |L0|", norm(sim.state().L - L0) / norm(L0), 0.0, 1e-6);
    // Without arm motion a straight body still has a slightly unstable somersault axis
    // (intermediate axis); the perturbation must stay physical (energy) - we only report.
    printf("INFO  intermediate-axis check: min somersault rate over 4 s = %.3f rad/s (start 7)\n", minWy);
}

// Tucking spins the body up by the inertia ratio (planar, conservation of L).
static void testTuckSpinUp() {
    Body b;
    Simulator sim(b);
    sim.motor() = MotorProgram(standingPose(), 0);
    sim.place({0, 0, 5}, Quat{}, {}, {0, 5, 0});
    const double w0 = sim.kinematics().omegaRoot.y;
    const double I0 = sim.kinematics().inertia(1, 1);
    sim.motor().moveTo(tuckPose(), 0.0, 0.2);
    for (int i = 0; i < 2000; ++i) sim.step(2e-4);  // 0.4 s, tuck finished
    const double w1 = sim.kinematics().omegaRoot.y, I1 = sim.kinematics().inertia(1, 1);
    rel("tuck spin-up: omega_tuck/omega_layout = I_layout/I_tuck", w1 / w0, I0 / I1, 1e-3);
}

// Elastic track (damping off): energy conserved through a bounce; static
// standing depression = m g / k_vertical.
static void testTrack() {
    Body b;
    {
        TrackParams tp; tp.cVert = 0; tp.cHoriz = 0;
        Simulator sim(b, tp);
        sim.motor() = MotorProgram(standingPose(), 0);
        sim.placeOnGround(0, Quat{}, {}, {});
        sim.shift({0, 0, 0.10});
        const double E0 = sim.totalEnergy();
        double maxDE = 0; bool bounced = false;
        for (int i = 0; i < 5000; ++i) {
            sim.step(1e-4);
            maxDE = std::max(maxDE, std::fabs(sim.totalEnergy() - E0));
            if (sim.inContact()) bounced = true;
        }
        check(bounced, "drop test: body reached the track", bounced, 1);
        near("drop test, undamped track: relative energy error", maxDE / E0, 0.0, 2e-3);
    }
    {
        Simulator sim(b);
        sim.motor() = MotorProgram(standingPose(), 0);
        sim.placeOnGround(0, Quat{}, {}, {});
        for (int i = 0; i < 40000; ++i) sim.step(1e-4);  // settle 4 s
        // average over the next 2 s (lightly damped track keeps ringing a little)
        double fz = 0, zmin = 0; int n = 0;
        for (int i = 0; i < 20000; ++i) {
            sim.step(1e-4);
            if (i % 10) continue;
            double z = 0;
            for (auto& c : sim.contacts()) fz += c.force.z;
            for (auto& p : sim.kinematics().cp) z = std::min(z, p.z);
            zmin += z; ++n;
        }
        fz /= n; zmin /= n;
        rel("standing: total vertical GRF = body weight (N)", fz, b.totalMass() * 9.81, 1e-3);
        // deepest point sinks by the floor depression mg/k plus its own sole compression
        const double s0 = b.totalMass() * 9.81 / sim.track().kVert;
        check(-zmin >= s0 * 0.99 && -zmin <= s0 + b.totalMass() * 9.81 / sim.track().kSole,
              "standing: depression in [mg/k_track, mg/k_track + mg/k_sole] (m)", -zmin, s0);
    }
}

static void testMotor() {
    MotorProgram m(standingPose(), 0);
    m.moveDof(KneeL, 0, 1.0, 0.0, 0.2);
    m.moveDof(KneeL, 0, 0.2, 0.1, 0.2);  // interrupt mid-way
    const double h = 1e-6;
    const double q0 = m.dof(KneeL, 0, 0.1 - h), q1 = m.dof(KneeL, 0, 0.1 + h);
    const double v0 = m.dofRate(KneeL, 0, 0.1 - h), v1 = m.dofRate(KneeL, 0, 0.1 + h);
    near("motor program: angle continuous at an interrupted transition", q1 - q0, 0.0, 1e-4);
    near("motor program: rate continuous at an interrupted transition", v1 - v0, 0.0, 1e-3);
    // numerical derivative matches analytic rate
    const double t = 0.17;
    near("motor program: analytic rate = d(angle)/dt", m.dofRate(KneeL, 0, t), (m.dof(KneeL, 0, t + h) - m.dof(KneeL, 0, t - h)) / (2 * h), 1e-4);
    MotorProgram m2(standingPose(), 0);
    m2.moveDof(HipL, 0, 3.0, 0.0, 0.01);  // asks for far too fast a motion
    double peak = 0;
    for (double tt = 0; tt < 0.5; tt += 1e-3) peak = std::max(peak, std::fabs(m2.dofRate(HipL, 0, tt)));
    check(peak <= m2.limits.maxSpeed + 1e-9, "motor program: joint speed limited to maxSpeed (rad/s)", peak, m2.limits.maxSpeed);
}

// Static inverse dynamics: arm held out horizontally in standing.
static void testInverseDynamics() {
    Body b;
    Simulator sim(b);
    Pose p = standingPose();
    p[ShoulderL] = {0, kPi / 2, 0};  // both arms abducted 90 deg (symmetric: no sway)
    p[ShoulderR] = {0, kPi / 2, 0};
    sim.motor() = MotorProgram(p, 0);
    sim.placeOnGround(0, Quat{}, {}, {});
    JointLoadMonitor mon(b);
    for (int i = 0; i < 30000; ++i) { sim.step(1e-4); mon.update(sim, 1e-4); }
    double avg = 0; int n = 0;
    for (int i = 0; i < 20000; ++i) { sim.step(1e-4); mon.update(sim, 1e-4); avg += mon.current()[ShoulderL]; ++n; }
    avg /= n;
    auto k = sim.kinematics();
    double mArm = 0; Vec3 mc;
    for (int s : {UpperArmL, ForearmL, HandL}) { mArm += b.segments()[s].mass; mc += k.segCom[s] * b.segments()[s].mass; }
    mc = mc / mArm;
    const double expected = mArm * 9.81 * std::hypot(mc.x - k.origin[ShoulderL].x, mc.y - k.origin[ShoulderL].y);
    rel("inverse dynamics: shoulder moment holding arm horizontal (N m)", avg, expected, 0.02);
}

// Torque-driven legs: track targets when unloaded; yield under load within strength.
static void testMuscles() {
    Body b;
    {
        Simulator sim(b);
        sim.motor() = MotorProgram(standingPose(), 0);
        sim.place({0, 0, 5}, Quat{}, {}, {0, 3, 0});
        sim.gravity = {0, 0, 0};
        sim.motor().moveTo(tuckPose(), 0.0, 0.25);
        for (int i = 0; i < 2500; ++i) sim.step(2e-4);  // 0.5 s
        near("free flight: knee follows the tuck target (rad)", sim.jointAngle(KneeL, 0), tuckPose()[KneeL].x, 0.05);
        near("free flight: hip follows the tuck target (rad)", sim.jointAngle(HipL, 0), tuckPose()[HipL].x, 0.05);
    }
    {
        // Land at 5.5 m/s with bent legs commanded to hold: the knees must give way
        // (eccentric limit), unlike an angle-driven leg.
        Simulator sim(b);
        Pose p = standingPose();
        p[KneeL] = p[KneeR] = {1.0, 0, 0};
        p[HipL] = p[HipR] = {0.5, 0, 0};
        p[AnkleL] = p[AnkleR] = {-0.2, 0, 0};
        sim.motor() = MotorProgram(p, 0);
        sim.placeOnGround(0, Quat{}, {0, 0, -5.5}, {});  // landing a double back (~5 m/s)
        sim.shift({0, 0, 0.002});
        double maxKnee = 0, maxTau = 0;
        for (int i = 0; i < 1500; ++i) {
            sim.step(2e-4);
            maxKnee = std::max(maxKnee, sim.jointAngle(KneeL, 0));
            maxTau = std::max(maxTau, std::fabs(sim.muscleTorques()[1]));
        }
        check(maxKnee > 1.0 + 0.1, "hard landing: knee yields > 0.1 rad beyond its target", maxKnee, 1.1);
        const auto& m = sim.muscles();
        check(maxTau <= m.ecc * m.joint[KneeL].T0neg + 1e-6, "hard landing: knee torque within eccentric strength (N m)", maxTau,
              m.ecc * m.joint[KneeL].T0neg);
    }
    {
        // Series elastic ankle (Yeadon & King 2002): isometric hold settles at
        // the SEC torque that equals the activated CE strength; a fast stretch
        // is taken by the tendon first, so torque rises at kSec * stretch.
        MuscleModel m;
        const double T0 = m.joint[AnkleL].T0pos;
        double qce = 0.0, dq = 0;
        for (int i = 0; i < 200000; ++i) { m.secTorque(AnkleL, 0.0, 0.0, qce, 0.05, 0.0, dq); qce += dq * 1e-5; }
        const double tau = m.secTorque(AnkleL, 0.0, 0.0, qce, 0.05, 0.0, dq);
        near("ankle SEC: isometric torque settles at PD demand (N m)", tau, std::min(T0, m.kp * 0.05), 1.0);
        // fully activated (target far away), joint dorsiflexed 0.1 rad in 5 ms
        qce = 0; double q = 0, maxTau = 0;
        for (int i = 0; i < 200000; ++i) { m.secTorque(AnkleL, 0.0, 0.0, qce, 1.0, 0.0, dq); qce += dq * 1e-5; }
        const double t0 = m.secTorque(AnkleL, 0.0, 0.0, qce, 1.0, 0.0, dq);
        for (int i = 0; i < 500; ++i) {
            q -= 20.0 * 1e-5;
            maxTau = std::max(maxTau, m.secTorque(AnkleL, q, -20.0, qce, 1.0, 0.0, dq));
            qce += dq * 1e-5;
        }
        check(maxTau > t0 + 0.5 * m.joint[AnkleL].kSec * 0.1 && maxTau <= m.ecc * T0 + 1.0,
              "ankle SEC: fast stretch loads the tendon, torque stays below eccentric max (N m)", maxTau, m.ecc * T0);
    }
}

// Free (torque-driven) shoulders switched back to prescribed in flight, as at
// hand takeoff: no jump in L or linear momentum (regression: the old motor
// track was used by the bias-acceleration central difference).
static void testFreeToPrescribed() {
    Body b;
    Simulator sim(b);
    sim.motor() = MotorProgram(armsUpPose(), 0);
    sim.place({0, 0, 3}, Quat::fromAxisAngle({0, 1, 0}, 2.5), {4, 0, 1}, {0, 9, 0});
    for (int sh : {ShoulderL, ShoulderR}) sim.setJointFree(sh, true);
    // the motor track drifts away from the free joint, as in hand support
    sim.motor().moveDof(ShoulderL, 0, 0.5, 0.0, 0.05);
    sim.motor().moveDof(ShoulderR, 0, 0.5, 0.0, 0.05);
    for (int i = 0; i < 250; ++i) sim.step(4e-4);
    const Vec3 L0 = sim.state().L, v0 = sim.state().vcom;
    const double t0 = sim.state().t;
    for (int sh : {ShoulderL, ShoulderR}) sim.setJointFree(sh, false);
    for (int i = 0; i < 100; ++i) sim.step(4e-4);
    const Vec3 vExp = v0 + Vec3{0, 0, -9.81} * (sim.state().t - t0);
    near("free -> prescribed shoulders in flight: |dL| / |L|", norm(sim.state().L - L0) / norm(L0), 0.0, 1e-3);
    near("free -> prescribed shoulders in flight: COM velocity jump (m/s)", norm(sim.state().vcom - vExp), 0.0, 1e-3);
}

int main() {
    testAnthropometrics();
    testFlightConservation();
    testQuickFlight();
    testFreeToPrescribed();
    testRigidTorqueFree();
    testTuckSpinUp();
    testTrack();
    testMotor();
    testInverseDynamics();
    testMuscles();
    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
