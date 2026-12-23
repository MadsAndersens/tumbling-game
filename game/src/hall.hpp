// The competition hall round the track: floor, stage, stands, apparatus, rig.
#pragma once
#include <vector>
#include "env.hpp"

// Stands: the same block on both long sides. Row r has its front edge at
// standRowY(side, r) and its floor (under the feet) at standRowZ(r).
constexpr int   kStandRows = 16;
constexpr float kStandRowDepth = 0.85f;
constexpr float kStandRowRise = 0.45f;
constexpr float kStandZ0 = 0.9f;            // floor of the first row
constexpr float kStandYNeg = -14.0f;        // front edge of row 0 on the -y side
constexpr float kStandYPos = 14.5f;         // ... and on the +y side
constexpr float kStandX0 = -46.f, kStandX1 = 14.f;
constexpr int   kStandAisles = 4;
constexpr float kStandAisleX[kStandAisles] = {-34.f, -22.f, -10.f, 2.f};   // centres
constexpr float kStandAisleW = 1.2f;
constexpr float kSeatPitch = 0.5f;          // seat to seat along a row
constexpr float kSeatHeight = 0.43f;        // top of the seat above the row floor
constexpr float kSeatBack = 0.58f;          // centre of the seat behind the row's front edge
constexpr float standRowZ(int r) { return kStandZ0 + kStandRowRise * r; }
constexpr float standRowY(int side, int r) { return side < 0 ? kStandYNeg - kStandRowDepth * r : kStandYPos + kStandRowDepth * r; }
// Centre of a seat across the hall, on side -1 or +1.
constexpr float seatY(int side, int r) { return standRowY(side, r) + (side < 0 ? -kSeatBack : kSeatBack); }
// Seats stand in kStandAisles + 1 sections; section k holds seatsIn(k) seats,
// the centre of seat i is seatX(k, i).
constexpr float sectionX0(int k) { return k == 0 ? kStandX0 : kStandAisleX[k - 1] + kStandAisleW / 2; }
constexpr float sectionX1(int k) { return k == kStandAisles ? kStandX1 : kStandAisleX[k] - kStandAisleW / 2; }
constexpr int   seatsIn(int k) { return int((sectionX1(k) - sectionX0(k) - 0.1f) / kSeatPitch); }
constexpr float seatX(int k, int i) { return (sectionX0(k) + sectionX1(k) - kSeatPitch * seatsIn(k)) / 2 + kSeatPitch * (i + 0.5f); }

// Vomitory: a way out through the stands (no seats) in rows [0, kVomRows) of
// the +y and -y side, between these x.
constexpr float kVomX0 = -36.4f, kVomX1 = -31.6f;
constexpr int   kVomRows = 5;
constexpr bool  seatFree(int k, int i, int r) { return r < kVomRows && seatX(k, i) > kVomX0 - 0.3f && seatX(k, i) < kVomX1 + 0.3f; }   // true: there is no seat

// Judges' dais on the -y side: chairs included, the crowd seats people there.
constexpr int   kJudges = 5;
constexpr float kJudgeX[kJudges] = {-7.f, -5.f, -3.f, -1.f, 1.f};
constexpr float kJudgeY = -12.4f;           // chair centres, facing +y
constexpr float kDaisZ = 0.1f;              // dais top
constexpr float kJudgeSeatZ = kDaisZ + 0.45f;

// The low stage in front of the wave wall: x -47.4 .. kStageX1, |y| < 12.6.
constexpr float kStageX1 = -45.4f, kStageZ = kFloorZ + 0.36f;

// Top of the flat mats beside the track (|y| < 3, x -36..0) above the floor: the
// strips and words there lie on them. Set to 0 if those mats are gone.
constexpr float kSideMatTop = 0.05f;

// Builds the whole static hall once, in the hall frame (see env.hpp).
void buildHall(std::vector<EnvPiece>& out);
