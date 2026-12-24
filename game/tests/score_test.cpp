// Difficulty against the published FIG table, and the card's sums on made-up passes.
#include <cmath>
#include <cstdio>
#include "score.hpp"

using tumble::Shape;
static int fails = 0;
static void near(const char* what, double got, double want) {
    if (std::fabs(got - want) < 1e-6) return;
    std::printf("FAIL %s: %.3f, should be %.3f\n", what, got, want);
    ++fails;
}
static void yes(const char* what, bool ok) { if (!ok) { std::printf("FAIL %s\n", what); ++fails; } }

static ElementResult el(int kind, const char* name, double t, double som = 0, double tw = 0, Shape sh = Shape::Tuck) {
    ElementResult e;
    e.kind = kind; e.name = name; e.tTakeoff = t; e.flight = kind == 3 ? 1.1 : 0.4; e.somersault = som; e.twist = tw; e.shape = sh; e.peakCom = 2.5;
    return e;
}

int main() {
    const Shape T = Shape::Tuck, P = Shape::Pike, S = Shape::Tight;
    struct { const char* n; int s, h; Shape sh; double v; } fig[] = {
        {"back tuck", 1, 0, T, 0.5}, {"back pike", 1, 0, P, 0.6}, {"back straight", 1, 0, S, 0.6}, {"half", 1, 1, S, 0.7},
        {"full", 1, 2, S, 0.9}, {"1 1/2", 1, 3, S, 1.1}, {"double full", 1, 4, S, 1.3}, {"triple full", 1, 6, S, 1.9},
        {"double tuck", 2, 0, T, 2.0}, {"double pike", 2, 0, P, 2.2}, {"double straight", 2, 0, S, 2.4},
        {"half-out tuck", 2, 1, T, 2.2}, {"half-out straight", 2, 1, S, 2.6}, {"full-in tuck", 2, 2, T, 2.4}, {"full-in pike", 2, 2, P, 2.6},
        {"full-in straight", 2, 2, S, 2.8}, {"full-in half-out straight", 2, 3, S, 3.2}, {"full-full tuck", 2, 4, T, 3.2}, {"full-full pike", 2, 4, P, 3.4},
        {"full-full straight", 2, 4, S, 3.6}, {"Miller tuck", 2, 6, T, 4.4}, {"Miller", 2, 6, S, 4.8}, {"Killer", 2, 8, S, 6.4},
        {"triple tuck", 3, 0, T, 4.5}, {"triple pike", 3, 0, P, 5.1}, {"triple straight", 3, 0, S, 5.7}, {"full-in triple tuck", 3, 2, T, 6.3}, {"full-in triple pike", 3, 2, P, 6.9}};
    for (auto& f : fig) near(f.n, score::saltoDifficulty(f.s, f.h, f.sh), f.v);

    Timeline tl;
    for (int i = 0; i <= 100; ++i) { Sample s = standingSample(0); s.t = i * 0.1; s.com.x = i * 0.3; tl.s.push_back(s); }
    PassOutcome o;
    o.finished = o.stuck = true;
    o.elements.push_back(el(0, "Round-off", 0.2));
    for (int i = 0; i < 5; ++i) o.elements.push_back(el(2, "Whip", 0.7 + 0.5 * i));
    o.elements.push_back(el(3, "Double back tuck", 3.4, 1.9));
    o.elements.push_back(el(3, "Miller", 4.8, 1.9, 3.0, S));
    score::Card c = score::judge(o, tl, 20);
    near("D: 0.1 + 5 whips + 2.0 + 4.8 + bonus", c.D, 0.1 + 1.0 + 2.0 + 4.8 + 1.0);
    near("full pass counts from 20", c.maxE, 20);
    yes("no penalties", c.P == 0);
    near("total", c.total, c.D + c.E);
    yes("same pass, same marks", score::judge(o, tl, 20).total == c.total);
    PassOutcome r = o;
    r.elements[6] = r.elements[7]; r.elements[6].tTakeoff = 3.4;
    yes("a repeat does not count", score::judge(r, tl, 20).D < 0.1 + 1.0 + 4.8 + 1.0 + 1e-6);
    std::set<std::string> used{c.elements[7].key};
    near("shown in the first final", score::judge(o, tl, 20, 1, &used).D, 3.1);
    PassOutcome f = o;
    f.crashed = true; f.stuck = false;
    const score::Card fc = score::judge(f, tl, 20);
    near("fall: the salto is lost", fc.D, 3.1);
    near("fall: seven elements", fc.maxE, 18);
    near("fall: landing", fc.landingDeduction, 2.0);
    PassOutcome w = o;
    w.elements.pop_back(); w.elements.pop_back();
    yes("must end with a salto", score::judge(w, tl, 20).P >= 2.0);
    const score::Card wt = score::judge(w, tl, 20, 1, nullptr, true);
    yes("in training only told so", wt.P == 0 && !wt.advice.empty());
    yes("on the track, not the mat", std::fabs(score::judge(o, tl, 40).P - 0.4) < 1e-9);
    PassOutcome late = o;
    late.elements[7].came = 1; late.elements[7].kickOut = 0.15;
    yes("a late kick-out costs", score::judge(late, tl, 20).E < c.E - 0.1);
    yes("... but he stood the landing", score::judge(late, tl, 20).landing.value == 0);
    late.stuck = false; late.step = 0.3;
    const score::Card small = score::judge(late, tl, 20);
    late.step = 0.55;
    const score::Card big = score::judge(late, tl, 20);
    yes("a step costs by its length", small.landing.value == 0.2 && big.landing.value == 0.3 && small.E < c.E - 0.3 && big.E < small.E);
    late.hands = true;
    near("hands on the mat (19.2.2.2)", score::judge(late, tl, 20).landingDeduction, 1.0);
    std::printf("clean pass: D %.1f E %.1f\n%s\n", c.D, c.E, fails ? "FAILED" : "score: all ok");
    return fails != 0;
}
