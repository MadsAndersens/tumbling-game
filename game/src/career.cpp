#include "career.hpp"
#include <algorithm>
#include <cmath>

namespace career {

const std::array<Quality, kQualities>& qualities() {
    static const std::array<Quality, kQualities> q = {{
        {"speed", "Run-up speed", "Faster into the round-off and through the whips.",
         "He runs in faster and his whips reach a higher top speed. Big skills fit earlier in the pass, and the last one goes higher."},
        {"strength", "Strength", "Higher saltos from the same speed.",
         "He gets more height out of the speed he has: more time in the air for everything he does up there."},
        {"rotation", "Rotation", "Turns and twists faster.",
         "He turns faster in the tuck, the pike and the straight position, and twists faster. Doubles, triples and Millers come round in time."},
        {"technique", "Technique", "Timing forgives more, and he keeps his speed.",
         "A press a little early or late still gives a good takeoff, and a kick-out a little off still lands. He carries more speed out of skills and whips."},
        {"style", "Style", "Cleaner lines, so the judges take less off.",
         "Knees and feet together, arms still, a long line. The judges take less off every skill. Timing and height stay the same."},
    }};
    return q;
}

int price(int step) { return step < 0 || step >= kSteps ? 0 : 60 * (step + 1); }

bool train(State& s, int q) {
    if (q < 0 || q >= kQualities) return false;
    const int p = price(s.steps[q]);
    if (p == 0 || s.xp < p) return false;
    s.xp -= p;
    ++s.steps[q];
    return true;
}

int stepsDone(const State& s) {
    int n = 0;
    for (int v : s.steps) n += v;
    return n;
}

const char* rank(const State& s) {
    const int n = stepsDone(s);
    return n >= kQualities * kSteps ? "World class" : n >= 36 ? "International tumbler" : n >= 22 ? "National tumbler" : n >= 10 ? "Regional tumbler" : "Club tumbler";
}

tumble::Athlete athlete(const State& s) {
    auto v = [&](int i) { return double(std::clamp(s.steps[i], 0, kSteps)) / kSteps; };
    tumble::Athlete a;
    a.speed = v(0); a.strength = v(1); a.rotation = v(2); a.technique = v(3); a.style = v(4);
    return a;
}

tumble::Athlete worldClass() { return {}; }

void Gain::add(const std::string& what, int xp) {
    if (xp <= 0) return;
    parts.push_back({what, xp});
    total += xp;
}

// About 30 for a clean single at the end of a pass, 45 for a double, 150 for one that wins the World
// final. All fifty steps cost 16500: some two hundred passes, with
// competitions and new skills.
Gain forPass(State& s, const score::Card& c, int level) {
    Gain g;
    if (c.elements.empty()) return g;
    double v = c.total + 8 * c.D;
    if (c.fell) v *= 0.5;
    g.add("Pass", std::max(5, int(std::lround(v))));
    if (level >= 2) g.add("Hard", int(std::lround(0.3 * v)));
    for (const auto& e : c.elements)
        if (e.somersaults > 0 && e.notCounted.empty() && s.landed.insert(e.name).second)
            g.add("First " + e.name, int(std::lround(20 + 20 * e.worth)));
    return g;
}

Gain forPlace(int event, int place, bool medalFinal) {
    static const int win[kEvents] = {80, 200, 300, 500, 1000};
    Gain g;
    if (place < 1) return g;
    const double share = !medalFinal ? 0.1 : place == 1 ? 1.0 : place == 2 ? 0.6 : place == 3 ? 0.4 : 0.25;
    static const char* names[] = {"Gold", "Silver", "Bronze", "Fourth place"};
    g.add(medalFinal ? names[std::clamp(place, 1, 4) - 1] : "Taking part", int(std::lround(share * win[std::clamp(event, 0, kEvents - 1)])));
    return g;
}

namespace {
const char* const kMedalIn[kEvents] = {"the Gym open", "the Regional air track cup", "the Club cup", "the National championship", "the World final"};
}

bool medal(int place) { return place >= 1 && place <= 3; }

std::vector<std::string> missing(const State& s, const Places& p) {
    std::vector<std::string> m;
    if (s.trackOpen) return m;
    if (!medal(p[kAirEvents - 1])) m.push_back(std::string("a medal in ") + kMedalIn[kAirEvents - 1]);
    for (int i = 0; i < kQualities; ++i)
        if (s.steps[i] < kTrackNeeds[i]) m.push_back(std::string(qualities()[i].name) + " " + std::to_string(kTrackNeeds[i]));
    return m;
}

bool opensTrack(State& s, const Places& p) {
    if (s.trackOpen || !missing(s, p).empty()) return false;
    s.trackOpen = true;
    s.airTrack = false;
    return true;
}

std::string lockedBecause(const State& s, const Places& p, int event) {
    if (event <= 0 || event >= kEvents) return "";
    if (event == kAirEvents) return s.trackOpen ? "" : "Opens with the eight-skill track, see Upgrades.";
    if (event > kAirEvents && !s.trackOpen) return std::string("Opens with the eight-skill track and a medal in ") + kMedalIn[event - 1] + ".";
    return medal(p[event - 1]) ? "" : std::string("Opens with a medal in ") + kMedalIn[event - 1] + ".";
}

Gain forLesson() {
    Gain g;
    g.add("Lesson", 40);
    return g;
}

void earn(State& s, const Gain& g) {
    s.xp += g.total;
    s.earned += g.total;
}

}  // namespace career
