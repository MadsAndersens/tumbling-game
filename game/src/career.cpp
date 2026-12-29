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
         "Knees together, toes pointed, arms still, a long line. The judges take less off every skill. Timing and height stay the same."},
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
    // A salto he only gets round onto his hands is not one he can do yet: its difficulty pays
    // nothing, or skills far too hard for him would be the quickest XP there is.
    const score::Element& last = c.elements.back();
    const double tooHard = c.hands ? last.difficulty + last.bonus : 0;
    double v = c.total - tooHard + 8 * (c.D - tooHard);
    if (c.fell) v *= 0.5;
    g.add(c.hands ? "Pass, hands on the mat" : "Pass", std::max(5, int(std::lround(v))));
    for (const auto& e : c.elements)
        if (e.somersaults > 0 && e.notCounted.empty() && !(c.hands && &e == &last) && s.landed.insert(e.name).second)
            g.add("First " + e.name, int(std::lround(20 + 20 * e.worth)));
    byLevel(g, level);
    return g;
}

double levelPays(int level) { return level <= 0 ? 0.7 : level == 1 ? 1.0 : 1.4; }

void byLevel(Gain& g, int level) {
    const int more = int(std::lround((levelPays(level) - 1) * g.total));
    if (more == 0) return;
    g.parts.push_back({level <= 0 ? "Easy" : "Hard", more});
    g.total += more;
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

namespace {
constexpr int kSpeed = 0, kStrength = 1, kRotation = 2, kTechnique = 3, kStyle = 4;   // places in qualities()
constexpr int kStepsPerNotch = 2, kNotches = 4;                                        // a notch = one press in "Your tumbler"

const Reach* reachOf(float Style::*part, int end) {
    for (const Reach& r : reaches()) if (r.part == part && r.end == end) return &r;
    return nullptr;
}
int notches(const State& s, const Reach& r) {
    int n = kNotches;
    for (int q : r.needs) n = std::min(n, s.steps[size_t(q)] / kStepsPerNotch);
    return n;
}
}  // namespace

const std::vector<Reach>& reaches() {
    static const std::vector<Reach> r = {
        {&Style::whipHeight, -1, {kSpeed, kTechnique}},   // low and fast
        {&Style::whipHeight, 1, {kStrength}},
        {&Style::whipArch, 1, {kTechnique}},
        {&Style::layoutArch, -1, {kStrength}},            // hollow: held by the stomach
        {&Style::layoutArch, 1, {kStyle}},
        {&Style::arms, 1, {kRotation}},
        {&Style::pike, 1, {kRotation}},
        {&Style::tuck, 1, {kRotation}},
        {&Style::knees, 1, {kStyle}},
    };
    return r;
}

float reach(const State& s, float Style::*part, int end) {
    const Reach* r = reachOf(part, end);
    return r ? float(notches(s, *r)) / kNotches : 1.f;
}

Style within(const State& s, const Style& wish) {
    Style o = wish;
    for (const Reach& r : reaches()) {
        const float far = reach(s, r.part, r.end);
        float& v = o.*r.part;
        if (v * float(r.end) > far) v = far * float(r.end);
    }
    return o;
}

std::string reachNeeds(const State& s, float Style::*part, int end) {
    const Reach* r = reachOf(part, end);
    if (!r) return "";
    const int next = notches(s, *r) + 1;
    if (next > kNotches) return "";
    std::string t;
    for (int q : r->needs)
        if (s.steps[size_t(q)] < next * kStepsPerNotch) t += (t.empty() ? "" : " and ") + std::string(qualities()[size_t(q)].name) + " " + std::to_string(next * kStepsPerNotch);
    return t;
}

}  // namespace career
