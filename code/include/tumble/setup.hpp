// A freestyle setup: the equipment a pass goes over, one piece behind the other.
//
// Frame: x along the pass from the front edge of the first piece (0), heights in
// metres above the hall floor. The competition track's top is kTrackTop up, where the
// engine has z = 0: engine z = height - kTrackTop.
#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace tumble {

constexpr double kTrackTop = 0.30;
constexpr double kMiniBed = 0.60;      // the mini-tramp's bed, square, in the middle of its frame (TeamGym directives 2023)
constexpr double kDoubleBed = 0.92;    // width of the double mini's bed (maker's data, Eurotramp Ultimate)
constexpr double kMostLength = 54;      // of a whole setup, so that it fits into the smallest hall
constexpr double kDoubleSlope = 0.4;   // of the double mini's length that slopes (measured in the broadcast, +- 0.03)

enum class PieceKind {
    Run,          // run-up strip
    Track,        // sprung track (stands on boxes when it is higher than kTrackTop)
    AirTrack,     // inflated track; higher ones are several on top of each other
    MiniTramp,    // one bed, low at the front
    DoubleMini,   // a sloping bed, then a flat one
    Mat,          // landing mat
    Count
};

struct Piece {
    PieceKind kind = PieceKind::Track;
    double length = 0;        // m along the pass; for the two trampolines it is what pieceSpec says
    double height = 0;        // of its top above the hall floor; of the bed's far edge on the two trampolines
};

// What there is of each kind: sizes, and what the player may choose.
struct PieceSpec {
    const char* key;          // in files
    const char* name;         // on the screen
    double width;
    double length, minLength, maxLength, stepLength;   // usual, and what he may choose (min = max: it has one size)
    double height, minHeight, maxHeight, stepHeight;
    double front;             // height of the near edge (the two trampolines; the others are level: 0)
};
const PieceSpec& pieceSpec(PieceKind k);

// How deep (m) he may go into a soft landing mat [GUESS: to the knees and over; not down to the floor].
inline double matMost(const Piece& p) { return std::min(0.44, p.height - 0.12); }
Piece makePiece(PieceKind k);                       // of the usual size
double runFor(PieceKind next);                      // the usual run-up to that piece: 25 m to a trampoline

struct Setup {
    std::string name;
    std::vector<Piece> pieces;
    double start(int i) const;                      // where piece i begins (x, m); i = size: the end
    double length() const { return start(int(pieces.size())); }
    int at(double x) const;                         // the piece at x; -1 before the first and past the last
    // Straight into a mini-tramp he runs on the hall floor, with no strip under him (Mads 2026-12-26).
    bool runOnFloor() const { return pieces.size() > 1 && pieces[0].kind == PieceKind::Run && pieces[1].kind == PieceKind::MiniTramp; }
    double topAt(double x) const;                   // height of the surface at x, slopes included; 0 = hall floor
    double zAt(double x) const { return topAt(x) - kTrackTop; }   // ... in the engine's frame
    int next(PieceKind k, int from = 0) const;      // the first piece of this kind from `from` on, or -1
};

// Why a pass can't be done on it, in words for the player; empty if it can.
std::string setupProblem(const Setup& s);
// The ready-made ones.
const std::vector<Setup>& readySetups();
// Made up from a number: always one that can be done.
Setup randomSetup(unsigned seed);
// One line of text, for files and for passing on: "My setup: run 14; minitramp; track 12 0.9; mat 6"
std::string setupText(const Setup& s);
bool setupFromText(const std::string& text, Setup& out);

}  // namespace tumble
