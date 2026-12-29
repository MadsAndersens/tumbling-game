// Plays the mouse in the freestyle builder: picks pieces from the cards and off the floor, puts them down, pulls them longer and higher, takes them away.
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include "bench.hpp"

using tumble::PieceKind;
using Grip = Bench::Grip;

namespace {
int failed = 0;
void check(bool ok, const std::string& what) {
    if (!ok) ++failed;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

Ray down(double x, double y = 0) { return {{float(x), float(y), 10}, {0, 0, -1}}; }
Ray level(double x, double z) { return {{float(x), -10, float(z)}, {0, 1, 0}}; }

struct Mouse {
    Bench b;
    explicit Mouse(const char* setup) {
        tumble::Setup s;
        if (!tumble::setupFromText(setup, s)) check(false, std::string("read ") + setup);
        b.open(s);
    }
    void drag(double x0, double x1, double y1 = 0) {
        b.point(down(x0));
        b.press();
        for (int i = 1; i <= 8; ++i) b.point(down(x0 + (x1 - x0) * i / 8, y1 * i / 8));
        b.release();
    }
    void card(int i) { b.point(down(20, 6), Grip::Shelf, i); }
    void click() { b.press(); b.release(); }
    void fromCard(int i, double x) { card(i); click(); b.point(down(x)); click(); }   // two clicks
    void stretch(int i, double by) {
        const double x = b.setup().start(i + 1);
        b.point(down(x), Grip::Length, i);
        b.press();
        b.point(down(x + by));
        b.release();
    }
    void raise(int i, double by) {
        b.point(level(b.setup().start(i) + 1, 2), Grip::Height, i);
        b.press();
        b.point(level(b.setup().start(i) + 1, 2 + by));
        b.release();
    }
    std::string is() const { const std::string t = tumble::setupText(b.setup()); return t.substr(t.find(':') + 2); }
    void expect(const std::string& want, const std::string& what) { check(is() == want, what + ": " + is()); }
};
const char* kPlain = "A: run 14; airtrack 20 0.3; mat 6 0.6";
}  // namespace

int main() {
    {
        Mouse m(kPlain);
        m.fromCard(3, 33);
        m.expect("run 14 0.3; airtrack 20 0.3; doublemini 3.5 0.7; mat 6 0.6", "a double mini put down where the track ends");
        m.fromCard(2, 14.4);
        m.expect("run 23 0.3; minitramp 1.25 0.75; airtrack 20 0.3; doublemini 3.5 0.7; mat 6 0.6", "a mini-tramp behind the run-up makes that longer, as far as the hall goes");
        m.stretch(2, -6.2);
        m.expect("run 23 0.3; minitramp 1.25 0.75; airtrack 14 0.3; doublemini 3.5 0.7; mat 6 0.6", "its end pulled 6 m back");
        m.raise(2, 0.6);
        m.expect("run 23 0.3; minitramp 1.25 0.75; airtrack 14 0.9; doublemini 3.5 0.7; mat 6 0.6", "its top pulled 0.6 m up");
        check(!tumble::setupProblem(m.b.setup()).empty(), "a trampoline behind a raised track is said to be wrong");
        m.drag(m.b.setup().start(3) + 1, m.b.setup().start(3), 5);
        m.expect("run 23 0.3; minitramp 1.25 0.75; airtrack 14 0.9; mat 6 0.6", "the double mini dragged away from the row is gone");
        for (int i = 0; i < 5; ++i) m.b.undo();
        m.expect("run 14 0.3; airtrack 20 0.3; mat 6 0.6", "undo goes all the way back");
        check(!m.b.canUndo(), "and no further");
    }
    {
        Mouse m("A: run 25; minitramp; airtrack 6 0.9; airtrack 10 0.3; mat 6 0.6");
        m.drag(m.b.setup().start(3) + 6, m.b.setup().start(3));
        m.expect("run 25 0.3; minitramp 1.25 0.75; airtrack 10 0.3; airtrack 6 0.9; mat 6 0.6", "one track moved past the other");
        check(m.b.chosen() == 2, "it is still the chosen one");
        const std::string was = m.is();
        m.drag(25.5, 25.6);
        m.expect(was, "a piece nudged and let go stays where it was");
        check(!m.b.holding(), "and is not in his hand");
        m.b.point(down(25.5));
        m.b.press();
        m.b.point(down(25.5, 6));
        check(m.b.carrying() && !m.b.inRow() && m.b.setup().pieces.size() == 4, "a piece held away from the row is out of it");
        m.b.cancel();
        m.expect(was, "Esc puts it back");
        m.drag(10, 10, 8);
        m.expect(was, "the run-up can't be taken away");
        m.fromCard(0, 60);
        check(m.b.setup().pieces.back().kind == PieceKind::Mat, "nothing goes behind the mat: " + m.is());
    }
    {
        Mouse m(kPlain);
        m.card(2);
        m.click();
        check(m.b.carrying(), "a click on a card takes the piece along");
        m.b.point(down(20, 7));
        m.click();
        check(m.b.carrying() && !m.b.inRow(), "a click away from the row leaves it in his hand");
        m.card(3);
        m.click();
        check(m.b.carrying() && m.b.carried().kind == PieceKind::DoubleMini, "another card changes it");
        m.b.cancel();
        m.expect("run 14 0.3; airtrack 20 0.3; mat 6 0.6", "Esc puts it back on the card");
        check(!m.b.canUndo(), "and there is nothing to undo");
        m.card(2);
        m.b.press();
        m.b.point(down(33));
        m.b.release();
        m.expect("run 14 0.3; airtrack 20 0.3; minitramp 1.25 0.75; mat 6 0.6", "dragged from the card in one go works too");
    }
    {
        Mouse m("A: run 25; doublemini; airtrack 15 0.3; mat 6 0.6");
        m.fromCard(0, 28);
        m.expect("run 25 0.3; doublemini 3.5 0.7; track 4 0.3; airtrack 15 0.3; mat 6 0.6", "a new track is as long as there is room for");
        m.fromCard(0, 28);
        check(m.b.setup().pieces.size() == 5 && !m.b.holding() && !m.b.noRoom(PieceKind::Track).empty(), "and none when the hall is full");
        m.stretch(0, 20);
        m.expect("run 25 0.3; doublemini 3.5 0.7; track 4 0.3; airtrack 15 0.3; mat 6 0.6", "nor can the run-up push the mat out of the hall");
    }
    {
        Mouse m("A: run 14");   // (a file changed by hand)
        m.b.add(PieceKind::Track, 0);
        m.expect("run 14 0.3; track 12 0.3", "a setup of one piece can be added to");
        Mouse odd("A: mat 6 0.6");
        odd.b.add(PieceKind::MiniTramp, 1);
        odd.expect("mat 6 0.6; minitramp 1.25 0.75", "a mat at the front does not become a run-up");
    }
    // A mouse that does anything: the setup stays one that begins with the run-up, ends on the mat and fits the hall.
    Mouse m(kPlain);
    std::minstd_rand rng(5);
    const auto to = [&](float lo, float hi) { return lo + (hi - lo) * float(rng() % 10000) / 10000.f; };
    const auto aim = [&] {
        const gfx::V3 eye{to(-5, 60), to(-9, 9), to(0.5f, 9)};
        const Ray r{eye, gfx::V3{to(-5, 60), to(-5, 5), to(0, 1.5f)} - eye};
        if (rng() % 5 == 0) m.b.point(r, Grip::Shelf, int(rng() % 4));
        else if (rng() % 3 == 0 && m.b.chosen() >= 0 && !m.b.holding()) m.b.point(r, rng() % 2 && Bench::canRaise(m.b.setup().pieces[size_t(m.b.chosen())]) ? Grip::Height : Grip::Length, m.b.chosen());
        else m.b.point(r);
    };
    bool whole = true;
    for (int i = 0; i < 40000 && whole; ++i) {
        switch (rng() % 9) {
            case 0: case 1: m.b.press(); break;
            case 2: m.b.release(); break;
            case 3: if (rng() % 8 == 0) m.b.cancel(); break;
            case 4: if (rng() % 6 == 0) m.b.undo(); break;
            case 5: m.b.add(Bench::shelf(int(rng() % 4)), int(rng() % 14)); break;
            case 6: if (m.b.chosen() >= 0) m.b.remove(m.b.chosen()); break;
            default: aim();
        }
        const auto& s = m.b.setup();
        whole = s.pieces.size() >= 2 && int(s.pieces.size()) <= Bench::kMostPieces && s.pieces.front().kind == PieceKind::Run && s.pieces.back().kind == PieceKind::Mat &&
                s.length() <= tumble::kMostLength + 1e-6 && m.b.chosen() < int(s.pieces.size()) && (m.b.chosen() >= 0 || m.b.carrying());
        for (size_t j = 1; whole && j + 1 < s.pieces.size(); ++j) whole = s.pieces[j].kind != PieceKind::Run && s.pieces[j].kind != PieceKind::Mat;
        tumble::Setup again;
        whole = whole && tumble::setupFromText(tumble::setupText(s), again) && tumble::setupText(again) == tumble::setupText(s);
        if (!whole) std::printf("after %d: %s, piece %d\n", i, m.is().c_str(), m.b.chosen());
    }
    check(whole, "40000 mouse events in any order leave a whole setup");
    std::printf("%d failed\n", failed);
    return failed != 0;
}
