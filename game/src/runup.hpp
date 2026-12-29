// The run-up: standing start with a loose shake of the arms, six accelerating
// steps, then the traced last steps and hurdle of the round-off, down to the
// first hand on the floor (t = 0, hand at x = 0). It is recorded whole-body
// movement (tumble::RefMotion), not simulated. The engine takes over at t = 0
// inside the same movement (tumble::roundOffMotion), so there is no seam.
// Where the steps come from: game/README.md, "The run-up".
#pragma once
#include "game.hpp"

struct RunUp {
    std::vector<Sample> samples;   // 240 Hz, from standing to just before the first hand (t < 0)
    double handX = 0;              // where the first hand lands in the hall
};

// extraSteps: two more running steps before the hurdle, for a player who asks
// for the round-off late. The start stays where it is in the hall, so the run
// takes longer and the hands land further on.
// pace: how fast he runs next to the best (1), PassController::runPace.
RunUp makeRunUp(const tumble::Body& body, bool extraSteps, double pace = 1);

// Left toe-off where the run either goes into the hurdle or takes the two
// extra steps: the last moment to ask for the short run (s, t < 0; at pace 1).
double runUpLeaveTime();

// The same moment seen dt later and dx further down the hall.
void shiftSample(Sample& s, double dt, double dx);

// The run-up to a trampoline of a setup, down to the feet on the bed (t = 0): the same run and
// a hurdle onto both feet (tumble::runOntoBed). room: metres from the start of the strip to the bed; he
// runs as many steps more as fit into it, at the speed he has by then.
std::vector<Sample> makeRunToBed(const tumble::Body& body, const tumble::FrontSalto::Setting& s, double floor, double room, double pace = 1);
