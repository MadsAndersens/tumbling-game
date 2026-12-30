// Plays passes sent to the scoreboard again from their keys and judges them (../../scoreboard).
//   score_check pass_1.keys pass_2.keys ...
// A line each: the file, then "ok total difficulty execution skills" or "no why".
#include <cstdio>
#include <fstream>
#include <iterator>
#include "score.hpp"

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        std::ifstream f(argv[i], std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        KeyLog k;
        std::string say;
        if (!readKeyLog(text, k) || k.airTrack) say = "no The scoreboard could not read this pass.";
        else {
            const score::Replayed r = score::replay(k);
            if (!r.done) say = "no The pass never ended.";
            else if (r.card.fell) say = "no A fall does not count.";
            else say = "ok " + score::fixed(r.card.total, 2) + " " + score::fixed(r.card.D, 2) + " " + score::fixed(r.card.E, 2) + " " + score::skillList(r.out);
        }
        std::printf("%s %s\n", argv[i], say.c_str());
        std::fflush(stdout);
    }
}
