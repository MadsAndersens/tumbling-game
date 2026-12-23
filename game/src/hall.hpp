// The competition hall round the track: floor, stage, stands, apparatus, rig.
#pragma once
#include <vector>
#include "env.hpp"

// Builds the whole static hall once, in the hall frame (see env.hpp).
void buildHall(std::vector<EnvPiece>& out);
