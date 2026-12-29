// The player's own keys (Mads 2026-12-28): every game key can be changed in
// Settings > Controls. A key does one thing at a time: giving it to an action
// takes it from the one that had it, which gets the old key back (a swap), so
// two actions never share a key. Esc, Enter, F1-F5 and F11 stay as they are,
// and the menus keep the arrows, Enter, Space and Esc whatever is chosen, so
// nobody can lock themselves out.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace controls {

enum class Act {
    // in a pass
    TakeOff, Tuck, Straight, Pike, Twist, Handspring,
    // any time
    Reset, Replay, Camera, Zoom, Slow, Graphics, Sound, Help, ShowKeys, Difficulty, Screenshot,
    Count
};
constexpr int kActs = int(Act::Count);

struct Info {
    const char* id;      // in progress.txt
    const char* label;   // on the Controls page
    const char* about;
};
const Info& info(Act a);

using Keys = std::array<int, 2>;   // GLFW keys; -1 = none
Keys defaults(Act a);
const Keys& keys(Act a);
bool is(Act a, int key);           // the key is one of the action's
// Gives the key to the action, in place of the ones it had. The action that had
// the key before gets the old one (returned, or Act::Count if none had it).
Act set(Act a, int key);
void reset();                      // everything back to the default keys
bool reserved(int key);            // Esc, Enter, F1-F5, F11 and keys without a name
bool changed();                    // any key not the default

std::string keyName(int key);      // as printed on the player's keyboard ("-" where it is)
std::string name(Act a);           // the key to show for it ("Shift" for both Shift keys)
std::string names(Act a);          // all of its keys ("- or Keypad -")
// Writes the player's keys into a text that names the default keys (Space,
// Left, Up, Down, Shift, as whole words): "hold Up" -> "hold W".
std::string text(const std::string& s);

// progress.txt: one line "id key key" per changed action; unknown ids are left alone
std::vector<std::string> save();
void load(const std::vector<std::string>& lines);

}  // namespace controls
