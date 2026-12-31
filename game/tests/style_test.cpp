// The drawn style (src/style.cpp) over whole passes: nothing moves while he touches the floor,
// no jumps from picture to picture, the centre of mass stays, shapes stay believable.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "runup.hpp"
#include "style.hpp"
#include "tumble_figure/bone_pose.hpp"

using namespace tumble;

namespace {
int bad = 0;
void check(bool ok, const char* what, double v, double limit) {
    if (!ok) ++bad;
    std::printf("  %s %-58s %8.3f (limit %.3f)\n", ok ? "ok  " : "FAIL", what, v, limit);
}
double headToKnees(const Sample& s) {
    const Vec3 head = s.o[Head] + s.R[Head] * Vec3{0.02, 0, 0.17}, knees = (s.o[ShankL] + s.o[ShankR]) * 0.5;
    return norm(head - knees);
}
double elbow(const Sample& s, int upper) {   // degrees, 0 = straight
    const size_t u = size_t(upper);
    const Vec3 a = s.o[u + 1] - s.o[u], b = s.o[u + 2] - s.o[u + 1];
    return std::atan2(norm(cross(a, b)), dot(a, b)) * 180 / kPi;
}
double fold(const Sample& s) {   // degrees at the hips between the lines to shoulders and knees
    const Vec3 h = (s.o[ThighL] + s.o[ThighR]) * 0.5, a = (s.o[UpperArmL] + s.o[UpperArmR]) * 0.5 - h, b = (s.o[ShankL] + s.o[ShankR]) * 0.5 - h;
    return std::acos(std::clamp(dot(a, b) / (norm(a) * norm(b)), -1.0, 1.0)) * 180 / kPi;
}
double inShin(const Sample& s) {   // how deep a hand is inside its shin (m, below 0 = outside)
    static const Body body;
    double deep = -9;
    for (int side = 0; side < 2; ++side) {
        const size_t hand = side ? HandR : HandL, shank = side ? ShankR : ShankL;
        const Vec3 knee = s.o[shank], down = s.o[shank + 1] - knee;
        for (double u : {0.0, 0.5, 1.0}) {
            const Vec3 p = s.o[hand] + s.R[hand] * body.segments()[hand].distal * u;
            const double x = std::clamp(dot(p - knee, down) / dot(down, down), 0.0, 1.0);
            deep = std::max(deep, 0.05 - 0.02 * x - norm(p - (knee + down * x)));
        }
    }
    return deep;
}
Timeline fly(std::vector<SkillId> seq, double height, bool air = false) {
    LiveRun::whipHeight() = height;
    auto run = LiveRun::freePlay(seq.front(), true, Athlete{}, air);
    seq.erase(seq.begin());
    run->setAutoSequence(seq);
    run->goAtOnce();
    std::vector<KeyEvent> none;
    while (!run->done() && run->time() < 15) run->advance(run->time() + 0.1, none, 1e9);
    LiveRun::whipHeight() = 1;
    return run->timeline();
}
// Whips, then Space 0.03 s before the feet and a salto by these keys (s after its takeoff).
Timeline byKeys(const std::vector<KeyEvent>& keys, int whips = 3) {
    auto run = LiveRun::freePlay(SkillId::Whip, true, Athlete{});
    run->goAtOnce();
    bool pressed = false, off = false;
    std::vector<KeyEvent> now;
    while (!run->done() && run->time() < 15) {
        const double t = run->time();
        if (!pressed && run->currentElement() == whips && !run->inContactNow() && run->timeToTouchdown() < 0.03) { now.push_back({Key::Space, true, t, int(chooseFly(false, false, false, false, 1))}); pressed = true; }
        if (pressed && !off && run->currentElement() == whips + 1 && !run->inContactNow()) { off = true; for (KeyEvent k : keys) { k.t += t; now.push_back(k); } }
        run->advance(t + 1 / 120.0, now, 1e9);
    }
    return run->timeline();
}
double arched(const Sample& s) {   // how far his back is arched, from the hips to the chest (deg, below 0 = rounded forward)
    const Vec3 up = s.R[Pelvis].transpose() * s.R[Thorax].col(2);
    return -std::atan2(up.x, up.z) * 180 / kPi;
}
double chin(const Sample& s) {   // how far his head is bent forward (deg, below 0 = back)
    const Vec3 up = s.R[Thorax].transpose() * s.R[Head].col(2);
    return std::atan2(up.x, up.z) * 180 / kPi;
}
}  // namespace

int main() {
    using S = SkillId;
    const std::vector<std::pair<const char*, std::vector<S>>> passes = {
        {"whips, layout, double layout", {S::Whip, S::Whip, S::BackLayout, S::Whip, S::Whip, S::Whip, S::DoubleLayout}},
        {"tuck, pike, double tuck", {S::Whip, S::BackTuck, S::Whip, S::BackPike, S::Whip, S::Whip, S::DoubleBackTuck}},
        {"handspring, full, triple tuck", {S::Whip, S::BackHandspring, S::FullTwist, S::Whip, S::Whip, S::Whip, S::TripleBackTuck}}};
    std::vector<Timeline> tls;
    for (const auto& p : passes) tls.push_back(fly(p.second, 1));
    // saltos by keys: a double full, a full-full straight, a full-out straight, and one without a twist
    const std::vector<Timeline> twists = {byKeys({{Key::Shift, true, 0.05}, {Key::Shift, false, 0.45}}), byKeys({{Key::Up, true, 0}, {Key::Shift, true, 0}, {Key::Shift, false, 0.8}, {Key::Up, false, 0.8}}),
                                          byKeys({{Key::Up, true, 0}, {Key::Shift, true, 0.5}, {Key::Shift, false, 0.6}, {Key::Up, false, 0.8}})};
    const Timeline layout = byKeys({});
    const Timeline fullIn = byKeys({{Key::Left, true, 0.01}, {Key::Shift, true, 0.01}, {Key::Shift, false, 0.30}, {Key::Left, false, 1.05}}, 6);   // a triple tuck, full twist
    const Timeline lowFullIn = byKeys({{Key::Left, true, 0.01}, {Key::Shift, true, 0.01}, {Key::Shift, false, 0.25}, {Key::Left, false, 0.72}}, 1);   // a double, after a single whip
    tls.insert(tls.end(), twists.begin(), twists.end());
    tls.push_back(fullIn);
    tls.push_back(lowFullIn);
    std::vector<std::pair<std::string, Style>> styles;
    for (const auto& p : tumbler::presets()) styles.emplace_back(p.name, p.style);
    for (int k = 0; k < 6; ++k)
        for (float v : {-1.f, 1.f}) {
            Style s;
            static float Style::*const f[6] = {&Style::whipArch, &Style::layoutArch, &Style::pike, &Style::tuck, &Style::knees, &Style::arms};
            static const char* const n[6] = {"whip arch", "layout arch", "pike", "tuck", "knees", "arms"};
            s.*f[k] = v;
            styles.emplace_back(std::string(n[k]) + (v < 0 ? " -1" : " +1"), s);
        }
    styles.emplace_back("loose form", Style{});   // ("Classic" is the plain style)
    double usual = 0;   // the fastest a joint moves without a style, m/s against the centre of mass
    for (const auto& st : styles) {
        std::printf("%s\n", st.first.c_str());
        double worstT = 0; int worstI = 0, worstP = 0; int pass = -1; style::Shape shape_; double floor = 0, com = 0, extra = 0, head = 9, tight = 999, stretch = 0, twitch = 0;
        for (Timeline tl : tls) {
            if (st.first == "loose form") for (auto& s : tl.s) s.form = 0;
            Sample p0, q0;
            bool have = false, turning = false;
            double was0[2] = {}, now0[2] = {};
            ++pass;
            for (double t = -0.2; t <= tl.t1(); t += 1 / 120.0) {
                const Sample p = tl.at(t), q = style::apply(p, st.second);
                double move = 0, f = 0;
                for (int i = 0; i < kNumSeg; ++i) move = std::max(move, norm(q.o[size_t(i)] - p.o[size_t(i)]));
                for (float c : p.cpForce) f += c;
                if (f > 100) floor = std::max(floor, move);
                static const Body body;
                const auto& seg = body.segments();
                Vec3 c;
                double m = 0;
                for (int i = 0; i < kNumSeg; ++i) { c = c + (q.o[size_t(i)] + q.R[size_t(i)] * seg[size_t(i)].com) * seg[size_t(i)].mass; m += seg[size_t(i)].mass; }
                com = std::max(com, norm(c * (1 / m) - p.com));
                for (int i : {int(ForearmL), int(HandL), int(ForearmR), int(HandR)})
                    stretch = std::max(stretch, std::fabs(norm(q.o[size_t(i)] - q.o[size_t(i) - 1]) - norm(p.o[size_t(i)] - p.o[size_t(i) - 1])));
                if (have)
                    for (int side = 0; side < 2; ++side) {   // a twitch: the elbow's speed changes from one picture to the next
                        const int u = side ? int(UpperArmR) : int(UpperArmL);
                        const double was = elbow(p, u) - elbow(p0, u), now = elbow(q, u) - elbow(q0, u);
                        if (turning) {
                            const double e = std::fabs(now - now0[side]) - std::fabs(was - was0[side]);
                            twitch = std::max(twitch, e);
                        }
                        was0[side] = was; now0[side] = now;
                        turning |= side == 1;
                    }
                if (have)
                    for (int i = 0; i < kNumSeg; ++i) {
                        const double was = norm((p.o[size_t(i)] - p.com) - (p0.o[size_t(i)] - p0.com)) * 120, now = norm((q.o[size_t(i)] - q.com) - (q0.o[size_t(i)] - q0.com)) * 120;
                        usual = std::max(usual, was);
                        if (now - was > extra) { extra = now - was; worstT = t; worstI = i; worstP = pass; shape_ = style::shapeOf(p); }
                    }
                const auto shape = style::shapeOf(p);
                if (shape.pike > 0.9 && shape.air > 0.9) { head = std::min(head, headToKnees(q)); tight = std::min(tight, fold(q)); }
                p0 = p; q0 = q; have = true;
            }
        }
        check(twitch < 7.5, "elbow twitches (deg per picture, more than without)", twitch, 7.5);   // (10 to 18 when a straight arm was bent at once)
        check(floor < 0.012, "moved while on the floor (m)", floor, 0.012);
        check(com < 0.02, "centre of mass moved (m)", com, 0.02);
        check(stretch < 0.002, "arm got longer (m)", stretch, 0.002);
        check(extra < 7, "a joint faster than without (m/s)", extra, 7);
        std::printf("       pass %d, t %.3f, %s: air %.2f open %.2f pike %.2f tuck %.2f whip %.2f\n", worstP + 1, worstT, segName(worstI), shape_.air, shape_.open, shape_.pike, shape_.tuck, shape_.whip);
        if (head < 9) check(head > 0.38, "head to knees in the pike (m)", head, 0.38), std::printf("       fold %.1f deg\n", tight);
        // straight he twists without an arch, the shoulders rounded forward and the chin down, whatever his style
        double arch = -99, down = 99, apart = 0;
        for (const Timeline& tl : twists) {
            double round = -99;
            for (double t = 0; t <= tl.t1(); t += 1 / 120.0) {
                const Sample p = tl.at(t);
                if (p.twist < 0.4 || !p.twistHeld) continue;
                const Sample q = style::apply(p, st.second);
                arch = std::max(arch, arched(q)); round = std::max(round, -arched(q)); down = std::min(down, chin(q));
                apart = std::max(apart, norm(q.o[FootL] - q.o[FootR]));
            }
            check(round > 12, "most rounded forward in a twist (deg)", round, 12);
        }
        check(arch < 3, "arched while he twists (deg)", arch, 3);
        check(down > 0, "chin down while he twists (deg)", down, 0);
        check(apart < 0.11, "between the ankles while he twists (m)", apart, 0.11);   // (0.10 in a layout)
    }
    // ... and without a twist he keeps the arch of his style
    {
        double most[2] = {-99, -99};
        for (int k : {0, 1}) {
            Style s;
            s.layoutArch = float(k);
            for (double t = 0; t <= layout.t1(); t += 1 / 120.0) if (const Sample p = layout.at(t); p.airSom > 0.2f && p.airSom < 0.8f) most[k] = std::max(most[k], arched(style::apply(p, s)));
        }
        check(most[0] > 10, "a layout is arched (deg)", most[0], 10);
        check(most[1] > most[0] + 15, "... and more so in an arched style (deg)", most[1], most[0] + 15);
    }
    // the tuck: knees a little apart in every style and never wider than the cowboy, hands still on the shins
    auto gap = [](const Sample& s, int l, int r) { return norm(s.o[size_t(l)] - s.o[size_t(r)]); };
    auto offShin = [](const Sample& s, int hand, int shank) { const Vec3 v = s.R[size_t(shank)].transpose() * (s.o[size_t(hand)] - s.o[size_t(shank)]); return std::hypot(v.x, v.y); };
    const std::vector<std::pair<const char*, S>> tucks = {{"single", S::BackTuck}, {"double", S::DoubleBackTuck}, {"triple", S::TripleBackTuck}, {"full-in", S::FullInTuck}};
    for (bool air : {false, true})
        for (const auto& t : tucks) {
            std::vector<S> pass(air ? 3 : t.second == S::TripleBackTuck ? 6 : 3, S::Whip);   // (the air track is five skills)
            pass.push_back(t.second);
            const Timeline tl = fly(pass, 1, air);
            const double last = tl.t1();
            double full = 0;   // how far into the tuck he comes (less when he twists)
            for (double x = 0; x < last; x += 1 / 120.0) { const auto shape = style::shapeOf(tl.at(x)); full = std::max(full, shape.tuck * shape.air); }
            if (full < 0.6) { ++bad; std::printf("FAIL no tuck in the %s\n", t.first); continue; }
            std::vector<double> knees;
            for (const float k : {1.f, 0.f, -1.f}) {   // together, normal, cowboy
                Style s;
                s.knees = k;
                double most = 0, feet = 0, hands = 0, was = 0;
                for (double x = 0; x < last; x += 1 / 120.0) {
                    const Sample p = tl.at(x);
                    const auto shape = style::shapeOf(p);
                    if (shape.tuck * shape.air < 0.95 * full) continue;
                    const Sample q = style::apply(p, s);
                    if (gap(q, ShankL, ShankR) > most) { most = gap(q, ShankL, ShankR); feet = gap(q, FootL, FootR); was = gap(p, ShankL, ShankR); }
                    for (int side = 0; side < 2; ++side) hands = std::max(hands, offShin(q, side ? HandR : HandL, side ? ShankR : ShankL) - offShin(p, side ? HandR : HandL, side ? ShankR : ShankL));
                }
                std::printf("%s %s, knees %+.0f: %.0f cm apart (engine %.0f), feet %.0f, hands %.1f cm further from the shins\n", air ? "air track" : "track", t.first, k, most * 100, was * 100, feet * 100, hands * 100);
                knees.push_back(most);
                if (hands > 0.02) { ++bad; std::printf("FAIL hands off the shins\n"); }
            }
            if (!(knees[0] > 0.24 && knees[0] <= knees[1] && knees[1] <= knees[2])) { ++bad; std::printf("FAIL knees in the tuck\n"); }
            // on their way to the shins and off them again the hands don't go through the legs
            for (const auto& p : tumbler::presets()) {
                double deep = 0;
                for (double x = 0; x < last; x += 1 / 120.0) deep = std::max(deep, inShin(style::apply(tl.at(x), p.style)));
                check(deep < 0.01, (std::string("hand inside a shin (m), ") + p.name).c_str(), deep, 0.01);   // (Cowboy 0.016 to 0.019 when the hands followed late)
            }
        }
    // a full-in: after the twist he holds behind his knees, in a triple and in a low double alike, whatever his style.
    // Without a twist he gets round his shins
    {
        const Timeline triple = byKeys({{Key::Left, true, 0.01}, {Key::Left, false, 1.0}}, 6);
        double ahead = 0, above = 0, deep = 0;   // most over the pass (m): a hand before its thigh and above the knee in the tuck between those two somersaults, a hand inside a shin
        auto hold = [&](const Timeline& tl, const Style& st, double from, double to) {
            ahead = above = deep = -9;
            for (double x = 0; x < tl.t1(); x += 1 / 120.0) {
                const Sample p = tl.at(x), q = style::apply(p, st);
                deep = std::max(deep, inShin(q));
                if (p.airSom < from || p.airSom > to) continue;
                for (int side = 0; side < 2; ++side) {
                    const size_t hand = side ? HandR : HandL, thigh = side ? ThighR : ThighL;
                    const Vec3 at = q.R[thigh].transpose() * (q.o[hand] - q.o[thigh + 1]);
                    ahead = std::max(ahead, at.x);
                    above = std::max(above, at.z);
                }
            }
        };
        for (const auto& p : tumbler::presets()) {
            for (const bool low : {false, true}) {
                low ? hold(lowFullIn, p.style, 1.2, 1.4) : hold(fullIn, p.style, 1.45, 2.35);
                check(ahead < 0, (std::string(low ? "low full-in double" : "full-in triffis") + ", hand before the thigh (m), " + p.name).c_str(), ahead, 0);
                check(above < 0.15, "... above the knee (m)", above, 0.15);
                check(deep < 0.01, "... inside a shin on the way there and off (m)", deep, 0.01);
            }
            hold(triple, p.style, 1.45, 2.35);
            check(ahead > 0.35, "plain triple, hand before the thigh (m)", ahead, 0.35);
        }
    }
    // the feet: stretched further the cleaner his form, and never pulled up
    {
        double was = 0;
        for (const float form : {0.f, 0.5f, 1.f}) {
            double least = 999;
            for (double x = 0; x < tls[0].t1(); x += 1 / 120.0) {
                Sample p = tls[0].at(x);
                if (style::shapeOf(p).air < 1 || std::min(p.o[FootL].z, p.o[FootR].z) < 0.95) continue;
                p.form = form;
                const Sample q = style::apply(p, Style{});
                for (int j : {int(FootL), int(FootR)}) least = std::min(least, Body::jointAngles(j, q.R[size_t(j) - 1].transpose() * q.R[size_t(j)]).x * 180 / kPi);
            }
            std::printf("form %.1f: feet pointed at least %.0f deg\n", form, least);
            check(least > std::max(25.0, was + 5), "feet more pointed with better form (deg)", least, std::max(25.0, was + 5));
            was = least;
        }
    }
    // the woman's shorter arms: hands that carry her or hold her legs stay where they are, and nothing jumps
    {
        double off = 0, held = 0, extra = 0, twitch = 0, stretch = 0, spin = 0;
        int down = 0, holding = 0;
        auto pass = [&](const std::vector<Sample>& v) {
            for (size_t i = 0; i < v.size(); ++i) {
                const Sample q = style::womanArms(v[i]);
                for (int u : {int(UpperArmL), int(UpperArmR)}) {
                    const size_t a = size_t(u), h = a + 2, shank = u == UpperArmL ? size_t(ShankL) : size_t(ShankR);
                    const double moved = norm(q.o[h] - v[i].o[h]);
                    if (v[i].o[h].z < 0.10) { off = std::max(off, moved); ++down; }
                    const Vec3 at = v[i].R[shank].transpose() * (v[i].o[h] - v[i].o[shank]);
                    if (std::hypot(at.x, at.y) < 0.11 && at.z < 0 && at.z > -0.40) { held = std::max(held, moved); ++holding; }
                    const double k = tumble_figure::kWomanArm;
                    stretch = std::max(stretch, std::fabs(norm(q.o[a + 1] - q.o[a]) - k * norm(v[i].o[a + 1] - v[i].o[a])));
                    stretch = std::max(stretch, std::fabs(norm(q.o[h] - q.o[a + 1]) - k * norm(v[i].o[h] - v[i].o[a + 1])));
                    if (!i) continue;
                    const Sample& w = v[i - 1];
                    const Sample b = style::womanArms(w);
                    const double dt = v[i].t - w.t;
                    for (size_t j : {a, a + 1, h}) extra = std::max(extra, (norm(q.o[j] - b.o[j]) - norm(v[i].o[j] - w.o[j])) / dt);
                    auto turned = [](const Mat3& m, const Mat3& n) { const Mat3 d = m.transpose() * n; return std::acos(std::clamp((d(0, 0) + d(1, 1) + d(2, 2) - 1) / 2, -1.0, 1.0)) * 180 / kPi; };
                    spin = std::max(spin, turned(q.R[h], b.R[h]) - turned(v[i].R[h], w.R[h]));
                    twitch = std::max(twitch, std::fabs(elbow(q, u) - elbow(b, u)) - std::fabs(elbow(v[i], u) - elbow(w, u)));
                }
            }
        };
        for (const Timeline& tl : tls) {
            std::vector<Sample> v;
            for (double x = 0; x < tl.t1(); x += 1 / 120.0) v.push_back(tl.at(x));
            pass(v);
        }
        pass(makeRunUp(Body(), false).samples);
        std::printf("woman's arms: %d hands on the floor, %d on the legs\n", down, holding);
        check(down > 20 && holding > 20, "pictures with a hand on the floor and on the legs", std::min(down, holding), 20);
        check(off < 0.002, "her hand moves on the floor (m)", off, 0.002);
        check(held < 0.004, "her hand moves on the leg (m)", held, 0.004);
        check(stretch < 0.001, "her arm changes its length (m)", stretch, 0.001);
        check(extra < 2, "a joint of her arm faster than the engine's (m/s)", extra, 2);
        check(spin < 6, "her hand turns faster (deg per picture, more than the engine's)", spin, 6);
        check(twitch < 3, "her elbow twitches (deg per picture, more than the engine's)", twitch, 3);
    }
    // the run-up: a foot on the floor stays where it is, and does not turn
    for (bool extra : {false, true}) {
        double slid = 0, turned = 0;
        for (int foot : {int(FootL), int(FootR)}) {
            const Vec3 ball{0.1239, foot == FootL ? 0.0139 : -0.0139, -0.0655};
            Vec3 at0, across0;
            bool down = false;
            for (const Sample& s : makeRunUp(Body(), extra).samples) {
                if (s.t > -0.68) break;
                const Vec3 at = s.o[size_t(foot)] + s.R[size_t(foot)] * ball, across = s.R[size_t(foot)].col(1);
                if (at.z > 0.006) { down = false; continue; }
                if (!down) { at0 = at; across0 = across; down = true; }
                slid = std::max(slid, std::hypot(at.x - at0.x, at.y - at0.y));
                turned = std::max(turned, std::acos(std::clamp(dot(across, across0), -1.0, 1.0)) * 180 / kPi);
            }
        }
        check(slid < 0.02, "run-up: a planted foot slides (m)", slid, 0.02);
        check(turned < 5, "run-up: a planted foot turns (deg)", turned, 5);
    }
    std::printf("fastest joint without a style %.1f m/s\n", usual);
    // the engine does the height
    double top[3];
    for (int k = 0; k < 3; ++k) {
        Style s;
        s.whipHeight = float(k - 1);
        const Timeline tl = fly(std::vector<S>(7, S::Whip), style::whipHeight(s));
        top[k] = 0;
        for (double t = 0.3; t < 3.0; t += 0.01) top[k] = std::max(top[k], tl.at(t).com.z);
    }
    std::printf("top of the whips: low %.2f, normal %.2f, high %.2f m\n", top[0], top[1], top[2]);
    if (!(top[0] + 0.06 < top[1] && top[1] + 0.06 < top[2]))   // to be seen both ways
        { ++bad; std::printf("FAIL whip height\n"); }
    std::printf(bad ? "%d FAILED\n" : "all ok\n", bad);
    return bad ? 1 : 0;
}
