// A tumbler who gets better (Athlete): speed, strength, rotation, technique and style from 0
// to 1. Checks that every tenth of a value is worth something, that no value ever makes him
// worse in what he can land with well-timed keys, that he gets down a whole pass with any of
// them at 0, that two tumblers can be on their way at the same time, where the mat has to be
// for him, and that style changes nothing but the number the judges get.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>
#include "tumble/skills.hpp"
using namespace tumble;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    failures += !ok;
}

// An element: a whip, or a salto let go `off` s after the moment that is best for `som` somersaults.
// (`at`: let go so many s after the takeoff instead; `shift`: held from the floor until so many s after it)
struct El { SkillId id = SkillId::Whip; Shape shape = Shape::Open; int som = 0; double off = 0, at = 0, shift = 0; };
static const El W{};
static El salto(Shape s, int som, double off = 0) { return {SkillId::Salto, s, som, off}; }
static El held(Shape s, double at, double shift = 0) { return {SkillId::Salto, s, 0, 0, at, shift}; }

struct Run {
    std::vector<SkillReport> r;
    bool crashed = false;
    std::string why;
    double best = 0;   // when he let go in the last salto (s after the takeoff)
    const SkillReport& last() const { return r[r.size() - 2]; }
};
static Run run(const Athlete& a, int level, const std::vector<El>& p, double mat = 0) {
    Body body;
    Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.athlete = a;
    pc.reset(6.5);
    if (mat > 0) pc.aimAt((int)p.size(), mat - 2.7, mat - 1.1);
    Run out;
    int planned = 0, on = 0, off = 0, untwist = 0;
    while (!pc.finished() && sim.state().t < 25) {
        const int cur = pc.currentSkill();
        if (planned <= cur && planned <= (int)p.size()) {
            const bool end = planned++ == (int)p.size();
            Params q;
            if (!end) q = {{"punch", 1.0}, {"level", (double)level}};
            else q = {{"level", (double)level}};
            if (!end && p[planned - 1].id == SkillId::Salto) q["beat"] = -0.03;
            pc.setElement(planned, end ? SkillId::Landing : p[planned - 1].id, q);
        }
        if (cur >= 1 && cur <= (int)p.size() && p[cur - 1].id == SkillId::Salto) {
            const El& e = p[cur - 1];
            const auto& r = pc.reports().back();
            const double t = r.tTakeoff > 0 ? sim.state().t - r.tTakeoff : -1;
            if (on < cur) { pc.hold(e.shape); if (e.shift > 0) pc.input(Input::TwistHold); on = cur; }
            if (untwist < cur && e.shift > 0 && t >= e.shift) { pc.input(Input::TwistRelease); untwist = cur; }
            if (off < cur && t > 0 && e.at > 0) { if (t >= e.at) { pc.hold(Shape::Open); off = cur; } }
            else if (off < cur && t > 0 && e.shape != Shape::Open)
                if (const auto air = pc.air(); (int)std::lround(skillSomersaults(air.landsAs)) == e.som && air.kickOut <= -e.off) { pc.hold(Shape::Open); off = cur; out.best = t; }
        }
        pc.step(1.0 / 2400);
    }
    out.r = pc.reports();
    out.crashed = pc.crashed();
    out.why = pc.crashReason();
    return out;
}

static void each(size_t n, const std::function<void(size_t)>& job) {
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (int i = 0; i < 4; ++i) pool.emplace_back([&] { for (size_t j; (j = next++) < n;) job(j); });
    for (auto& t : pool) t.join();
}

static double& value(Athlete& a, int k) { double* v[] = {&a.speed, &a.strength, &a.rotation, &a.technique, &a.style}; return *v[k]; }
static const char* const kName[] = {"speed", "strength", "rotation", "technique", "style"};
static Athlete all(double x) { return {x, x, x, x, x}; }

int main() {
    // every tenth of a value, with the others in the middle
    {
        const std::vector<El> mat{W, W, W, W, W, W, salto(Shape::Tuck, 2)}, way{W, W, W, salto(Shape::Tuck, 1), W, W};
        std::vector<Run> end(44), mid(44);
        each(88, [&](size_t j) {
            Athlete a = all(0.5);
            value(a, (int)(j % 44) / 11) = 0.1 * (j % 11);
            (j < 44 ? end : mid)[j % 44] = run(a, 1, j < 44 ? mat : way);
        });
        auto least = [&](int k, const std::function<double(const Run&, const Run&)>& of) {   // the smallest gain in a tenth
            double m = 1e9;
            for (int i = 1; i < 11; ++i) m = std::min(m, of(end[11 * k + i], mid[11 * k + i]) - of(end[11 * k + i - 1], mid[11 * k + i - 1]));
            return m;
        };
        const double fast = least(0, [](const Run&, const Run& m) { return m.r[3].vTakeoff.x / m.r[3].pace; }), fly = least(0, [](const Run& e, const Run&) { return e.last().flightTime; }),
                     high = least(1, [](const Run& e, const Run&) { return e.last().peakCom; }), turn = least(2, [](const Run& e, const Run&) { return -e.best; }),
                     keep = least(3, [](const Run&, const Run& m) { return m.r[3].vTakeoff.x / m.r[3].pace; }), after = least(3, [](const Run&, const Run& m) { return m.r[6].vTakeoff.x / m.r[6].pace; });
        std::printf("     a tenth of speed: %.3f m/s faster after three whips, the last salto %.3f s longer; of strength: %.3f m higher; of rotation: a double tuck round %.3f s earlier; of technique: %.3f m/s more after three whips, %.3f after a salto and two\n",
                    fast, fly, high, turn, keep, after);
        check(fast > 0.02 && fly > 0.005 && high > 0.02 && turn > 0.004 && keep > 0.01 && after > 0.02, "every tenth of a value is worth something");
    }
    // technique: how exactly he has to let go
    {
        std::vector<Run> f(12);
        each(12, [&](size_t j) {
            Athlete a;
            a.technique = 0.5 * (j % 3);
            const double off[] = {-0.115, -0.085, 0.1, 0.115};
            f[j] = run(a, 1, {W, W, W, salto(Shape::Tuck, 2, off[j / 3]), W, W});
        });
        std::printf("     let go 0.115 and 0.085 s early, 0.1 and 0.115 late, with technique at 0, 0.5 and 1:");
        for (int k = 0; k < 4; ++k) { std::printf("  "); for (int i = 0; i < 3; ++i) std::printf("%+d", f[3 * k + i].r[4].came); }
        std::printf("\n");
        bool wider = true;
        for (int k = 0; k < 4; ++k) for (int i = 1; i < 3; ++i) wider &= std::abs(f[3 * k + i].r[4].came) <= std::abs(f[3 * k + i - 1].r[4].came);
        check(wider && f[3].r[4].came < 0 && f[5].r[4].came == 0 && f[6].r[4].came > 0 && f[8].r[4].came == 0, "the better his technique, the less exactly he has to let go");
    }
    // what he can land with well-timed keys: never less with more of anything
    {
        const std::vector<El> skills{salto(Shape::Tuck, 2), salto(Shape::Pike, 2), salto(Shape::Tight, 2), salto(Shape::Tuck, 3)};
        const char* const names[] = {"double tuck", "double pike", "double straight", "triple tuck"};
        const double at[] = {0, 0.25, 0.5, 0.75, 1};
        struct Job { Athlete a; int level, skill; };
        std::vector<Job> jobs;
        for (int l = 0; l < 3; ++l) for (int rest = 0; rest < 2; ++rest) for (int k = 0; k < 4; ++k) for (size_t s = 0; s < skills.size(); ++s) for (double x : at) { Athlete a = all(rest); value(a, k) = x; jobs.push_back({a, l, (int)s}); }
        std::vector<char> lands(jobs.size());
        each(jobs.size(), [&](size_t j) {
            const Run f = run(jobs[j].a, jobs[j].level, {W, W, W, W, W, W, skills[jobs[j].skill]});
            lands[j] = !f.crashed && f.last().came == 0 && std::lround(skillSomersaults(f.last().id)) == skills[jobs[j].skill].som;
        });
        bool never = true;
        for (size_t j = 0; j < jobs.size(); ++j)
            if (j % 5 && lands[j - 1] && !lands[j]) { never = false; const auto& a = jobs[j].a; std::printf("     level %d, %.2f %.2f %.2f %.2f: no %s any more\n", jobs[j].level, a.speed, a.strength, a.rotation, a.technique, names[jobs[j].skill]); }
        for (int l = 0; l < 3; ++l) {
            std::printf("     level %d, all at 0:", l);
            for (size_t s = 0; s < 4; ++s) if (lands[(l * 32 + s) * 5]) std::printf(" %s,", names[s]);
            std::printf(" all at 1:");
            for (size_t s = 0; s < 4; ++s) if (lands[(l * 32 + 16 + s) * 5 + 4]) std::printf(" %s,", names[s]);
            std::printf("\n");
        }
        check(never, "more of anything never takes away a skill he can land with well-timed keys");
        bool easier = true;
        for (size_t j = 0; j < jobs.size(); ++j)
            if (jobs[j].skill == 1 && lands[j] && !lands[j - 5]) { easier = false; const auto& a = jobs[j].a; std::printf("     level %d, %.2f %.2f %.2f %.2f: a double pike, but no double tuck\n", jobs[j].level, a.speed, a.strength, a.rotation, a.technique); }
        check(easier, "who lands a double pike lands a double tuck");
        check(lands[32 * 5] && !lands[(32 + 3) * 5], "medium, everything at 0: a double tuck as the last skill, and no triple");
        check(lands[(32 + 16 + 3) * 5 + 4] && lands[(64 + 16 + 3) * 5 + 4], "everything at 1: the triple, on medium and hard");
    }
    // the hard twists come later: Up let go early and Shift held on is a Miller or, a little later,
    // a full-full. Who can't do a double straight goes for it all the same, and comes down short
    {
        const double at[] = {0.2, 0.3, 0.45, 0.7};
        std::vector<Run> plain(11), f(44), best(12);
        each(67, [&](size_t j) {
            if (j < 11) plain[j] = run(all(0.1 * j), 1, {W, W, W, W, W, W, salto(Shape::Tight, 2)});
            else if (j < 55) f[j - 11] = run(all(0.1 * ((j - 11) / 4)), 1, {W, W, W, W, W, W, held(Shape::Tight, at[(j - 11) % 4], 9)});
            else { const size_t i = j - 55; best[i] = run(all(1), (int)i / 4, {W, W, W, held(Shape::Tight, at[i % 4], 9)}); }
        });
        // how well he lands it: 0 a fall, 1 short with a step or his hands on the mat, 2 clean
        auto how = [](const Run& r) { return r.crashed ? 0 : r.last().came ? 1 : 2; };
        int straight = 11, miller = 11;
        bool goes = true, never = true, top = true;
        for (int i = 10; i >= 0; --i) {
            if (how(plain[i]) == 2) straight = i;
            std::printf("     all at %.1f: double straight %d, Up let go after 0.2, 0.3, 0.45 and 0.7 s:", 0.1 * i, how(plain[i]));
            for (int k = 0; k < 4; ++k) {
                const Run& r = f[4 * i + k];
                std::printf(" %s %d%s", saltoName(r.last()).c_str(), how(r), k < 3 ? "," : "\n");
                goes &= std::lround(skillSomersaults(r.last().id)) == 2 && (how(r) > 0 || r.why == "came down short");
                never &= i == 0 || how(r) >= how(f[4 * (i - 1) + k]);
                if (r.last().twist > 2.5 && how(r) == 2) miller = i;
            }
        }
        for (const Run& r : best) top &= how(r) == 2 && std::lround(skillSomersaults(r.last().id)) == 2 && r.last().twist > 1.9;
        check(goes, "Up let go early with Shift held on: everyone goes for the double, and who is not good enough comes down short");
        check(straight <= 5 && miller >= straight && miller <= 6, "... a Miller only for who can do a double straight");
        check(never, "... the better he is, the better it goes");
        check(top, "everything at 1: he lands it on every level, after three whips as well");
    }
    // two fingers never go up at exactly the same time: with Shift let go a tenth of a second after
    // Up, or held on, he comes down at least as well as with both at once
    {
        std::vector<Run> f(66);
        each(66, [&](size_t j) {
            const double shift[] = {0.55, 0.65, 9};
            std::vector<El> p(j % 6 < 3 ? 6 : 3, W);
            p.push_back(held(Shape::Tight, 0.55, shift[j % 3]));
            if (j % 6 > 2) p.insert(p.end(), {W, W});
            f[j] = run(all(0.1 * (j / 6)), 1, p);
        });
        auto how = [&](size_t j) { return f[j].crashed ? 0 : f[j].r[j % 6 < 3 ? 7 : 4].came ? 1 : 2; };
        bool same = true;
        for (size_t j = 0; j < 66; j += 3) {
            if (j % 6 == 0) std::printf("     all at %.1f, Up let go after 0.55 s, Shift with it, 0.1 s later, never: on the mat", j / 60.0);
            std::printf(" %d %d %d%s", how(j), how(j + 1), how(j + 2), j % 6 == 0 ? ", on the way" : "\n");
            same &= how(j + 1) >= how(j) && how(j + 2) >= how(j);
        }
        check(same, "Shift let go after Up or held on: never worse than both at once");
    }
    // a double on the way held far too long, or never let go: what he turns too far takes him into
    // a handspring, what is missing into a high whip
    {
        const Athlete half = all(0.5), less = {0.3, 0.3, 0.2, 0.3, 0};
        std::vector<Run> f(12);
        each(12, [&](size_t j) {
            std::vector<El> p(j % 4 < 3 ? 2 + j % 4 : 2, W);
            p.insert(p.end(), {held(Shape::Tuck, j < 4 ? 1.0 : j < 8 ? 1.2 : 9), W, W});
            f[j] = run(j % 4 < 3 ? half : less, 1, p);
        });
        bool over = true, shorter = true;
        for (size_t j = 0; j < 12; ++j) {
            const size_t n = j % 4 < 3 ? 3 + j % 4 : 3;
            const SkillId next = f[j].r.size() > n + 1 ? f[j].r[n + 1].id : SkillId::Landing;
            (j % 4 < 3 ? over : shorter) &= !f[j].crashed && f[j].r[n].came == (j % 4 < 3 ? 1 : -1) && next == (j % 4 < 3 ? SkillId::BackHandspring : SkillId::Whip);
        }
        check(over, "a double on the way held far too long: over-rotated he goes on into a handspring");
        check(shorter, "... too short into a whip");
    }
    // down the track with any of the values at 0, or only one of them at 1, and onto the mat
    {
        std::vector<Athlete> who{all(0), all(1)};
        for (int k = 0; k < 4; ++k) for (int rest = 0; rest < 2; ++rest) { Athlete a = all(rest); value(a, k) = 1 - rest; who.push_back(a); }
        const size_t n = who.size();
        const double rest[] = {2.10, 1.51, 0.95};   // (what the game leaves between that landing and the mat, by level)
        std::vector<Run> f(3 * n), m(3 * n);
        std::vector<double> mat(3 * n);
        each(6 * n, [&](size_t j) {
            const size_t i = j % (3 * n);
            const int l = (int)(i / n);
            if (j >= 3 * n) { f[i] = run(who[i % n], l, {W, W, W, salto(Shape::Tuck, 1), W, W, salto(Shape::Open, 1)}); return; }
            mat[i] = PassController::wayTo(7, who[i % n], l) + rest[l];
            m[i] = run(who[i % n], l, {W, W, W, W, W, W, salto(Shape::Tuck, 1)}, mat[i]);
        });
        bool down = true, on = true;
        double lo = 1e9, hi = -1e9;
        for (size_t i = 0; i < 3 * n; ++i) {
            const Athlete& a = who[i % n];
            bool ok = !f[i].crashed && f[i].r.size() == 9;
            for (const auto& r : f[i].r) ok &= r.came == 0;
            if (!ok) std::printf("     level %d, %.0f %.0f %.0f %.0f: %s\n", (int)(i / n), a.speed, a.strength, a.rotation, a.technique, f[i].why.c_str());
            down &= ok;
            const double off = m[i].r[7].xStart - mat[i], land = m[i].r.back().xStart - mat[i];   // (the hands of his round-off are at 0)
            lo = std::min(lo, land); hi = std::max(hi, land);
            const bool fits = !m[i].crashed && off > -2.75 && off < -0.9 && land > 0.2 && land < 4;
            if (!fits) std::printf("     level %d, %.0f %.0f %.0f %.0f: mat at %.2f, he takes off %.2f from it and lands at %.2f\n", (int)(i / n), a.speed, a.strength, a.rotation, a.technique, mat[i], off, land);
            on &= fits;
        }
        check(down, "with any of the values at 0, or all but one: whips, a single on the way and one at the end, clean on every level");
        std::printf("     the mat for him: medium %.1f m from his hands with everything at 0, %.1f at 1; he lands %.1f to %.1f m behind its edge\n", mat[n], mat[n + 1], lo, hi);
        check(on && mat[n] < mat[n + 1] - 1, "wayTo says where the mat has to be: skill eight takes off before it and lands on it, whoever he is");
    }
    // at the same time as another one, and with another style: the same to the last digit
    {
        const std::vector<El> p{W, W, W, salto(Shape::Tuck, 2), W, W, salto(Shape::Tight, 2)};
        const Athlete who[] = {all(0.2), all(1), {1, 0, 1, 0, 1}, {0.3, 0.9, 0.4, 0.6, 0}};
        std::vector<Run> alone, together(8), plain;
        for (const auto& a : who) alone.push_back(run(a, 1, p));
        each(8, [&](size_t j) { together[j] = run(who[j % 4], 1, p); });
        auto same = [](const Run& a, const Run& b) {
            bool q = a.r.size() == b.r.size() && a.crashed == b.crashed;
            for (size_t i = 0; q && i < a.r.size(); ++i) q = a.r[i].xStart == b.r[i].xStart && a.r[i].flightTime == b.r[i].flightTime && a.r[i].twist == b.r[i].twist && a.r[i].peakCom == b.r[i].peakCom;
            return q;
        };
        bool q = true, style = true;
        for (int i = 0; i < 8; ++i) q &= same(alone[i % 4], together[i]);
        check(q, "four tumblers at the same time in four threads: each as if he was alone");
        for (int i = 0; i < 4; ++i) {
            Athlete a = who[i];
            a.style = 1 - a.style;
            const Run other = run(a, 1, p);
            style &= same(alone[i], other);
            for (const Run* r : std::initializer_list<const Run*>{&alone[i], &other}) for (const auto& s : r->r) style &= s.style >= 0 && s.style <= 1 && std::fabs(s.style - (r == &other ? a.style : who[i].style)) < 0.07;
        }
        check(style, "style is only a number for the judges, skill by skill: no flight and no landing changes with it");
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
}
