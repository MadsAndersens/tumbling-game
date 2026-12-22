// Technique tuner: random search + pattern search over chosen technique
// parameters of one skill in a pass so that the simulated skill matches target
// values (e.g. published takeoff velocities).
// usage: tune --pass a,b,c --skill i --vars k:lo:hi,... --targets field=val:tol,...
//             [--set i.key=val ...] [--n 400] [--seed 1]
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <sstream>
#include <thread>
#include "tumble/skills.hpp"
using namespace tumble;

struct Var { std::string key; double lo, hi; };
struct Target { std::string field; double val, tol; };

static std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> r; std::stringstream ss(s); std::string x;
    while (std::getline(ss, x, c)) if (!x.empty()) r.push_back(x);
    return r;
}
static double field(const SkillReport& r, const std::string& f) {
    if (f == "vx") return r.vTakeoff.x; if (f == "vz") return r.vTakeoff.z; if (f == "Ly") return r.LTakeoff.y;
    if (f == "tc") return r.contactTime; if (f == "grf") return r.peakGrf; if (f == "flight") return r.flightTime;
    if (f == "peak") return r.peakCom; if (f == "somer") return r.somersault; if (f == "twist") return r.twist;
    if (f == "gap") return r.preHandFlight;
    if (f == "facingBack") return 180.0 - std::fabs(r.facingLand);   // 0 when facing -x
    if (f == "facingFwd") return std::fabs(r.facingLand);            // 0 when facing +x
    if (f == "vland") return r.vLandVert; if (f == "trunk") return r.trunkAngleLand;
    // state handed to the next element at touchdown (compare with its start* values)
    if (f == "Lx") return r.LTakeoff.x; if (f == "Lz") return r.LTakeoff.z;   // cartwheel / twist momentum
    if (f == "tdvx") return r.vLandHoriz; if (f == "tdvz") return r.vLandVert;
    if (f == "tdlean") return r.leanLand; if (f == "tdomega") return r.omegaLand;
    if (f == "tdyaw") return r.yawLand; if (f == "tdtwist") return r.twistRateLand; if (f == "tdroll") return r.rollLand;
    if (f == "tdleg") return r.legLand; if (f == "tdcom") return r.comLand;
    fprintf(stderr, "unknown field %s\n", f.c_str()); exit(2);
}

int main(int argc, char** argv) {
    std::vector<SkillId> pass; int skill = 0; std::vector<Var> vars; std::vector<Target> targets;
    std::vector<Params> base; int vskill = -1; int N = 400; unsigned seed = 1; int require = -1; double speed = 6.5;
    std::vector<std::pair<int, std::pair<std::string, double>>> sets;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() { return std::string(argv[++i]); };
        if (a == "--pass") for (auto& n : split(next(), ',')) pass.push_back(skillFromName(n));
        else if (a == "--skill") skill = atoi(argv[++i]);
        else if (a == "--vars-skill") vskill = atoi(argv[++i]);   // element whose params are tuned (default: --skill)
        else if (a == "--n") N = atoi(argv[++i]);
        else if (a == "--require") require = atoi(argv[++i]);
        else if (a == "--seed") seed = atoi(argv[++i]);
        else if (a == "--speed") speed = atof(argv[++i]);
        else if (a == "--vars") for (auto& v : split(next(), ',')) { auto p = split(v, ':'); vars.push_back({p[0], std::stod(p[1]), std::stod(p[2])}); }
        else if (a == "--targets") for (auto& v : split(next(), ',')) { auto p = split(v, '='); auto q = split(p[1], ':'); targets.push_back({p[0], std::stod(q[0]), std::stod(q[1])}); }
        else if (a == "--set") { auto s = next(); auto dot = s.find('.'); auto eq = s.find('=');
            sets.push_back({std::stoi(s.substr(0, dot)), {s.substr(dot + 1, eq - dot - 1), std::stod(s.substr(eq + 1))}}); }
    }
    if (vskill < 0) vskill = skill;
    base.resize(pass.size() + 1);
    for (auto& s : sets) base[s.first][s.second.first] = s.second.second;
    Body body;
    auto eval = [&](const std::vector<double>& x, SkillReport* out = nullptr, std::string* why = nullptr) {
        auto prm = base;
        for (size_t k = 0; k < vars.size(); ++k) prm[vskill][vars[k].key] = x[k];
        Simulator sim(body);
        PassController pc(sim, pass, prm);
        pc.adaptive = false;  // tune the nominal technique itself
        pc.reset(speed);
        pc.run(8.0, 4e-4);
        const auto& R = pc.reports();
        // skill finished = a later skill has started (landing included)
        if (require > 0 && (int)R.size() <= require + 1 && (int)R.size() > skill + 1) {
            if (why) *why = pc.crashReason();
            return 3000.0 + 100.0 * (require + 1 - (int)R.size());
        }
        if ((int)R.size() <= skill + 1) {
            if (why) *why = pc.crashReason();
            double prog = R.size() > (size_t)skill ? 100.0 * (1.0 - std::min(1.0, R.back().peakCom / 3)) : 200.0;
            return 1e4 + prog;
        }
        double c = 0;
        for (auto& t : targets) { double d = (field(R[skill], t.field) - t.val) / t.tol; c += d * d; }
        if (skill + 1 >= (int)pass.size() || pass[skill + 1] == SkillId::Landing) {
            if (pc.crashed()) c += 50 + 20 * std::max(0.0, 1.5 - (sim.time() - R.back().tStart));  // landing failed (less if it held longer)
            else if (!R.back().stuck) c += 10 + 20 * std::fabs(R.back().comOverFeet);
        }
        // strength: penalise peak joint moments above the athlete's limits
        const double sr = R[skill].strengthRatio;
        // allow up to 1.3 (eccentric moments exceed isometric strength by ~40%)
        if (sr > 1.3) c += 100 * (sr - 1.3) * (sr - 1.3) + 5 * (sr - 1.3);
        if (out) *out = R[skill];
        if (why) *why = pc.crashed() ? pc.crashReason() : "ok";
        return c;
    };
    const size_t D = vars.size();
    std::mt19937 rng(seed);
    std::vector<std::vector<double>> samples(N, std::vector<double>(D));
    for (auto& s : samples) for (size_t k = 0; k < D; ++k) s[k] = std::uniform_real_distribution<double>(vars[k].lo, vars[k].hi)(rng);
    // include the current defaults as sample 0
    { auto d = defaultParams(pass[vskill]); for (size_t k = 0; k < D; ++k) samples[0][k] = std::clamp(base[vskill].count(vars[k].key) ? base[vskill][vars[k].key] : d[vars[k].key], vars[k].lo, vars[k].hi); }
    std::vector<double> cost(N);
    std::atomic<int> idx{0};
    std::vector<std::thread> th;
    for (int w = 0; w < 4; ++w) th.emplace_back([&]() { int i; while ((i = idx++) < N) cost[i] = eval(samples[i]); });
    for (auto& t : th) t.join();
    int best = 0;
    for (int i = 1; i < N; ++i) if (cost[i] < cost[best]) best = i;
    int ok = 0; for (int i = 0; i < N; ++i) if (cost[i] < 1e4) ok++;
    printf("random search: %d/%d completed the skill; best cost %.3f (default cost %.3f)\n", ok, N, cost[best], cost[0]);
    std::vector<double> x = samples[best]; double fx = cost[best];
    // pattern search
    std::vector<double> step(D); for (size_t k = 0; k < D; ++k) step[k] = (vars[k].hi - vars[k].lo) * 0.1;
    for (int it = 0; it < 12; ++it) {
        // evaluate 2D neighbours in parallel
        std::vector<std::vector<double>> nb; for (size_t k = 0; k < D; ++k) for (int sgn : {-1, 1}) { auto y = x; y[k] = std::clamp(y[k] + sgn * step[k], vars[k].lo, vars[k].hi); nb.push_back(y); }
        std::vector<double> nc(nb.size()); std::atomic<int> j{0}; std::vector<std::thread> t2;
        for (int w = 0; w < 4; ++w) t2.emplace_back([&]() { int i; while ((i = j++) < (int)nb.size()) nc[i] = eval(nb[i]); });
        for (auto& t : t2) t.join();
        int bi = -1; for (size_t i = 0; i < nb.size(); ++i) if (nc[i] < fx) { fx = nc[i]; bi = i; }
        if (bi >= 0) x = nb[bi]; else for (auto& s : step) s *= 0.5;
    }
    SkillReport r; std::string why;
    fx = eval(x, &r, &why);
    printf("final cost %.4f (%s)\n", fx, why.c_str());
    for (size_t k = 0; k < D; ++k) printf("  {\"%s\", %.4f},\n", vars[k].key.c_str(), x[k]);
    for (auto& t : targets) printf("  %s = %.3f (target %.3f +- %.3f)\n", t.field.c_str(), field(r, t.field), t.val, t.tol);
    printf("  strength %.2f (%s)\n", r.strengthRatio, segName(r.worstJoint));
    printf("  gap %.3f vx %.2f vz %.2f Ly %.1f tc %.3f grf %.0f flight %.3f somer %.2f twist %.2f trunk %.1f\n", r.preHandFlight, r.vTakeoff.x, r.vTakeoff.z,
           r.LTakeoff.y, r.contactTime, r.peakGrf, r.flightTime, r.somersault, r.twist, r.trunkAngleLand);
}
