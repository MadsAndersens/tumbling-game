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
#include "tumbler.hpp"

namespace career {

constexpr int kQualities = 5;
constexpr int kSteps = 10;            // from a club beginner (0) to world class (10)

struct Quality { const char* key; const char* name; const char* feel; const char* what; };
const std::array<Quality, kQualities>& qualities();   // speed, strength, rotation, technique, style

struct State {
    int xp = 0;                       // to spend
    int earned = 0;                   // in all
    std::array<int, kQualities> steps{};
    bool airTrack = true;             // his training is on the air track: higher, slower, five skills
    bool trackOpen = false;           // his own tumbler may go on the eight-skill track (see missing())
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
// Marks what he landed for the first time. A last salto onto his hands pays nothing for its difficulty.
Gain forPass(State& s, const score::Card& c, int level);
// Mads 2026-12-29: the harder the difficulty, the more XP; the judges' score stays the same.
double levelPays(int level);          // what a pass, a new skill and a place are multiplied by
void byLevel(Gain& g, int level);     // adds that as a part of its own: "Easy -14", "Hard 23"
// The end of a competition: his place in the last final he was in.
Gain forPlace(int event, int place, bool medalFinal);
// Mads 2026-12-24: the eight-skill track has to be opened in the career, by
// getting on in the competitions and with some speed, strength and technique.
// The rest of the ladder: a medal in each competition opens the next.
constexpr std::array<int, kQualities> kTrackNeeds = {3, 3, 2, 3, 0};   // steps of each quality [GUESS]
constexpr int kEvents = 5;            // Gym open, Regional air track cup, Club cup, National championship, World final
constexpr int kAirEvents = 2;         // the first ones are on the air track
using Places = std::array<int, kEvents>;   // best place in each, 0 = none yet
bool medal(int place);
// What is still missing for the eight-skill track, in words; empty when open.
std::vector<std::string> missing(const State& s, const Places& p);
// To call after a competition or an upgrade: true when the track opens now.
bool opensTrack(State& s, const Places& p);
// Why he can't enter a competition yet; empty when he can.
std::string lockedBecause(const State& s, const Places& p, int event);
Gain forLesson();                     // done for the first time
void earn(State& s, const Gain& g);

// Mads 2026-12-24: his own way of tumbling (Style, "Your tumbler") depends on what
// he can do: low and fast whips take the speed and the technique for them. Which
// quality opens which end of a slider, and how fast, is ours [GUESS]: a quarter of
// the way for every two steps, all of it from 8 on. The loose ends (flat whips,
// open tucks and pikes, knees apart, wide arms) are open to everybody.
struct Reach { float Style::*part; int end; std::vector<int> needs; };   // end -1 or 1; needs: qualities
const std::vector<Reach>& reaches();
float reach(const State& s, float Style::*part, int end);      // 0..1, how far he gets towards that end
Style within(const State& s, const Style& wish);               // the wish as far as he can do it
// What the next bit towards that end takes ("Run-up speed 4 and Technique 4"); empty when it is all open.
std::string reachNeeds(const State& s, float Style::*part, int end);

}  // namespace career
