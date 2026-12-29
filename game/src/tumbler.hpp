// The player's own tumbler: how he or she looks, and how he or she tumbles.
// Only data, names and the file it is saved in. The clothes are made in
// wardrobe.*, the style is put on the drawn body in style.*, and the screen to
// choose it all is Frontend's Screen::Tumbler (creator.cpp).
#pragma once
#include <array>
#include <string>
#include <vector>

// All numbers are places in the lists below; 0 is always the first choice.
struct Look {
    int body = 0;       // 0 man, 1 woman
    int head = 0;       // place among the heads of that body (heads())
    int hair = 0;       // hair colour, 0 = as on the head
    int skin = 0;       // skin tone, 0 = as on the head
    int top = 0;
    int legs = 0;
    int socks = 0;
    int wrists = 0;
    int pattern = 0;
    int main = 0, second = 1, third = 2;   // colours: top, pattern and edges, legs
    bool operator==(const Look& o) const;
    bool operator!=(const Look& o) const { return !(*this == o); }
};

// How far each habit goes, -1 .. 1; 0 is the tumbler as animated.
struct Style {
    float whipHeight = 0;   // low and fast .. high
    float whipArch = 0;     // flat .. arched
    float layoutArch = 0;   // hollow .. arched
    float pike = 0;         // open .. tight
    float tuck = 0;         // open .. tight
    float knees = 0;        // apart .. together (tuck)
    float arms = 0;         // wide .. close to the body
    bool operator==(const Style& o) const;
    bool operator!=(const Style& o) const { return !(*this == o); }
    bool plain() const { return *this == Style{}; }
};

struct Tumbler {
    Look look;
    Style style;
};

namespace tumbler {

struct Colour { const char* name; float r, g, b; };   // sRGB 0..1
struct Head { const char* name; const char* file; };  // file in figure/out/looks, empty = the head of the body itself
struct Preset { const char* name; const char* about; Style style; };

const std::vector<Colour>& kitColours();
const std::vector<Colour>& skinTones();               // [0] is "As it is"
const std::vector<Colour>& hairColours();             // [0] is "As it is"
const std::vector<Head>& heads(int body);
const std::vector<const char*>& tops(int body);
const std::vector<const char*>& legs(int body);
const std::vector<const char*>& patterns();
const std::vector<const char*>& socks();
const std::vector<const char*>& wrists();
const std::vector<Preset>& presets();
// What a slider does to him, in words: "Low", "A little arched", ...
std::string words(const char* low, const char* high, float v);

Look standard(int body);                              // the look a body starts with
void repair(Look& l);                                 // brings numbers from a file back into the lists
// dir: free play's folder or a career's (save::directory), each has its own tumbler.
Tumbler load(const std::string& dir);
bool store(const Tumbler& t, const std::string& dir);

}  // namespace tumbler
