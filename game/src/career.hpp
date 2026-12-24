// The tumbler's career: experience points (XP) from training and competitions,
// and the five qualities they are spent on. No skill is ever locked. A beginner
// may try a Miller, and comes up short. What each quality does to the pass is
// the engine's (tumble::Athlete, ../code); what it is worth to the judges is in
// score.cpp. All numbers here are our own choices [GUESS], set by playing.
#pragma once
#include <array>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "score.hpp"

namespace career {

constexpr int kQualities = 5;
constexpr int kSteps = 10;            // from a club beginner (0) to world class (10)

struct Quality { const char* key; const char* name; const char* feel; const char* what; };
const std::array<Quality, kQualities>& qualities();   // speed, strength, rotation, technique, style

struct State {
    int xp = 0;                       // to spend
    int earned = 0;                   // in all
    std::array<int, kQualities> steps{};
    bool guest = false;               // free training with the world-class tumbler instead of his own (no XP)
    bool airTrack = true;             // free training is on the air track, where everybody starts: higher, slower, five skills
    bool movedOn = false;             // he has shown that he is ready for the real track
    std::set<std::string> landed;     // skills landed at least once
};

// XP for the step after `step`; 0 when there is none left.
int price(int step);
bool train(State& s, int quality);    // buys the next step; false if it can't
int stepsDone(const State& s);        // of kQualities * kSteps
const char* rank(const State& s);     // "Club tumbler" .. "World class"
tumble::Athlete athlete(const State& s);
tumble::Athlete worldClass();

struct Gain {
    std::vector<std::pair<std::string, int>> parts;   // what for, how much
    int total = 0;
    void add(const std::string& what, int xp);
};
// A pass in free training or a competition (level: 0 Easy, 1 Medium, 2 Hard).
// Marks what he landed for the first time.
Gain forPass(State& s, const score::Card& c, int level);
// The end of a competition: his place in the last final he was in.
Gain forPlace(int event, int place, bool medalFinal);
// Ready for the real track: a whole pass on the air track that ends with a double
// on his feet. True once; free training moves over then.
bool movesOn(State& s, const score::Card& c, int skills);
Gain forLesson();                     // done for the first time
void earn(State& s, const Gain& g);

}  // namespace career
