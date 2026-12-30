// The air track (Surface::AirTrack): pumped hard, made for learning. Checks that
// it gives no deeper but keeps him longer, that his whips have the time they have on film, that
// his salto is higher and turns slower, that a beginner whose keys are a tenth of a second off
// lands what he does there, that a late Space still counts, and that wayTo knows where the mat has to be.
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

struct El { SkillId id = SkillId::Whip; Shape shape = Shape::Open; int som = 0; };
static const El W{};
static El salto(Shape s, int som) { return {SkillId::Salto, s, som}; }

struct Run {
    std::vector<SkillReport> r;
    std::vector<double> deep;   // how far the track gives under his feet in each contact (m)
    double hands = 0;           // ... and under his hands
    double spin = 0;            // the fastest he turns in the last salto (somersaults/s)
    bool crashed = false, taken = true;
};
// Plays a pass as a player does: Space `space` s after the touchdown (before: < 0), the kick-out
// `off` s after the best moment; both different from salto to salto when given a seed.
static Run run(Surface on, const Athlete& a, int level, const std::vector<El>& p, unsigned seed = 0, double err = 0, double mat = 0, double space = -0.03) {
    unsigned x = seed * 2654435761u + 12345u;
    auto miss = [&] { if (!seed) return 0.0; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return err * (2 * ((x >> 8) / double(1u << 24)) - 1); };
    Body body;
    Simulator sim(body);
    PassController pc(sim, {SkillId::RoundOff});
    pc.athlete = a;
    pc.surface = on;
    pc.reset(6.5);
    if (mat > 0) pc.aimAt((int)p.size(), mat - 2.7, mat - 1.1);
    Run out;
    out.deep.assign(p.size() + 2, 0.0);
    std::vector<double> beat, off;
    for (size_t i = 0; i <= p.size(); ++i) { beat.push_back(space + miss()); off.push_back(miss()); }
    int planned = 0, held = 0, open = 0;
    double best = -1;
    auto plan = [&](int n) {   // element n (from 1)
        const bool end = n > (int)p.size();
        Params q{{"level", (double)level}};
        if (!end) q["punch"] = 1;
        if (!end && p[n - 1].id == SkillId::Salto) q["beat"] = beat[n - 1];
        return pc.setElement(n, end ? SkillId::Landing : p[n - 1].id, q);
    };
    while (!pc.finished() && sim.state().t < 25) {
        const int cur = pc.currentSkill();
        const auto& r = pc.reports().back();
        if (planned <= cur && planned <= (int)p.size()) {
            const int n = ++planned;
            if (n <= (int)p.size() && p[n - 1].id == SkillId::Salto && beat[n - 1] > 0) pc.setElement(n, SkillId::Whip, {{"punch", 1.0}, {"level", (double)level}});   // (a late Space: he comes down for a whip)
            else plan(n);
        }
        if (cur >= 1 && cur <= (int)p.size() && p[cur - 1].id == SkillId::Salto) {
            const El& e = p[cur - 1];
            const double t = r.tTakeoff > 0 ? sim.state().t - r.tTakeoff : -1;
            if (held < cur) {
                if (beat[cur - 1] > 0 && t < 0 && sim.state().t - r.tStart < beat[cur - 1]) { pc.step(1.0 / 2400); continue; }
                if (beat[cur - 1] > 0) { out.taken &= plan(cur); planned = cur; }
                pc.hold(e.shape); held = cur; best = -1;
            }
            if (open < cur && t > 0 && e.shape != Shape::Open) {
                const auto w = pc.air();
                if (cur == (int)p.size()) out.spin = std::max(out.spin, w.spin);
                const bool there = (int)std::lround(skillSomersaults(w.landsAs)) == e.som;
                if (best < 0 && there && w.kickOut <= std::max(0.0, -off[cur - 1])) best = t + std::max(0.0, off[cur - 1]);
                if (best >= 0 && t >= best) { pc.hold(Shape::Open); open = cur; }
            }
        }
        pc.step(1.0 / 2400);
        if (pc.currentSkill() < (int)out.deep.size() && pc.reports().back().tTakeoff <= 0) {
            const auto k = sim.kinematics();
            for (size_t j = 0; j < k.cp.size(); ++j) {
                const int seg = body.contacts()[j].seg;
                if (seg == FootL || seg == FootR) out.deep[pc.currentSkill()] = std::max(out.deep[pc.currentSkill()], -k.cp[j].z);
                if (seg == HandL || seg == HandR) out.hands = std::max(out.hands, -k.cp[j].z);
            }
        }
    }
    out.r = pc.reports();
    out.crashed = pc.crashed();
    return out;
}

static void each(size_t n, const std::function<void(size_t)>& job) {
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (int i = 0; i < 4; ++i) pool.emplace_back([&] { for (size_t j; (j = next++) < n;) job(j); });
    for (auto& t : pool) t.join();
}
static Athlete all(double x) { return {x, x, x, x, x}; }

int main() {
    const std::vector<El> three{W, W, W, salto(Shape::Tuck, 2)};
    // the same pass on both
    {
        std::vector<Run> t(3), a(3);
        each(6, [&](size_t j) { (j < 3 ? t : a)[j % 3] = run(j < 3 ? Surface::Track : Surface::AirTrack, all(0.5 * (j % 3)), 1, three); });
        bool firm = true, high = true, slow = true;
        for (int i = 0; i < 3; ++i) {
            const auto &x = t[i].r, &y = a[i].r;
            std::printf("     tumbler at %.1f, track / air track: a whip %.2f / %.2f s on the floor, gives %.0f / %.0f cm, %.2f / %.2f s in the air; the last salto %.2f / %.2f s and %.2f / %.2f m, at most %.2f / %.2f somersaults a second; along at %.1f / %.1f m/s\n",
                        0.5 * i, x[3].contactTime, y[3].contactTime, 100 * t[i].deep[3], 100 * a[i].deep[3], x[3].flightTime, y[3].flightTime, x[4].flightTime, y[4].flightTime, x[4].peakCom, y[4].peakCom, t[i].spin, a[i].spin, x[3].vTakeoff.x, y[3].vTakeoff.x);
            for (int n = 1; n <= 4; ++n) firm &= y[n].contactTime > x[n].contactTime && a[i].deep[n] > 0.08 && a[i].deep[n] < 0.14;
            firm &= y[3].contactTime > 0.11 && y[3].contactTime < 0.15 && a[i].deep[3] < 0.9 * t[i].deep[3] && a[i].hands > 0.02 && a[i].hands < 0.06;
            high &= y[2].flightTime > 0.42 && y[2].flightTime < 0.52 && y[3].flightTime < 1.05 * x[3].flightTime && y[4].flightTime > x[4].flightTime + 0.01 && y[4].peakCom > x[4].peakCom + 0.05 && y[4].peakCom < 4;
            slow &= y[3].vTakeoff.x < 1.02 * x[3].vTakeoff.x && a[i].spin < t[i].spin + (i < 2 ? -0.05 : 0.05);
        }
        check(firm, "he stays on it longer, but it gives less than the track under his feet, and a little under his hands");
        check(high, "his whips are as long in the air as on film (0.42 to 0.52 s), his salto is higher than from the track, the most for a beginner");
        check(slow, "he goes along no faster and turns slower (the best one, high enough for a triple, as fast)");
    }
    // a beginner whose keys are off
    {
        const std::vector<std::vector<El>> plans{three, {W, salto(Shape::Tuck, 1), W, salto(Shape::Tuck, 2)}, {W, salto(Shape::Pike, 1), W, salto(Shape::Open, 1)}};
        const char* const names[] = {"three whips and a double tuck", "whip, tuck, whip, double tuck", "whip, pike, whip, layout"};
        const int N = 24;
        std::vector<char> clean(2 * 3 * N);
        each(clean.size(), [&](size_t j) {
            const auto& p = plans[j / N % 3];
            const Run f = run(j < 3 * N ? Surface::AirTrack : Surface::Track, all(0), 1, p, 1 + j % N, 0.1);
            bool ok = !f.crashed && f.r.size() == p.size() + 2 && f.r.back().step == 0;
            for (size_t i = 0; ok && i < p.size(); ++i) ok = p[i].id == SkillId::Whip || (f.r[i + 1].came == 0 && std::lround(skillSomersaults(f.r[i + 1].id)) == p[i].som);
            clean[j] = ok;
        });
        bool easy = true;
        int air = 0, track = 0;
        for (int k = 0; k < 3; ++k) {
            const int n = (int)std::count(clean.begin() + k * N, clean.begin() + (k + 1) * N, 1), m = (int)std::count(clean.begin() + (k + 3) * N, clean.begin() + (k + 4) * N, 1);
            std::printf("     everything at 0, medium, every key up to 0.1 s off, %s: clean %d of %d times, on the track %d\n", names[k], n, N, m);
            easy &= n >= N - 1; air += n; track += m;
        }
        check(easy && track < air - 10, "a beginner with every key up to 0.1 s off lands his passes cleanly, on the track he doesn't");
    }
    // Space after the touchdown
    {
        std::vector<Run> f(6);
        each(6, [&](size_t j) { f[j] = run(Surface::AirTrack, all(0), 1, three, 0, 0, 0, 0.02 * (j ? j : -1.5)); });
        bool ok = true;
        std::printf("     Space 0.03 s before the touchdown and 0.02 to 0.1 s after it: the salto takes");
        for (const Run& r : f) { std::printf(" %.2f", r.r[4].flightTime); ok &= r.taken && r.r[4].flightTime > f[0].r[4].flightTime - 0.05 && r.r[4].came == 0; }
        std::printf(" s\n");
        check(ok, "Space up to 0.1 s after the touchdown is as good as on the beat");
    }
    // five skills, and the mat after them
    {
        std::vector<Athlete> who{all(0), all(0.5), all(1), {1, 0, 0, 0, 0}, {0, 1, 1, 1, 1}};
        const std::vector<std::vector<El>> plans{three, {W, salto(Shape::Tuck, 1), W, salto(Shape::Tuck, 1)}};
        const double rest[] = {2.10, 1.51, 0.95};
        const size_t n = who.size();
        std::vector<Run> f(6 * n);
        std::vector<double> mat(3 * n);
        each(3 * n, [&](size_t j) { mat[j] = PassController::wayTo(4, who[j % n], (double)(j / n), Surface::AirTrack) + rest[j / n]; });
        each(6 * n, [&](size_t j) { f[j] = run(Surface::AirTrack, who[j % n], (int)(j / n % 3), plans[j / (3 * n)], 0, 0, mat[j % (3 * n)]); });
        bool on = true;
        double lo = 1e9, hi = -1e9;
        for (size_t j = 0; j < f.size(); ++j) {
            const double m = mat[j % (3 * n)], from = f[j].r[4].xStart - m, to = f[j].r.back().xStart - m;
            lo = std::min(lo, to); hi = std::max(hi, to);
            const bool fits = !f[j].crashed && f[j].r.size() == 6 && f[j].r[4].came == 0 && from > -3.2 && from < -0.9 && to > 0 && to < 4;
            if (!fits) std::printf("     level %d, tumbler %d, plan %d: mat at %.2f, he takes off %.2f from it and lands at %.2f\n", (int)(j / n % 3), (int)(j % n), (int)(j / (3 * n)), m, from, to);
            on &= fits;
        }
        std::printf("     the mat: medium %.1f m from his hands with everything at 0, %.1f at 1; he lands %.1f to %.1f m behind its edge\n", mat[n], mat[n + 2], lo, hi);
        check(on, "five skills: the last one takes off before the mat and lands on it, for every tumbler and level, with a salto on the way as well");
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
}
