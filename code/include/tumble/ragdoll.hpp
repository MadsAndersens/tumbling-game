// The body after a crash. PassController plays a pass from clips and plans, a fall
// included, so every fall looked the same. A Ragdoll takes over the body as it is when
// he comes down wrong (pose and speed of every segment) and lets physics do the rest:
// 16 rigid segments on ball joints with the range of a gymnast's joints, a floor that
// throws him up again, and muscles that go limp on the floor and flail in the air. When
// he has come to rest he lets us know that he is still alive.
//
// Wilder than life on purpose [Mads, 2026-12-26: "allowed to look a little fun and wild"]:
// the floor gives more back the first times than a real one (Floor::bounce).
//
// The solver is extended position based dynamics with small steps (Müller and others,
// "Detailed Rigid Body Simulation with Extended Position Based Dynamics", 2020); the floor
// and the body against itself are springs with friction. The same start gives the same fall.
#pragma once
#include <array>
#include <utility>
#include <vector>
#include "tumble/body.hpp"
#include "tumble/sim.hpp"

namespace tumble {

class Ragdoll {
public:
    // A block he can fall on: its top at z, sides straight down.
    struct Block {
        double x0, x1, y0, y1, z;
        double k = 9000;        // N/m at each point that touches [GUESS]
        double bounce = 0;      // speed (m/s) at which it throws him up again the first time, 0 = it swallows the fall
    };
    struct Floor { std::vector<Block> blocks; double ground = -0.3; };   // ground: the hall floor beside them
    // The track, the run-up in front of it, the landing mat and the mats beside them, as they
    // are drawn (game/src/scene.hpp, Layout). trackEnd: x where the track meets the mat.
    static Floor hall(double trackEnd, bool airTrack);

    // from: his body now, with the speed of every segment (Simulator::kinematics()).
    // seed: which of the endings he gets, and how he waves his arms about.
    Ragdoll(const Body& body, const Kinematics& from, Floor floor, unsigned seed);

    void step(double dt);
    double time() const { return t_; }        // s since he came down
    bool done() const { return done_; }       // he lies still and the show is over

    // Segment frames, centre of mass and contact points (of Body::contacts(), then of the
    // trunk, head, arms and legs), as for a simulated body. A contact point is at z < 0
    // only as far as it presses the track or the landing mat in.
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
    struct Ball { int seg; Vec3 at; double r; Vec3 anchor; bool on = false; double f = 0, deep = 0; bool top = false; };
    struct Limb { int seg; Vec3 a, b; double r; };
    struct Pair { int a, b; double slack; };

    void substep(double h);
    void floorForces();
    void bodyForces();
    void muscles();
    void solveJoint(Joint& j, double h);
    void turnPair(Part& a, Part& b, const Vec3& turn, double h, double compliance, double most);
    void push(Part& p, const Vec3& at, const Vec3& f) { p.F += f; p.T += cross(at - p.x, f); }

    const Body& body_;
    Floor floor_;
    unsigned seed_;
    std::array<Part, kNumSeg> p_;
    std::vector<Joint> j_;
    std::vector<Ball> balls_;
    std::vector<Limb> limbs_;
    std::vector<Pair> pairs_;
    Pose first_, want_;
    std::array<Quat, kNumSeg> goal_;
    std::vector<std::pair<int, double>> show_;   // joints he uses at the end, and how hard
    double tone_ = 1;                   // how hard the muscles try, 0..1
    double t_ = 0, air_ = 0, still_ = 0, rest_ = -1, launch_ = 0;
    int bounces_ = 0;
    bool wasDown_ = false, loaded_ = true, onBack_ = true, done_ = false;
    Vec3 com_, vcom_;
};

}  // namespace tumble
