// Landing tuner: random + pattern search over the landing technique (the
// parameters of the final Landing element, shared by every pass) so that a set
// of passes all stick their landing. Robustness over several passes matters
// more than one perfect landing (single-pass tuning found fragile optima).
// usage: tune_landing --vars k:lo:hi,... [--pass a,b --speed v]... [--n 300]
//                     [--set key=val ...] [--seed 1]
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <random>
#include <sstream>
#include <thread>
#include "tumble/skills.hpp"
using namespace tumble;

struct Var { std::string key; double lo, hi; };
struct Case { std::vector<SkillId> pass; double speed; };

static std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> r; std::stringstream ss(s); std::string x;
    while (std::getline(ss, x, c)) if (!x.empty()) r.push_back(x);
    return r;
}

int main(int argc, char** argv) {
    std::vector<Var> vars; std::vector<Case> cases; Params fixed; int N = 300; unsigned seed = 1;
    double speed = 4.46; double quick = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--vars") for (auto& v : split(argv[++i], ',')) { auto p = split(v, ':'); vars.push_back({p[0], std::stod(p[1]), std::stod(p[2])}); }
        else if (a == "--speed") speed = atof(argv[++i]);
        else if (a == "--pass") { Case c; for (auto& n : split(argv[++i], ',')) c.pass.push_back(skillFromName(n)); c.speed = speed; cases.push_back(c); }
        else if (a == "--set") { auto s = std::string(argv[++i]); auto e = s.find('='); fixed[s.substr(0, e)] = std::stod(s.substr(e + 1)); }
        else if (a == "--n") N = atoi(argv[++i]);
        else if (a == "--seed") seed = atoi(argv[++i]);
        else if (a == "--quick") quick = atof(argv[++i]);   // weight of the stand-up time
    }
    Body body;
    // cost of one pass: 0 when stuck; otherwise grows with how badly it failed
    auto one = [&](const Case& c, const Params& lp, std::string* why) {
        std::vector<Params> prm(c.pass.size() + 1);
        prm[c.pass.size()] = lp;
        Simulator sim(body);
        PassController pc(sim, c.pass, prm);
        pc.adaptive = false;
        pc.reset(c.speed);
        pc.run(10.0, 4e-4);
        const auto& R = pc.reports();
        if (why) *why = pc.crashed() ? pc.crashReason() : (R.back().stuck ? "stuck" : "not stuck");
        if (R.empty() || R.back().id != SkillId::Landing) return 200.0;   // never reached the landing
        if (pc.crashed()) return 50.0 + 30.0 * std::max(0.0, 1.0 - (sim.time() - R.back().tStart));
        if (!R.back().stuck) return 10.0 + 20.0 * std::fabs(R.back().comOverFeet);
        // natural landings (QA v5): short absorb, up by ~0.3-0.4 s
        const double sa = R.back().standAt < 0 ? 1.5 : R.back().standAt;
        return quick * 10.0 * std::max(0.0, sa - 0.3);
    };
    auto eval = [&](const std::vector<double>& x, bool print = false) {
        Params lp = fixed;
        for (size_t k = 0; k < vars.size(); ++k) lp[vars[k].key] = x[k];
        double c = 0;
        for (auto& cs : cases) {
            std::string why;
            const double ci = one(cs, lp, print ? &why : nullptr);
            c += ci;
            if (print) {
                std::string n; for (auto s : cs.pass) { n += skillName(s); n += ' '; }
                printf("  %-50s %6.1f %s\n", n.c_str(), ci, why.c_str());
            }
        }
        return c;
    };
    const size_t D = vars.size();
    std::mt19937 rng(seed);
    std::vector<std::vector<double>> samples(N, std::vector<double>(D));
    for (auto& s : samples) for (size_t k = 0; k < D; ++k) s[k] = std::uniform_real_distribution<double>(vars[k].lo, vars[k].hi)(rng);
    {
        auto d = defaultParams(SkillId::Landing);
        for (size_t k = 0; k < D; ++k) samples[0][k] = std::clamp(fixed.count(vars[k].key) ? fixed[vars[k].key] : d[vars[k].key], vars[k].lo, vars[k].hi);
    }
    std::vector<double> cost(N);
    std::atomic<int> idx{0};
    std::vector<std::thread> th;
    for (int w = 0; w < 4; ++w) th.emplace_back([&]() { int i; while ((i = idx++) < N) cost[i] = eval(samples[i]); });
    for (auto& t : th) t.join();
    int best = 0;
    for (int i = 1; i < N; ++i) if (cost[i] < cost[best]) best = i;
    std::vector<int> order(N); for (int i = 0; i < N; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return cost[a] < cost[b]; });
    printf("random search: best cost %.2f, default %.2f; 5 best: ", cost[best], cost[0]);
    for (int i = 0; i < 5 && i < N; ++i) printf("%.1f ", cost[order[i]]);
    printf("\n");
    std::vector<double> x = samples[best]; double fx = cost[best];
    std::vector<double> step(D); for (size_t k = 0; k < D; ++k) step[k] = (vars[k].hi - vars[k].lo) * 0.1;
    for (int it = 0; it < 10 && fx > 0; ++it) {
        std::vector<std::vector<double>> nb;
        for (size_t k = 0; k < D; ++k) for (int sgn : {-1, 1}) { auto y = x; y[k] = std::clamp(y[k] + sgn * step[k], vars[k].lo, vars[k].hi); nb.push_back(y); }
        std::vector<double> nc(nb.size()); std::atomic<int> j{0}; std::vector<std::thread> t2;
        for (int w = 0; w < 4; ++w) t2.emplace_back([&]() { int i; while ((i = j++) < (int)nb.size()) nc[i] = eval(nb[i]); });
        for (auto& t : t2) t.join();
        int bi = -1; for (size_t i = 0; i < nb.size(); ++i) if (nc[i] < fx) { fx = nc[i]; bi = i; }
        if (bi >= 0) x = nb[bi]; else for (auto& s : step) s *= 0.5;
    }
    printf("final cost %.2f\n", fx);
    eval(x, true);
    for (size_t k = 0; k < D; ++k) printf("  {\"%s\", %.4f},\n", vars[k].key.c_str(), x[k]);
}
