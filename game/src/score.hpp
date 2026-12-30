// Judging a pass by the FIG Code of Points 2025-2028 (tumbling): difficulty
// from what was landed, execution from how it looked, penalties.
//
// Difficulty is the rule book's formula (section 16.1), checked against the
// published difficulty table in tests/score_test.cpp. Execution is what a real
// panel does with what the simulation shows: a small loss on every element, and
// faults for what is measured in the pass (timing of the kick-out, height, body
// line, the landing). Six judges round it to tenths in their own way, and per element
// the two middle marks count.
#pragma once
#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <vector>
#include "game.hpp"

namespace score {

constexpr int kElements = 8;          // a pass has eight elements (15.1)
constexpr int kJudges = 6;

// Difficulty of one salto: whole somersaults, half twists, shape (Open and
// Tight are both the straight position).
double saltoDifficulty(int somersaults, int halfTwists, tumble::Shape shape);

struct Fault {
    double value;                     // tenths a strict judge would take
    std::string text;                 // "Let go 0.12 s late"
};

struct Element {
    std::string name;
    int somersaults = 0, halfTwists = 0;
    double difficulty = 0;            // what counts (0 when not counted)
    double worth = 0;                 // what it would have counted
    double bonus = 0;                 // +1 for a very hard element after the first (16.1.8)
    std::string notCounted;           // why it did not count, empty if it did
    std::vector<Fault> faults;        // largest first
    std::array<double, kJudges> marks{};   // deduction of each judge
    double deduction = 0;             // sum of the two middle marks
    double height = 0;                // highest point of the centre of mass (m)
    double takeoff = 0, land = 0;     // s
    double x0 = 0, x1 = 0;            // along the track (m)
    std::string key;                  // for the no-repeats rule across passes
};

struct Card {
    std::vector<Element> elements;
    int valid = 0;                    // elements that count, at most 8
    Fault landing{0, ""};
    double landingDeduction = 0;      // two middle marks
    std::vector<Fault> penalties;
    double D = 0, E = 0, P = 0, total = 0;
    double maxE = 0;                  // 20 for a full pass, 2 less per missing element
    bool fell = false, onMat = false;
    bool hands = false;               // came down onto his hands and got up again
    // The one thing that cost the most, in the player's words. Empty when clean.
    std::string advice;
};

// seed: the judges' personal rounding (the same pass and seed give the same
// marks). used: keys of elements shown in an earlier pass of the same
// competition: they may not be repeated.
// training: a pass that ends without a salto is not penalised, only told so.
// The whips run on by themselves, so while practising it is rarely a choice.
Card judge(const PassOutcome& o, const Timeline& tl, double trackEnd, uint32_t seed = 1, const std::set<std::string>* used = nullptr, bool training = false);

// The judges of free play, the same for every pass, so that scores can be compared (../../scoreboard).
// 3: of the first 400 panels the one nearest to the average (25 passes: 0.00 off, a panel is typically 0.17 off).
constexpr uint32_t kFreePlayJudges = 3;

// A free-play pass played again from its keys, and judged.
struct Replayed { bool done = false; PassOutcome out; Timeline tl; double trackEnd = 0, extraRun = 0; Card card; };
Replayed replay(const KeyLog& k);

std::string skillList(const PassOutcome& o);   // "3 whips, Miller, 2 whips, Triple back tuck"
std::string fixed(double v, int decimals);

}  // namespace score
