// Freestyle setups: the ready-made and the random ones can be done, text and back is the same setup.
#include <cmath>
#include <cstdio>
#include "tumble/setup.hpp"

using namespace tumble;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static bool same(const Setup& a, const Setup& b) {
    if (a.name != b.name || a.pieces.size() != b.pieces.size()) return false;
    for (size_t i = 0; i < a.pieces.size(); ++i)
        if (a.pieces[i].kind != b.pieces[i].kind || std::fabs(a.pieces[i].length - b.pieces[i].length) > 1e-6 || std::fabs(a.pieces[i].height - b.pieces[i].height) > 1e-6) return false;
    return true;
}

int main() {
    for (const Setup& s : readySetups()) {
        if (!setupProblem(s).empty()) std::printf("%s: %s\n", s.name.c_str(), setupProblem(s).c_str());
        CHECK(setupProblem(s).empty());
        if (s.pieces[1].kind == PieceKind::MiniTramp || s.pieces[1].kind == PieceKind::DoubleMini) CHECK(s.pieces[0].length == runFor(s.pieces[1].kind));   // 25 m
        Setup back;
        CHECK(setupFromText(setupText(s), back) && same(s, back));
    }
    for (unsigned i = 0; i < 2000; ++i) {
        const Setup s = randomSetup(i);
        Setup back;
        CHECK(setupProblem(s).empty());
        CHECK(setupFromText(setupText(s), back) && same(s, back));
    }
    const Setup p = readySetups()[2];   // Plateau
    CHECK(p.at(-0.1) == -1 && p.at(p.length() + 0.1) == -1 && p.at(p.start(1) + 0.01) == 1);
    CHECK(std::fabs(p.topAt(p.start(1)) - 0.22) < 1e-6);                // the mini-tramp is low at the front
    CHECK(std::fabs(p.topAt(p.start(2) - 1e-6) - 0.75) < 1e-3);         // ... and high at the far edge
    CHECK(std::fabs(p.topAt(p.start(2) + 1) - 0.90) < 1e-9);
    CHECK(p.runOnFloor() && p.topAt(1) == 0 && !readySetups()[0].runOnFloor() && std::fabs(readySetups()[0].topAt(1) - 0.3) < 1e-9);   // he runs on the hall floor to a mini-tramp only
    CHECK(p.next(PieceKind::Mat) == int(p.pieces.size()) - 1 && p.next(PieceKind::Track) == -1);
    Setup bad;
    CHECK(!setupFromText("no colon", bad) && !setupFromText("x: trapeze 3", bad) && !setupFromText("x:", bad));
    CHECK(setupFromText("x: track 9999 -5", bad) && bad.pieces[0].length == 26 && std::fabs(bad.pieces[0].height - 0.3) < 1e-9);
    CHECK(!setupProblem({"", {makePiece(PieceKind::Run), {PieceKind::Track, 10, 0.9}, makePiece(PieceKind::Mat)}}).empty());
    std::printf(failures ? "%d failures\n" : "all setups fine\n", failures);
    return failures != 0;
}
