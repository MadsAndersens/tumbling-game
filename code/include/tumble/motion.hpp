// Whole-body reference motion on one time base: pelvis path, pelvis
// orientation and every joint angle, sampled at a fixed step. Used where the
// body follows a traced or hand-posed movement exactly (the round-off) instead
// of the per-phase joint curves in clip.hpp.
//
// File format (JSON), the same clip files the pose tool and the video work use:
//   { "name", "dt", "events": {name: seconds}, "frames": [ {"t", "p": [x,y,z],
//     "q": [w,x,y,z], "a": [[flex, abd, rot] x 16]} ] }
// p = pelvis origin (m, world), q = pelvis orientation, a = tumble::Pose (rad)
// in Seg order. tools/clip2inc.py turns such a file into the compiled-in table.
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "tumble/body.hpp"

namespace tumble {

class Simulator;

struct MotionFrame {
    Vec3 p;
    Quat q;
    Pose a;
};

// Everything needed to put the body into a motion at one instant.
struct MotionState {
    Vec3 p, v;    // pelvis origin and its velocity
    Quat q;
    Vec3 w;       // pelvis angular velocity (world)
    Pose a, ad;   // joint angles and rates
};

class RefMotion {
public:
    using Events = std::vector<std::pair<std::string, double>>;
    RefMotion(std::string name, double t0, double dt, std::vector<MotionFrame> frames, Events events);
    // Reads the JSON format above. Throws std::runtime_error.
    static RefMotion load(const std::string& path);

    const std::string& name() const { return name_; }
    double t0() const { return t0_; }
    double t1() const { return t0_ + dt_ * double(frames_.size() - 1); }
    const std::vector<MotionFrame>& frames() const { return frames_; }
    const Events& events() const { return events_; }
    double event(const std::string& name) const;   // throws if missing

    // State at time t: smooth (C1) between the samples, clamped to [t0, t1].
    MotionState at(double t) const;
    // Kinematic step of dt that takes the simulator to time t of the pass,
    // which is time t * rate of the motion (rate 1 = as traced). Both count
    // from the same event, t = 0.
    // (`up`, at the speed `upRate`: as much higher than recorded, where the floor gives under his hands)
    void drive(Simulator& sim, double t, double dt, double rate = 1.0, double up = 0.0, double upRate = 0.0) const;

private:
    std::string name_;
    double t0_, dt_;
    std::vector<MotionFrame> frames_;
    Events events_;
};

// A motion from the tables tools/clip2inc.py writes (k<Name>Frames, k<Name>Dofs, k<Name>Events).
template <class Frames, class Dofs, class EventTable>
RefMotion motionFromTable(std::string name, double t0, double dt, const Frames& frames, const Dofs& dofs, const EventTable& events) {
    std::vector<MotionFrame> fr;
    for (const auto& r : frames) {
        MotionFrame c;
        c.p = {r[0], r[1], r[2]};
        c.q = {r[3], r[4], r[5], r[6]};
        int k = 7;
        for (const auto& d : dofs) c.a[d[0]][d[1]] = r[k++];
        fr.push_back(c);
    }
    RefMotion::Events ev;
    for (const auto& e : events) ev.push_back({e.name, e.t});
    return RefMotion(std::move(name), t0, dt, std::move(fr), std::move(ev));
}

// The round-off, from the last running step (right foot) through the hurdle,
// back foot, front foot and hands to the feet landing together. Left leg and
// left hand lead. t = 0 when the first hand touches, first palm at x = 0,
// track centre y = 0. Events: rightFootDown, rightFootOff, backFootDown,
// frontFootDown, backFootOff, frontFootOff, firstHand, secondHand,
// firstHandOff, handsOff, feetDown. Traced from competition video (README).
const RefMotion& roundOffMotion();
constexpr double kRoundOffRunSpeed = 6.5;   // m/s: run speed the round-off was traced at

// Vertical floor load at each contact point (N) that the motion implies: what
// the acceleration of the centre of mass needs, shared by the points on the floor.
std::vector<double> contactLoads(const Body& body, const RefMotion& m, double t);

}  // namespace tumble
