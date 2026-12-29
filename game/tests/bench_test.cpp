// Plays the mouse in the freestyle builder: drags pieces in, along, longer, higher and away.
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

constexpr float kFloor = 900, kTop = 700;
struct Mouse {
    Bench b;
    Bench::Box cards[Bench::kShelf];
    explicit Mouse(const char* setup) {
        tumble::Setup s;
        if (!tumble::setupFromText(setup, s)) check(false, std::string("read ") + setup);
        b.open(s);
        for (int i = 0; i < Bench::kShelf; ++i) cards[i] = {90 + 236.f * float(i), 520, 224, 128};
        place();
    }
    void place() { b.place({90, kFloor, 1740, 0}, kTop, cards, 1); }
    void drag(float x0, float y0, float x1, float y1) {
        b.move(x0, y0);
        b.press();
        for (int i = 1; i <= 8; ++i) b.move(x0 + (x1 - x0) * float(i) / 8, y0 + (y1 - y0) * float(i) / 8);
        b.release();
        place();
    }
    void fromShelf(int i, double metres) { drag(cards[i].x + 100, cards[i].y + 60, b.x(metres), kFloor - 20); }
    std::string is() const { const std::string t = tumble::setupText(b.setup()); return t.substr(t.find(':') + 2); }
    void expect(const std::string& want, const std::string& what) { check(is() == want, what + ": " + is()); }
};
const char* kPlain = "A: run 14; airtrack 20 0.3; mat 6 0.6";
}  // namespace

int main() {
    {
        Mouse m(kPlain);
        m.fromShelf(3, 33.5);
        m.expect("run 14 0.3; airtrack 20 0.3; doublemini 3.5 0.7; mat 6 0.6", "a double mini dropped where the track ends");
        m.fromShelf(2, 14.4);
        m.expect("run 23 0.3; minitramp 1.25 0.75; airtrack 20 0.3; doublemini 3.5 0.7; mat 6 0.6", "a mini-tramp behind the run-up makes that longer, as far as the hall goes");
        const auto g = m.b.lengthGrip(2);
        m.drag(g.x + 5, g.y + 5, g.x + 5 - 6 * m.b.along(), g.y + 9);
        m.expect("run 23 0.3; minitramp 1.25 0.75; airtrack 14 0.3; doublemini 3.5 0.7; mat 6 0.6", "its end pulled 6 m back");
        const auto h = m.b.heightGrip(2);
        m.drag(h.x + 9, h.y + 9, h.x + 60, h.y + 9 - 0.6f * m.b.up());
        m.expect("run 23 0.3; minitramp 1.25 0.75; airtrack 14 0.9; doublemini 3.5 0.7; mat 6 0.6", "its top pulled 0.6 m up");
        check(!tumble::setupProblem(m.b.setup()).empty(), "a trampoline behind a raised track is said to be wrong");
        const auto d = m.b.piece(3);
        m.drag(d.x + 20, kFloor - 10, d.x + 20, 300);
        m.expect("run 23 0.3; minitramp 1.25 0.75; airtrack 14 0.9; mat 6 0.6", "the double mini dragged off the floor is gone");
        for (int i = 0; i < 5; ++i) m.b.undo();
        m.expect("run 14 0.3; airtrack 20 0.3; mat 6 0.6", "undo goes all the way back");
        check(!m.b.canUndo(), "and no further");
    }
    {
        Mouse m("A: run 25; minitramp; airtrack 6 0.9; airtrack 10 0.3; mat 6 0.6");
        const auto p = m.b.piece(3);
        m.drag(p.x + 200, kFloor - 10, p.x + 200 - 6 * m.b.along(), kFloor - 10);
        m.expect("run 25 0.3; minitramp 1.25 0.75; airtrack 10 0.3; airtrack 6 0.9; mat 6 0.6", "one track moved past the other");
        check(m.b.chosen() == 2, "it is still the chosen one");
        const std::string was = m.is();
        const auto q = m.b.piece(1);
        m.drag(q.x + 20, kFloor - 10, q.x + 28, kFloor - 14);
        m.expect(was, "a piece nudged and let go stays where it was");
        m.b.move(q.x + 20, kFloor - 10);
        m.b.press();
        m.b.move(q.x + 20, 100);
        check(m.b.carrying() && m.b.setup().pieces.size() == 4, "a piece held up is off the floor");
        m.b.cancel();
        m.expect(was, "Esc puts it back");
        const auto r = m.b.piece(0);
        m.drag(r.x + 100, kFloor - 10, r.x + 100, 100);
        m.expect(was, "the run-up can't be taken away");
        m.drag(100, 560, 500, 300);
        m.expect(was, "a new piece let go in the air is not put in");
        const auto mat = m.b.piece(4);
        m.fromShelf(0, (mat.x + mat.w - 90) / m.b.along());
        check(m.b.setup().pieces.back().kind == PieceKind::Mat, "nothing goes behind the mat: " + m.is());
    }
    {
        Mouse m("A: run 25; doublemini; airtrack 15 0.3; mat 6 0.6");
        m.fromShelf(0, 28);
        m.expect("run 25 0.3; doublemini 3.5 0.7; track 4 0.3; airtrack 15 0.3; mat 6 0.6", "a new track is as long as there is room for");
        m.fromShelf(0, 28);
        check(m.b.setup().pieces.size() == 5 && !m.b.noRoom(PieceKind::Track).empty(), "and none when the hall is full");
        const auto g = m.b.lengthGrip(0);
        m.drag(g.x + 5, g.y + 5, 1700, g.y + 5);
        m.expect("run 25 0.3; doublemini 3.5 0.7; track 4 0.3; airtrack 15 0.3; mat 6 0.6", "nor can the run-up push the mat out of the hall");
        m.drag(m.cards[1].x + 9, m.cards[1].y + 9, m.cards[1].x + 10, m.cards[1].y + 9);
        check(m.b.setup().pieces.size() == 5, "a click on the shelf puts nothing in then either");
    }
    {
        Mouse m(kPlain);
        m.b.move(m.cards[2].x + 9, m.cards[2].y + 9);
        m.b.press();
        m.b.release();
        m.expect("run 14 0.3; airtrack 20 0.3; minitramp 1.25 0.75; mat 6 0.6", "a click on the shelf puts it in front of the mat");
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
    bool whole = true;
    for (int i = 0; i < 40000 && whole; ++i) {
        switch (rng() % 9) {
            case 0: m.b.press(); break;
            case 1: case 2: m.b.release(); break;
            case 3: if (rng() % 8 == 0) m.b.cancel(); break;
            case 4: if (rng() % 6 == 0) m.b.undo(); break;
            case 5: m.b.add(Bench::shelf(int(rng() % 4)), int(rng() % 14)); break;
            case 6: m.place(); if (m.b.chosen() >= 0) m.b.remove(m.b.chosen()); break;
            default: m.b.move(to(0, 1920), to(480, 1080));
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
