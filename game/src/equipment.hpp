// The equipment of a freestyle setup (tumble/setup.hpp), as it stands in the hall:
// tracks, plateaus, mini-tramp, double mini and mat.
#pragma once
#include <vector>
#include "env.hpp"
#include "tumble/setup.hpp"

// x0: where the setup's front edge is in the world. Heights are the engine's (0 = top of
// the competition track). Every piece carries its place in the setup (EnvPiece::piece).
void buildEquipment(const tumble::Setup& s, float x0, std::vector<EnvPiece>& out);
