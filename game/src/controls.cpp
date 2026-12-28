#include "controls.hpp"
#include <GLFW/glfw3.h>
#include <cctype>
#include <sstream>

namespace controls {
namespace {

const Info kInfo[kActs] = {
    {"take_off", "Take off", "Before a landing: the salto from it. Also starts the run and the round-off."},
    {"tuck", "Tuck", "Hold in the air. With Pike held as well: pike."},
    {"straight", "Straight", "Hold in the air: tight and straight, more somersaults."},
    {"pike", "Pike", "Hold together with Tuck in the air."},
    {"twist", "Twist", "Hold in the air: he twists for as long as you hold it."},
    {"handspring", "Back handspring", "Press after a whip or the round-off: a back handspring from the next landing."},
    {"reset", "Back to the start", "Stand at the start of the run-up again."},
    {"replay", "Replay", "The last pass again, slowly."},
    {"camera", "Camera", "The next camera."},
    {"zoom", "Zoom", "Nearer and farther (the mouse wheel zooms too)."},
    {"slow", "Slow motion", "Not in a competition."},
    {"graphics", "Graphics quality", "Low, medium or high."},
    {"sound", "Sound on and off", ""},
    {"help", "List of keys", "Shows and hides it during a pass."},
    {"show_keys", "Show the keys held", "Lights the keys you hold, to check that the keyboard sends them all."},
    {"difficulty", "Difficulty", "Easy, Medium or Hard."},
    {"screenshot", "Screenshot", "A picture, in the folder with your progress."},
};

// The key with "-" printed on it, wherever the keyboard has it (on a Danish
// one it is next to the right Shift): GLFW names keys by where they sit on a
// US keyboard. Asked once, after glfwInit.
int minusKey() {
    static const int k = [] {
        for (int c = GLFW_KEY_SPACE + 1; c <= GLFW_KEY_GRAVE_ACCENT; ++c) {
            if (glfwGetKeyScancode(c) <= 0) continue;   // (not a key GLFW knows)
            const char* n = glfwGetKeyName(c, 0);
            if (n && std::string(n) == "-") return c;
        }
        return int(GLFW_KEY_MINUS);
    }();
    return k;
}

std::array<Keys, kActs>& table() {
    static std::array<Keys, kActs> t = [] {
        std::array<Keys, kActs> d{};
        for (int i = 0; i < kActs; ++i) d[i] = defaults(Act(i));
        return d;
    }();
    return t;
}

bool printable(int k) { return k >= GLFW_KEY_SPACE + 1 && k <= GLFW_KEY_GRAVE_ACCENT; }

}  // namespace

const Info& info(Act a) { return kInfo[int(a)]; }

Keys defaults(Act a) {
    switch (a) {
        case Act::TakeOff: return {GLFW_KEY_SPACE, -1};
        case Act::Tuck: return {GLFW_KEY_LEFT, -1};
        case Act::Straight: return {GLFW_KEY_UP, -1};
        case Act::Pike: return {GLFW_KEY_DOWN, -1};
        case Act::Twist: return {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_RIGHT_SHIFT};
        case Act::Handspring: return {minusKey(), GLFW_KEY_KP_SUBTRACT};   // Mads 2026-12-28: the minus key
        case Act::Reset: return {GLFW_KEY_R, -1};
        case Act::Replay: return {GLFW_KEY_P, -1};
        case Act::Camera: return {GLFW_KEY_C, -1};
        case Act::Zoom: return {GLFW_KEY_Z, -1};
        case Act::Slow: return {GLFW_KEY_T, -1};
        case Act::Graphics: return {GLFW_KEY_G, -1};
        case Act::Sound: return {GLFW_KEY_M, -1};
        case Act::Help: return {GLFW_KEY_H, -1};
        case Act::ShowKeys: return {GLFW_KEY_K, -1};
        case Act::Difficulty: return {GLFW_KEY_A, -1};
        case Act::Screenshot: return {GLFW_KEY_F12, -1};
        default: return {-1, -1};
    }
}

const Keys& keys(Act a) { return table()[int(a)]; }

bool is(Act a, int key) { return key >= 0 && (keys(a)[0] == key || keys(a)[1] == key); }

bool reserved(int key) {
    return key < 0 || key == GLFW_KEY_ESCAPE || key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER || key == GLFW_KEY_F11 ||
           (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F5) || keyName(key).empty();
}

Act set(Act a, int key) {
    auto& t = table();
    if (reserved(key) || is(a, key)) { if (!reserved(key)) t[int(a)] = {key, -1}; return Act::Count; }
    const int old = t[int(a)][0];
    Act from = Act::Count;
    for (int i = 0; i < kActs; ++i) {
        Keys& k = t[i];
        if (k[1] == key) k[1] = -1;
        if (k[0] == key) {
            from = Act(i);
            k[0] = k[1] >= 0 ? k[1] : old;   // its other key, else the swap
            k[1] = -1;
            if (k[0] == old) for (int j = 0; j < kActs; ++j) if (j != i && t[j][1] == old) t[j][1] = -1;
        }
    }
    t[int(a)] = {key, -1};
    return from;
}

void reset() { for (int i = 0; i < kActs; ++i) table()[i] = defaults(Act(i)); }

bool changed() {
    for (int i = 0; i < kActs; ++i) if (table()[i] != defaults(Act(i))) return true;
    return false;
}

std::string keyName(int key) {
    switch (key) {
        case GLFW_KEY_SPACE: return "Space";
        case GLFW_KEY_LEFT: return "Left";
        case GLFW_KEY_RIGHT: return "Right";
        case GLFW_KEY_UP: return "Up";
        case GLFW_KEY_DOWN: return "Down";
        case GLFW_KEY_LEFT_SHIFT: return "Left Shift";
        case GLFW_KEY_RIGHT_SHIFT: return "Right Shift";
        case GLFW_KEY_LEFT_CONTROL: return "Left Ctrl";
        case GLFW_KEY_RIGHT_CONTROL: return "Right Ctrl";
        case GLFW_KEY_LEFT_ALT: return "Left Alt";
        case GLFW_KEY_RIGHT_ALT: return "Right Alt";
        case GLFW_KEY_LEFT_SUPER: return "Left Cmd";
        case GLFW_KEY_RIGHT_SUPER: return "Right Cmd";
        case GLFW_KEY_TAB: return "Tab";
        case GLFW_KEY_BACKSPACE: return "Backspace";
        case GLFW_KEY_INSERT: return "Insert";
        case GLFW_KEY_DELETE: return "Delete";
        case GLFW_KEY_HOME: return "Home";
        case GLFW_KEY_END: return "End";
        case GLFW_KEY_PAGE_UP: return "Page Up";
        case GLFW_KEY_PAGE_DOWN: return "Page Down";
        case GLFW_KEY_CAPS_LOCK: return "Caps Lock";
        case GLFW_KEY_KP_DECIMAL: return "Keypad .";
        case GLFW_KEY_KP_DIVIDE: return "Keypad /";
        case GLFW_KEY_KP_MULTIPLY: return "Keypad *";
        case GLFW_KEY_KP_SUBTRACT: return "Keypad -";
        case GLFW_KEY_KP_ADD: return "Keypad +";
        case GLFW_KEY_ENTER: return "Enter";
        case GLFW_KEY_ESCAPE: return "Esc";
        default: break;
    }
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F25) return "F" + std::to_string(key - GLFW_KEY_F1 + 1);
    if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) return "Keypad " + std::to_string(key - GLFW_KEY_KP_0);
    if (printable(key) || key == GLFW_KEY_WORLD_1 || key == GLFW_KEY_WORLD_2) {
        const char* n = glfwGetKeyScancode(key) > 0 ? glfwGetKeyName(key, 0) : nullptr;   // as printed on this keyboard
        std::string s = n ? n : "";
        if (s.empty() && key < 128) s = std::string(1, char(key));
        if (s.size() == 1) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
        return s;
    }
    return "";
}

std::string name(Act a) {
    const Keys& k = keys(a);
    if (k[0] == GLFW_KEY_LEFT_SHIFT && k[1] == GLFW_KEY_RIGHT_SHIFT) return "Shift";
    if (k[0] < 0) return k[1] >= 0 ? keyName(k[1]) : "-";
    return keyName(k[0]);
}

std::string names(Act a) {
    const Keys& k = keys(a);
    if (k[0] == GLFW_KEY_LEFT_SHIFT && k[1] == GLFW_KEY_RIGHT_SHIFT) return "Shift (left or right)";
    std::string s = k[0] >= 0 ? keyName(k[0]) : "";
    if (k[1] >= 0) s += (s.empty() ? "" : "  or  ") + keyName(k[1]);
    return s.empty() ? "none" : s;
}

std::string text(const std::string& s) {
    if (!changed()) return s;
    static const std::pair<const char*, Act> words[] = {
        {"Space", Act::TakeOff}, {"Left", Act::Tuck}, {"Up", Act::Straight}, {"Down", Act::Pike}, {"Shift", Act::Twist}};
    std::string out;
    for (size_t i = 0; i < s.size();) {
        bool done = false;
        if (i == 0 || !std::isalpha(static_cast<unsigned char>(s[i - 1])))
            for (const auto& w : words) {
                const size_t n = std::char_traits<char>::length(w.first);
                if (s.compare(i, n, w.first) == 0 && (i + n >= s.size() || !std::isalpha(static_cast<unsigned char>(s[i + n])))) {
                    out += name(w.second);
                    i += n;
                    done = true;
                    break;
                }
            }
        if (!done) out += s[i++];
    }
    return out;
}

std::vector<std::string> save() {
    std::vector<std::string> v;
    for (int i = 0; i < kActs; ++i)
        if (table()[i] != defaults(Act(i))) v.push_back(std::string(kInfo[i].id) + ' ' + std::to_string(table()[i][0]) + ' ' + std::to_string(table()[i][1]));
    return v;
}

void load(const std::vector<std::string>& lines) {
    reset();
    for (const auto& l : lines) {
        std::istringstream is(l);
        std::string id;
        int a = -1, b = -1;
        if (!(is >> id >> a >> b)) continue;
        for (int i = 0; i < kActs; ++i)
            if (id == kInfo[i].id) table()[i] = {a >= 0 && !reserved(a) ? a : -1, b >= 0 && !reserved(b) ? b : -1};
    }
    // a key in two actions (a hand-edited file): the first keeps it
    for (int i = 0; i < kActs; ++i)
        for (int s = 0; s < 2; ++s)
            for (int j = i + 1; j < kActs && table()[i][s] >= 0; ++j)
                for (int t = 0; t < 2; ++t) if (table()[j][t] == table()[i][s]) table()[j][t] = -1;
    for (int i = 0; i < kActs; ++i) if (table()[i][0] < 0 && table()[i][1] < 0) table()[i] = defaults(Act(i));   // never left without a key
}

}  // namespace controls
