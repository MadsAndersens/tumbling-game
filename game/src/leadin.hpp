// Kinematic run-up before the round-off: stand, sprint, hurdle, lunge and
// reach to the floor, ending exactly in the engine's round-off start state
// (hands touching the floor). The engine does not simulate the approach
// [LIMITATION in code/README], so this is animation, not physics: joint
// angles are driven procedurally on the same 16-segment body, and the last
// 0.25 s blends in joint space into the simulated entry pose.
#pragma once
#include "game.hpp"

struct RunUpStart {
    tumble::Pose entryPose;     // sim.motor().pose(0) right after reset
    tumble::Quat q0;            // pelvis orientation at t = 0
    tumble::Vec3 pelvis0;       // pelvis origin at t = 0
    tumble::Vec3 v0;            // COM velocity at t = 0
};

RunUpStart runUpStartFrom(const tumble::Simulator& sim);
// Samples for t in [-duration, 0), 240 Hz, to put in front of the timeline.
std::vector<Sample> makeRunUp(const RunUpStart& st, double duration = 4.35);
