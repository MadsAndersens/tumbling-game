// What stays between sessions: settings, lessons done, best passes with their
// replays, records, and the careers. Plain files in the user's own data folder
// (TUMBLE_SAVE_DIR overrides it, for tests). Settings and free play are in the
// folder itself, every career in a folder of its own: careers/1, careers/2, ...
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

// The folder to use, `now`. The first time, the progress from when the game was called Power Tumbling is
// copied there from `before`, which stays as it is. If that fails, `before` is used.
std::string adopt(const std::string& now, const std::string& before);

constexpr int kBest = 8;             // passes kept in the list, each with its replay

struct Best {
    double total = 0, D = 0, E = 0;
    long long when = 0;              // seconds since 1970
    uint32_t id = 0;                 // names the replay file
    int level = -1;                  // difficulty it was done on (-1: before there were levels)
    std::string skills;              // "3 whips, Miller, 2 whips, Triple back tuck"
};
struct Record { double value = 0; std::string skill; };

// What has been done in free play, or in one career.
struct Book {
    uint32_t lessonsDone = 0;        // a bit per lesson (Lesson::bit)
    int passes = 0, stuck = 0;
    Record highest, hardest, fastest;   // m, difficulty of one skill, m/s
    std::vector<Best> best;          // best first
};

constexpr int kCareers = 8;          // as many as fit on the screen
constexpr int kNameLength = 20;      // letters in the name of a career

struct Career : Book {
    int id = 0;                      // names its folder; from 1
    std::string name;
    career::State state;
    career::Places place{};          // best place in each competition (0 = not finished yet)
};

struct Data {
    bool muted = false, elite = false, keyHelp = false, lessonSlow = true, updates = true;
    int level = -1;   // difficulty 0 Easy, 1 Medium, 2 Hard (-1: not saved yet; an old "elite 1" means Hard)
    int camera = 0;                  // CameraRig mode
    double zoom = 1;
    Book free;                       // free play, and the lessons outside a career
    bool freeAir = false;            // free play is on the air track
    std::vector<Career> careers;
    int current = 0;                 // id of the career played last
    std::vector<std::string> keys;   // the player's own keys, as controls::save() writes them (only those changed)
};

std::string directory(int career = 0);   // 0: settings and free play
// Progress from before there were several careers becomes the first one.
Data load();
bool store(const Data& d);           // all but the careers
bool store(const Career& c);
std::string cleanName(const std::string& s);        // what the game can write, and not too long
Career& newCareer(Data& d, const std::string& name);
void forget(Data& d, int id);        // the career and its files, for good
bool writeReplay(const std::string& dir, uint32_t id, const Recording& r);
bool readReplay(const std::string& dir, uint32_t id, Recording& r);
// The player's own freestyle setups: setups.txt beside the settings, a line each (tumble::setupText).
std::vector<tumble::Setup> loadSetups(size_t most);
bool storeSetups(const std::vector<tumble::Setup>& s);
// Puts a pass into the list if it is good enough (and its replay on disk).
// Returns its place from 0, or -1.
int addBest(Book& d, const std::string& dir, Best b, const Recording& r);

}  // namespace save
