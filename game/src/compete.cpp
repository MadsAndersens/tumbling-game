#include "compete.hpp"
#include <algorithm>
#include <cmath>

const std::vector<Competition::Event>& Competition::events() {
    // The World level follows the 2025 men's finals: D 16.6-18.7, E 8.7-11.5
    // for a pass without a fall, and three falls in twelve passes.
    static const std::vector<Event> e = {
        // On the air track a clean pass has E about 11 of 14. D: a single at the
        // end 1.2, a double tuck 2.7, a double straight 3.1, two doubles 4.7. [GUESS]
        {"Gym open", kGym, true, "Five skills on the air track. A clean salto at the end will do.", 1.1, 2.7, 8.0, 10.6, 0.08},
        {"Regional air track cup", kTownHall, true, "Five skills on the air track. You need a double.", 2.0, 4.0, 8.6, 11.0, 0.1},
        {"Club cup", kTownHall, false, "Whips and a clean double will do.", 1.8, 5.0, 10.0, 13.0, 0.06},
        {"National championship", kNational, false, "You need two doubles in one pass.", 5.0, 10.5, 9.5, 13.0, 0.12},
        {"World final", kWorlds, false, "Hard skills in the middle and at the end.", 15.6, 18.7, 8.7, 11.5, 0.2},
    };
    return e;
}

double Competition::rnd() {
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    return (rng_ >> 8) / double(1 << 24);
}

void Competition::start(int event, uint32_t seed) {
    event_ = std::clamp(event, 0, int(events().size()) - 1);
    rng_ = seed * 2654435761u | 1u;
    for (int i = 0; i < 8; ++i) rnd();
    round_ = 0;
    active_ = true;
    through_ = false;
    used_.clear();
    table_.clear();
    // made-up names
    std::vector<Rival> all = {{"Elias Brandtner", "AUT", 0}, {"Mateo Ferrera", "ESP", 0}, {"Oscar Whitlow", "GBR", 0}, {"Jonas Kjeldahl", "DEN", 0},
                              {"Kenji Aramoto", "JPN", 0}, {"Tomas Verhage", "NED", 0}, {"Owen Lasalle", "CAN", 0}, {"Rafael Duarinho", "POR", 0},
                              {"Antoine Lacombel", "FRA", 0}, {"Miles Harrigton", "USA", 0}, {"Viktor Sandholt", "SWE", 0}, {"Lachlan Pryce", "AUS", 0}};
    for (size_t i = all.size() - 1; i > 0; --i) std::swap(all[i], all[size_t(rnd() * double(i + 1))]);
    rivals_.assign(all.begin(), all.begin() + 7);
    for (size_t i = 0; i < rivals_.size(); ++i) rivals_[i].level = (double(i) + rnd()) / double(rivals_.size());
    draw();
}

void Competition::draw() {
    const Event& e = events()[event_];
    passes_.clear();
    for (const auto& r : rivals_) {
        Row p;
        p.name = r.name;
        p.country = r.country;
        p.D = std::round((e.dLow + (e.dHigh - e.dLow) * std::clamp(r.level + 0.2 * (rnd() - 0.5), 0.0, 1.0)) * 10) / 10;
        p.E = std::round((e.eLow + (e.eHigh - e.eLow) * std::clamp(0.5 * r.level + 0.5 * rnd(), 0.0, 1.0)) * 10) / 10;
        if (rnd() < e.fall) {   // the skill he falls on is lost, and two points for the fall
            p.fell = true;
            p.D = std::round(p.D * (0.5 + 0.35 * rnd()) * 10) / 10;
            p.E = std::max(2.0, p.E - 4.2);
        }
        p.total = p.D + p.E;
        passes_.push_back(p);
    }
}

double Competition::target() const {
    std::vector<double> t;
    for (const auto& p : passes_) t.push_back(p.total);
    std::sort(t.rbegin(), t.rend());
    const size_t want = round_ == 0 ? 3 : 0;
    return want < t.size() ? t[want] : 0;
}

void Competition::finishPass(const score::Card& c) {
    table_ = passes_;
    Row me;
    me.name = "You";
    me.you = true;
    me.D = c.D;
    me.E = c.E - c.P;
    me.total = c.total;
    me.fell = c.fell;
    table_.push_back(me);
    // equal totals: the better execution first
    std::stable_sort(table_.begin(), table_.end(), [](const Row& a, const Row& b) {
        return std::fabs(a.total - b.total) > 1e-6 ? a.total > b.total : a.E > b.E;
    });
    for (size_t i = 0; i < table_.size(); ++i) table_[i].through = round_ == 0 && i < 4;
    through_ = round_ == 0 && place() <= 4;
    for (const auto& e : c.elements) if (!e.key.empty() && e.notCounted.empty()) used_.insert(e.key);
}

int Competition::place() const {
    for (size_t i = 0; i < table_.size(); ++i) if (table_[i].you) return int(i) + 1;
    return 0;
}

bool Competition::goOn() {
    if (!through_) { active_ = false; return false; }
    std::vector<Rival> left;
    for (const auto& r : rivals_)
        for (const auto& t : table_) if (t.through && t.name == r.name) left.push_back(r);
    rivals_ = left;
    round_ = 1;
    through_ = false;
    table_.clear();
    draw();
    return true;
}
