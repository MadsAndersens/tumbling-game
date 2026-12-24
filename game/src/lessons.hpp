// The controls one step at a time. Each lesson is one thing to do in a pass;
// while he runs, cue() says what to press now, and passed() looks at what came
// out of it.
#pragma once
#include <string>
#include <vector>
#include "game.hpp"

struct KeysHeld { bool left = false, up = false, down = false, shift = false; };

struct Lesson {
    const char* name;
    const char* goal;                  // one line: what to land
    std::vector<const char*> how;      // steps
    std::vector<const char*> keys;     // keycaps shown with it
    int at = 0;                        // the element that is the salto (0 = none): 1 is the first whip
    const char* hold = "";             // key held in it: "", "Left", "Up"
    int somersaults = 1, twists = 0;
    bool second = false;               // a second salto has to follow
    bool whole = false;                // eight elements, last one on the mat
    bool letGoEarly = false;           // the shape key comes up on the way, the twist goes on (Miller)
    int bit = 0;                       // where "done" is saved: stays the same when lessons are added between
    bool air = false;                  // on the air track of the gym, as every beginner
};
const std::vector<Lesson>& lessons();

struct Cue {
    std::string say;
    std::vector<std::string> keys;     // to press or hold now
    bool now = false;                  // the moment itself
    bool letGo = false;
};
// lead: how long before the best moment (s of the pass) "Space!" and "Let go!" are said
Cue lessonCue(const Lesson& l, const LiveRun& run, const Sample& shown, const KeysHeld& held, double lead);

// Did it work? why: what to do differently (or a word of praise).
bool lessonPassed(const Lesson& l, const PassOutcome& o, bool onMat, std::string& why);
