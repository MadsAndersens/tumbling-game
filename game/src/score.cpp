#include "score.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace tumble;

namespace score {
namespace {
constexpr double kDeg = 180 / 3.14159265358979;

double angleBetween(const Vec3& a, const Vec3& b) {
    const double n = norm(a) * norm(b);
    return n < 1e-9 ? 0 : std::acos(std::clamp((a.x * b.x + a.y * b.y + a.z * b.z) / n, -1.0, 1.0)) * kDeg;
}

// The line of the body in one sample (degrees; 0 = straight, legs together).
struct Line { double knees, hips, apart; };
Line bodyLine(const Sample& s) {
    const Vec3 thL = s.o[ShankL] - s.o[ThighL], thR = s.o[ShankR] - s.o[ThighR];
    const Vec3 shL = s.o[FootL] - s.o[ShankL], shR = s.o[FootR] - s.o[ShankR];
    const Vec3 mid = (s.o[ThighL] + s.o[ThighR]) * 0.5;
    const Vec3 trunk = mid - s.o[Head];
    return {std::max(angleBetween(thL, shL), angleBetween(thR, shR)), angleBetween(trunk, (thL + thR) * 0.5), angleBetween(thL + shL, thR + shR)};
}

// The middle part of a flight, where a shape has to be held (judges do not
// look at the line once the body comes down to the landing).
struct Held { double knees = 0, hips = 0, apart = 0; };
Held heldLine(const Timeline& tl, double t0, double t1) {
    std::vector<double> k, h, a;
    for (int i = 0; i <= 24; ++i) {
        const Line l = bodyLine(tl.at(t0 + (t1 - t0) * (0.25 + 0.45 * i / 24)));
        k.push_back(l.knees); h.push_back(l.hips); a.push_back(l.apart);
    }
    auto high = [](std::vector<double>& v) { std::sort(v.begin(), v.end()); return v[v.size() * 3 / 4]; };
    return {high(k), high(h), high(a)};
}

struct Rng {
    uint32_t s;
    double next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s >> 8) / double(1 << 24); }   // [0, 1)
};

double round1(double v) { return std::round(v * 10) / 10; }

// Six marks around the true value and the sum of the two middle ones.
double panel(double v, double most, const std::array<double, kJudges>& strict, Rng& rng, std::array<double, kJudges>* marks = nullptr) {
    std::array<double, kJudges> m{};
    for (int j = 0; j < kJudges; ++j) m[j] = v <= 0 ? 0 : std::clamp(round1(v * strict[j] + (rng.next() - 0.5) * 0.12), 0.0, most);
    if (marks) *marks = m;
    std::sort(m.begin(), m.end());
    return m[kJudges / 2 - 1] + m[kJudges / 2];
}

std::string seconds(double s) { return fixed(std::fabs(s), 2) + " s"; }
}  // namespace

std::string fixed(double v, int decimals) {
    char b[32];
    std::snprintf(b, sizeof b, "%.*f", decimals, v);
    return b;
}

double saltoDifficulty(int som, int half, Shape shape) {
    som = std::max(1, som);
    half = std::max(0, half);
    double v = 0.5 * som;
    for (int h = 1; h <= half; ++h) {
        if (som == 1) v += h <= 4 ? 0.2 : h <= 6 ? 0.3 : 0.4;
        else if (som == 2) v += h <= 2 ? 0.1 : h <= 4 ? 0.2 : h <= 6 ? 0.3 : 0.4;
        else v += h <= 2 ? 0.3 : 0.4;
    }
    const bool pike = shape == Shape::Pike, straight = shape == Shape::Open || shape == Shape::Tight;
    if (som == 1) {
        if (half == 0 && (pike || straight)) v += 0.1;
    } else {
        if (pike) v += 0.1 * (som - 1);
        if (straight) v += 0.2 * (som - 1);
        v *= som;
    }
    return v;
}

std::string skillList(const PassOutcome& o) {
    std::string s;
    for (size_t i = 0; i < o.elements.size();) {
        const auto& e = o.elements[i];
        size_t n = 1;
        while (i + n < o.elements.size() && o.elements[i + n].name == e.name) ++n;
        if (e.kind != 0) {
            std::string w = e.name;
            if (n > 1) w = std::to_string(n) + (e.kind == 2 ? " whips" : e.kind == 1 ? " handsprings" : " " + e.name);
            s += (s.empty() ? "" : ", ") + w;
        }
        i += n;
    }
    return s;
}

Card judge(const PassOutcome& o, const Timeline& tl, double trackEnd, uint32_t seed, const std::set<std::string>* used, bool training) {
    Card c;
    Rng rng{seed * 2654435761u | 1u};
    std::array<double, kJudges> strict{};
    for (auto& s : strict) s = 0.85 + 0.3 * rng.next();

    std::set<std::string> seen;
    int fulls = 0;
    const int n = int(o.elements.size());
    for (int i = 0; i < n; ++i) {
        const ElementResult& e = o.elements[i];
        if (e.tTakeoff <= 0) continue;   // it never left the floor
        Element el;
        el.name = e.name;
        el.height = e.peakCom;
        el.takeoff = e.tTakeoff;
        el.land = e.tTakeoff + e.flight;
        el.x0 = tl.at(el.takeoff).com.x;
        el.x1 = tl.at(el.land).com.x;
        const bool last = i + 1 == n;
        const bool fell = last && o.crashed;
        const bool salto = e.kind == 3;
        auto fault = [&](double v, const std::string& text) { if (v >= 0.03) el.faults.push_back({v, text}); };

        // ---- difficulty
        if (salto) {
            el.somersaults = std::max(1, int(std::lround(e.somersault)));
            el.halfTwists = int(std::lround(std::fabs(e.twist) * 2));
            el.worth = saltoDifficulty(el.somersaults, el.halfTwists, e.shape);
            const int sh = e.shape == Shape::Tuck ? 0 : e.shape == Shape::Pike ? 1 : 2;
            el.key = std::to_string(el.somersaults) + "/" + std::to_string(el.halfTwists) + "/" + std::to_string(sh);
            if (e.name.find("ront") != std::string::npos) el.key += "/forward";   // off a mini-tramp: another salto than the same one backwards
            // where in a double the twist lies makes it another element (13.4)
            if (el.somersaults > 1 && el.halfTwists > 0) el.key += "/" + e.name;
        } else {
            el.worth = e.kind == 2 ? 0.2 : 0.1;
        }
        if (fell) el.notCounted = "not landed on the feet";
        else if (salto && seen.count(el.key)) {
            // a full twist may be shown three times (13.1.1)
            if (el.key == "1/2/2" && fulls < 3) ++fulls;
            else el.notCounted = "already done in this pass";
        } else if (salto && used && used->count(el.key)) el.notCounted = "already done in the first final";
        if (salto) { if (el.key == "1/2/2" && !seen.count(el.key)) fulls = 1; seen.insert(el.key); }
        if (el.notCounted.empty()) {
            el.difficulty = el.worth;
            if (salto && i > 0 && el.worth >= 4.4 - 1e-9) el.bonus = 1.0;
        }

        // ---- execution
        // Even a clean element loses something: at the 2025 World final the
        // panel took about half a point per element from the winner (E 11.5 of
        // 20). This part is the same for everyone and is not shown as a fault.
        const double base = e.kind == 0 ? 0.18 : !salto ? 0.22 : 0.2 + 0.06 * el.somersaults;
        if (!salto && i > 0) {
            const ElementResult& b = o.elements[i - 1];
            if (b.came < 0) fault(0.2, "High, wobbly whip after a short salto");
            if (b.came > 0) fault(0.15, "Forced handspring after an over-rotated salto");
        }
        if (e.timing == "Late") fault(0.12, "Left the track late");
        else if (e.timing == "Early") fault(0.1, "Took off early");
        if (salto && !fell && el.land > el.takeoff + 0.2) {
            if (e.came < 0) fault(0.22 + std::min(0.15, 0.8 * std::fabs(e.kickOut)), e.kickOut < 0 ? "Let go " + seconds(e.kickOut) + " early, came down short" : "Came down short");
            else if (e.came > 0) fault(0.2 + std::min(0.15, 0.8 * std::fabs(e.kickOut)), e.kickOut > 0 ? "Let go " + seconds(e.kickOut) + " late, over-rotated" : "Over-rotated");
            else if (std::fabs(e.kickOut) > 0.02) fault(std::min(0.12, 1.4 * std::fabs(e.kickOut)), "Let go " + seconds(e.kickOut) + (e.kickOut > 0 ? " late" : " early"));
            // height: the time in the air a well-hit takeoff gives
            const double want = el.somersaults == 1 ? 0.85 : el.somersaults == 2 ? 1.05 : 1.1;
            fault(std::min(0.2, (want - e.flight) * 1.2), "Low: " + fixed(e.peakCom, 1) + " m at the top");
            const Held h = heldLine(tl, el.takeoff, el.land);
            const bool straight = e.shape == Shape::Open || e.shape == Shape::Tight;
            if (straight || e.shape == Shape::Pike) fault(h.knees > 45 ? 0.2 : h.knees > 25 ? 0.1 : 0, "Bent knees");
            if (straight) fault(h.hips > 55 ? 0.2 : h.hips > 35 ? 0.1 : 0, "Piked in a straight salto");
            fault(h.apart > 20 ? 0.1 : 0, "Legs apart");
            const double turns = std::fabs(e.twist) * 2;
            if (el.halfTwists > 0) fault(std::fabs(turns - std::lround(turns)) > 0.25 ? 0.2 : 0, "Twist not finished before the landing");
        }
        // his form (tumble::Athlete::style): a beginner's feet and arms are never quite still
        if (i > 0) fault((salto ? 0.12 : 0.06) * (1 - std::clamp(e.style, 0.0, 1.0)), "Loose form: feet, knees and arms");
        std::sort(el.faults.begin(), el.faults.end(), [](const Fault& a, const Fault& b) { return a.value > b.value; });
        double sum = base;
        for (const auto& f : el.faults) sum += f.value;
        if (el.notCounted.empty() || !fell) el.deduction = panel(std::min(0.5, sum), 0.5, strict, rng, &el.marks);
        c.elements.push_back(std::move(el));
    }

    // ---- what counts
    int done = 0;
    for (auto& e : c.elements) {
        c.D += e.difficulty + e.bonus;
        done += &e != &c.elements.back() || !o.crashed;
    }
    c.valid = std::min(done, o.skills);
    c.fell = o.crashed;
    c.hands = o.hands && !o.crashed;
    const double xEnd = tl.s.empty() ? 0 : tl.s.back().com.x;
    c.onMat = xEnd > trackEnd;

    // ---- the landing: only the largest fault counts (19.2.2)
    // (What he did on the mat, not how well he let go: that is a fault of the salto.)
    if (o.crashed) c.landing = {1.0, "Fall"};
    else if (o.hands) c.landing = {0.5, "Hands on the mat"};   // (19.2.2.2)
    else if (!c.elements.empty() && !o.stuck) c.landing = o.step > 0.4 ? Fault{0.3, "Big step on the landing"} : Fault{0.2, "Small step on the landing"};
    if (done > o.skills && c.landing.value < 1.0) c.landing = {1.0, std::to_string(done) + " elements, only " + std::to_string(o.skills) + " are allowed"};
    c.landingDeduction = c.landing.value >= 0.5 ? 2 * c.landing.value : panel(c.landing.value, 0.3, strict, rng);   // (no judge sees a fall or a hand otherwise)

    // ---- penalties
    if (!o.crashed && !c.elements.empty()) {
        if (o.elements.back().kind != 3 && !training) c.penalties.push_back({2.0, "The pass must end with a salto"});
        if (!c.onMat) c.penalties.push_back({0.4, "The last salto has to land on the mat"});
    }
    for (const auto& p : c.penalties) c.P += p.value;

    c.maxE = c.valid > 0 ? 2.0 * (c.valid + 2) : 0;   // 14.4: a mark counts from the elements done plus two
    c.E = c.maxE - c.landingDeduction;
    for (const auto& e : c.elements) c.E -= e.deduction;
    c.E = std::max(0.0, c.E);
    c.total = std::max(0.0, c.D + c.E - c.P);

    // ---- the most useful thing to say
    double worst = 0;
    auto offer = [&](double cost, const std::string& s) { if (cost > worst) { worst = cost; c.advice = s; } };
    for (const auto& e : c.elements)
        if (!e.faults.empty() && e.faults.front().value >= 0.19) {
            const std::string& t = e.faults.front().text;
            offer(2 * e.faults.front().value, e.name + ": " + char(std::tolower(t[0])) + t.substr(1));
        }
    if (done < o.skills && !o.crashed) offer(2.0 * (o.skills - done), std::to_string(done) + " elements. " + (o.skills == 5 ? "Five" : "Eight") + " give the full execution mark.");
    for (const auto& p : c.penalties) offer(p.value, p.text);
    if (training && !o.crashed && !o.elements.empty() && o.elements.back().kind != 3)
        offer(2.0, "Press Space on the last whip and end with a salto. In a competition this costs 2.0.");
    if (c.landing.value >= 0.3) offer(2 * c.landing.value, c.landing.text);
    if (o.crashed && !o.elements.empty()) {
        const ElementResult& e = o.elements.back();
        worst = 99;
        if (e.kind == 3 && std::fabs(e.kickOut) > 0.02) c.advice = "Let go " + seconds(e.kickOut) + (e.kickOut > 0 ? " too late: he turned too far" : " too early: he came up short");
        else c.advice = o.reason.empty() ? "Fall" : std::string(1, char(std::toupper(o.reason[0]))) + o.reason.substr(1);
    }
    return c;
}

Replayed replay(const KeyLog& k) {
    const auto run = replayKeys(k);
    Replayed r;
    r.done = run->done();
    r.out = run->outcome();
    r.tl = run->timeline();
    r.trackEnd = run->trackEnd();
    r.extraRun = run->extraRun();
    judgeFinalPosture(r.tl, r.out);
    r.card = judge(r.out, r.tl, r.trackEnd, kFreePlayJudges, nullptr, true);
    return r;
}

}  // namespace score
