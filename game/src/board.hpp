// The online scoreboard: the best free-play passes of everybody (../../scoreboard has
// the service). Nothing is sent before the player chooses to send a pass, and then it
// is its keys, not a score: the service has it played again and judged.
// Everything that waits for the network does so in the background.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "save.hpp"

namespace board {

// Two words out of our own lists and a number: nobody can write a real name, or something rude.
struct Name { int word1 = 0, word2 = 0, number = 1; };
std::string text(const Name& n);     // "Bouncy Otter 42"
Name anyName();

struct Row {
    long long id = 0, sent = 0;      // s since 1970
    double total = 0, D = 0, E = 0;
    Name name;
    std::string version, skills;
    bool you = false;
};
// The lists the service answers with; lines that make no sense are left out.
std::vector<Row> readRows(const std::string& answer);

class Board {
public:
    Board();
    ~Board();
    static bool there();             // this build knows a scoreboard
    void look(int level);            // asks for a level's list, and what became of his own passes
    std::vector<Row> rows(int level) const;
    bool loaded(int level) const;
    std::string news(int level) const;   // his own place or why a pass was refused; empty: nothing to say
    const Name& name() const { return name_; }
    void rename() { name_ = anyName(); }
    void send(const std::string& keys);
    void forget();                   // takes all his passes off
    bool sentAny() const { return !player_.empty(); }
    void play(const Row& r);         // gets the pass and plays it again
    bool played(Recording& r);       // true once when that is done
    std::string said() const;        // what the last of these did, or does
    int changes() const;             // goes up when there is something new to show

    struct Shared;                   // outlives the game when it quits during a request
private:
    std::shared_ptr<Shared> s_;
    std::string player_;             // a random number that only this computer knows; empty until the first pass is sent
    Name name_;
};

}  // namespace board
