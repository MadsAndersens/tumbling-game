// What stays between sessions: settings, lessons done, best passes with their
// replays, records. Plain files in the user's own data folder
// (TUMBLE_SAVE_DIR overrides it, for tests).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "career.hpp"
#include "game.hpp"
#include "venue.hpp"
#include "tumble/setup.hpp"

// A finished pass with everything needed to show and judge it again.
struct Recording {
    Timeline tl;
    PassOutcome out;
    double trackEnd = 0, extraRun = 0;
    uint32_t seed = 1;               // the judges' rounding (score::judge)
    bool airTrack = false;
    std::shared_ptr<const tumble::Setup> setup;   // freestyle: what he went over (such passes are not kept in a file)
    double setupX = 0;               // hall x of its front edge
    int venue = kWorlds;             // where it was done; replays from before there were venues are from the big arena
};

namespace save {

constexpr int kBest = 8;             // passes kept in the list, each with its replay

struct Best {
    double total = 0, D = 0, E = 0;
    long long when = 0;              // seconds since 1970
    uint32_t id = 0;                 // names the replay file
    int level = -1;                  // difficulty it was done on (-1: before there were levels)
    std::string skills;              // "3 whips, Miller, 2 whips, Triple back tuck"
};
struct Record { double value = 0; std::string skill; };

struct Data {
    bool muted = false, elite = false, keyHelp = false, lessonSlow = true, updates = true;
    int level = -1;   // difficulty 0 Easy, 1 Medium, 2 Hard (-1: not saved yet; an old "elite 1" means Hard)
    int camera = 0;                  // CameraRig mode
    double zoom = 1;
    uint32_t lessonsDone = 0;        // a bit per lesson (Lesson::bit)
    int passes = 0, stuck = 0;
    Record highest, hardest, fastest;   // m, difficulty of one skill, m/s
    career::Places place{};             // best place in each competition (0 = not finished yet)
    std::vector<Best> best;          // best first
    career::State career;
    std::vector<std::string> keys;   // the player's own keys, as controls::save() writes them (only those changed)
};

std::string directory();
Data load();
bool store(const Data& d);
// His own freestyle setups: setups.txt, a line each (tumble::setupText).
std::vector<tumble::Setup> loadSetups(size_t most);
bool storeSetups(const std::vector<tumble::Setup>& s);
bool writeReplay(uint32_t id, const Recording& r);
bool readReplay(uint32_t id, Recording& r);
// Puts a pass into the list if it is good enough (and its replay on disk).
// Returns its place from 0, or -1.
int addBest(Data& d, Best b, const Recording& r);

}  // namespace save
