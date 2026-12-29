// The body after a crash. PassController plays a pass from clips and plans, a fall
// included, so every fall looked the same. A Ragdoll takes over the body as it is when
// he comes down wrong (pose and speed of every segment) and lets physics do the rest:
// 16 rigid segments on ball joints with the range of a gymnast's joints, on a floor that
// gives. He goes limp and stays where he comes to lie [Mads, 2026-12-26].
//
// The solver is extended position based dynamics with small steps (Müller and others,
// "Detailed Rigid Body Simulation with Extended Position Based Dynamics", 2020); the floor
// and the body against itself are springs with friction. The same start gives the same fall.
#pragma once
#include <array>
#include <vector>
#include "tumble/body.hpp"
#include "tumble/setup.hpp"
#include "tumble/sim.hpp"

namespace tumble {

class Ragdoll {
public:
    // A block he can fall on: its top at z, sides straight down. A sloping one is at z at x0
    // and `rise` higher at x1.
    struct Block {
        double x0, x1, y0, y1, z;
        double k = 9000;        // N/m at each point that touches [GUESS]
        bool gives = false;     // its top is drawn pressed in where he lies
        double rise = 0;
        double thick = 0;       // m, soft foam: he goes in as deep as this before something firm stops him (0: not soft)
        double top(double x) const { return z + rise * (x - x0) / (x1 - x0); }
    };
    struct Floor { std::vector<Block> blocks; double ground = -0.3; };   // ground: the hall floor beside them
    // The track, the run-up in front of it, the landing mat and the mats beside them, as they
    // are drawn (game/src/scene.hpp, Layout). trackEnd: x where the track meets the mat.
    static Floor hall(double trackEnd, bool airTrack);
    // The pieces of a freestyle setup, its front edge at x0.
    static Floor course(const Setup& s, double x0);

    // from: his body now, with the speed of every segment (Simulator::kinematics()).
    Ragdoll(const Body& body, const Kinematics& from, Floor floor);

    void step(double dt);
    double time() const { return t_; }        // s since he came down
    bool done() const { return done_; }       // he lies still

    // Segment frames, centre of mass and contact points (of Body::contacts(), then of the
    // trunk, head, arms and legs), as for a simulated body. A contact point is lower
    // than the track (or the piece of the setup) at its x only as far as it presses that in.
    struct View {
        std::array<Mat3, kNumSeg> R;
        std::array<Vec3, kNumSeg> origin;
        Vec3 com, vcom;
        std::vector<Vec3> cp;
        std::vector<double> force;
    };
    View view() const;

    // For tests: how far the joints are pulled apart (m), how fast the fastest segment moves (m/s).
    double jointGap() const;
    double fastest() const;

private:
    struct Part { Vec3 x, v, w; Quat q; double m, im; Vec3 I, iI; Vec3 F, T; };
    struct Joint {
        int a, b; Vec3 ra, rb;          // parent and child, the joint in their frames from the centre of mass
        Quat mid;                       // middle of the range, child in the parent's frame
        double sx, sy, tw0, tw;         // how far the limb swings sideways and forward from there, its turn: middle and range (rad)
        double slack;                   // how far outside he was when it began: let in bit by bit
        double k, most;                 // muscles: N m/rad, N m
    };
    struct Ball { int seg; Vec3 at; double r; Vec3 anchor; bool on = false; double f = 0, deep = 0; bool top = false; double z = 0; };
    struct Limb { int seg; Vec3 a, b; double r; };
    struct Pair { int a, b; double slack; };

    void substep(double h);
    void floorForces();
    double topAt(double x, double y) const;   // of the highest block there
    void bodyForces();
    void muscles();
    void solveJoint(Joint& j, double h);
    void turnPair(Part& a, Part& b, const Vec3& turn, double h, double compliance, double most);
    void push(Part& p, const Vec3& at, const Vec3& f) { p.F += f; p.T += cross(at - p.x, f); }

    const Body& body_;
    Floor floor_;
    std::array<Part, kNumSeg> p_;
    std::vector<Joint> j_;
    std::vector<Ball> balls_;
    std::vector<Limb> limbs_;
    std::vector<Pair> pairs_;
    Pose first_, want_;
    std::array<Quat, kNumSeg> goal_;
    double tone_ = 1;                   // how hard the muscles try, 0..1
    double t_ = 0, still_ = 0, rest_ = -1;
    bool wasDown_ = false, done_ = false;
    Vec3 com_, vcom_;
};

}  // namespace tumble
