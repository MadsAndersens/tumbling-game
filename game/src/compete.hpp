// A competition: seven made-up opponents and the player. As at the World
// Championships there are two finals of one pass each: the first four of the
// first go on, and the second starts from zero.
#pragma once
#include <set>
#include <string>
#include <vector>
#include "score.hpp"
#include "venue.hpp"

class Competition {
public:
    struct Event { const char* name; int venue; bool airTrack; const char* about; double dLow, dHigh, eLow, eHigh, fall; };   // airTrack: five skills
    static const std::vector<Event>& events();

    struct Row {
        std::string name, country;
        double D = 0, E = 0, total = 0;
        bool you = false, fell = false, through = false;
    };

    void start(int event, uint32_t seed);
    bool active() const { return active_; }
    void stop() { active_ = false; }
    int event() const { return event_; }
    int round() const { return round_; }          // 0 first final, 1 medal final
    const std::set<std::string>& used() const { return used_; }
    // Score to beat: fourth place in the first final, the lead in the second
    // (the player goes last).
    double target() const;
    void finishPass(const score::Card& c);        // the player's pass; fills table()
    const std::vector<Row>& table() const { return table_; }   // best first
    int place() const;                            // the player's in table(), from 1
    // After the table: on to the medal final, false when the competition is over.
    bool goOn();

private:
    struct Rival { std::string name, country; double level; };
    void draw();                                  // the opponents' passes of this round
    double rnd();
    int event_ = 0, round_ = 0;
    bool active_ = false, through_ = false;
    uint32_t rng_ = 1;
    std::vector<Rival> rivals_;
    std::vector<Row> passes_, table_;
    std::set<std::string> used_;
};
