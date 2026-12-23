#pragma once
// A player's own whip style, made in the pose tool: how the joints and the body differ from the standard whip, and
// how high he goes. Reads a tumble-style/1 file (see README.md here) and gives the engine its whip clips with the
// style in them. Uses only PassController::setClip and the takeoff parameter guideVz.
#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include "tumble/clip.hpp"
#include "tumble/skills.hpp"

namespace tumble_style {

using tumble::Clip; using tumble::ClipPhase; using tumble::Pose; using tumble::Quat; using tumble::Vec3;

// Heights the engine flies well (2026-12-23): lower and he doesn't get round, higher is past what a whip looks like.
constexpr double kLowest = -0.03, kHighest = 0.22;

struct Change { Vec3 move, turn; Pose joints; };   // against the standard whip: pelvis (m; rotation vector, rad) and joint angles (rad)
struct Phase { std::string kind; std::vector<Change> samples; };

struct WhipStyle {
    std::string name;
    double height = 0;            // m, top of the centre of mass above (+) or below (-) the standard whip's
    std::vector<Phase> phases;    // feet, air; samples evenly over the phase

    // takeoff speed (m/s) for this style where the standard whip leaves with vz
    double takeoffVz(double vz) const {
        return std::sqrt(std::max(0.25, vz * vz + 2 * 9.81 * std::clamp(height, kLowest, kHighest)));
    }
    Change at(size_t phase, double s) const {
        if (phase >= phases.size() || phases[phase].samples.empty()) return {};
        const auto& v = phases[phase].samples;
        const double x = std::clamp(s, 0.0, 1.0) * (v.size() - 1);
        const size_t j = std::min(v.size() < 2 ? 0 : v.size() - 2, (size_t)x), k = std::min(j + 1, v.size() - 1);
        const double f = x - j;
        return {v[j].move + (v[k].move - v[j].move) * f, v[j].turn + (v[k].turn - v[j].turn) * f, Pose::lerp(v[j].joints, v[k].joints, f)};
    }

    // false and a reason in `why` when the file isn't a whip style
    static bool parse(std::istream& in, WhipStyle& out, std::string* why = nullptr) {
        auto bad = [&](const char* m) { if (why) *why = m; return false; };
        std::string tag, skill, word, line;
        if (!(in >> tag >> skill) || tag != "tumble-style/1") return bad("not a tumble-style/1 file");
        if (skill != "whip") return bad("not a style for the whip");
        WhipStyle s;
        while (in >> word) {
            if (word == "name") { std::getline(in >> std::ws, s.name); if (!s.name.empty() && s.name.back() == '\r') s.name.pop_back(); }
            else if (word == "height") in >> s.height;
            else if (word == "phase") {
                Phase p; int n = 0;
                in >> p.kind >> n;
                if (!in || n < 2 || n > 1000) return bad("damaged file");
                for (int i = 0; i < n; ++i) {
                    Change c;
                    in >> c.move.x >> c.move.y >> c.move.z >> c.turn.x >> c.turn.y >> c.turn.z;
                    for (int j = 0; j < tumble::kNumSeg; ++j) for (int k = 0; k < 3; ++k) in >> c.joints.q[j][k];
                    c.joints.q[0] = {0, 0, 0};
                    double sum = tumble::dot(c.move, c.move) + tumble::dot(c.turn, c.turn);
                    for (const auto& q : c.joints.q) sum += tumble::dot(q, q);
                    if (!in || !std::isfinite(sum)) return bad("damaged file");
                    p.samples.push_back(c);
                }
                s.phases.push_back(std::move(p));
            } else std::getline(in, line);   // a line for the pose tool ("edit ...") or from a later version
        }
        if (s.phases.size() != 2 || s.phases[0].kind != "feet" || s.phases[1].kind != "air" || !std::isfinite(s.height)) return bad("damaged file");
        out = std::move(s);
        return true;
    }
    static bool load(const std::string& path, WhipStyle& out, std::string* why = nullptr) {
        std::ifstream in(path);
        if (!in) { if (why) *why = "cannot open the file"; return false; }
        return parse(in, out, why);
    }
};

namespace detail {
inline double smooth(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3 - 2 * x); }
inline void add(ClipPhase& p, size_t i, const Change& c, double w) {
    for (int j = 1; j < tumble::kNumSeg; ++j) p.samples[i].q[j] = p.samples[i].q[j] + c.joints.q[j] * w;
    if (!p.hasRoot()) return;
    p.rootP[i] = p.rootP[i] + c.move * w;
    const double a = std::sqrt(tumble::dot(c.turn, c.turn));
    if (a > 1e-9) p.rootQ[i] = (Quat::fromAxisAngle(c.turn, a * w) * p.rootQ[i]).normalized();
}
// The style in a whip clip. from / to: is what comes before / after it in the style too? If not, the style grows over
// the feet contact, or fades out over the second half of the flight, so the pose at that join stays the standard one.
inline std::shared_ptr<Clip> styled(const Clip& c, const WhipStyle& s, bool from, bool to) {
    auto r = std::make_shared<Clip>(c);
    if (r->phases.size() != 2) return r;
    for (size_t k = 0; k < 2; ++k) for (size_t i = 0, n = r->phases[k].samples.size(); i < n; ++i) {
        const double u = n > 1 ? double(i) / (n - 1) : 0;
        add(r->phases[k], i, s.at(k, u), k == 0 ? (from ? 1 : smooth(u)) : (to ? 1 : 1 - smooth(2 * u - 1)));
    }
    return r;
}
// Another skill that comes down into a whip: it ends in the style's first pose.
inline std::shared_ptr<Clip> into(const Clip& c, const WhipStyle& s) {
    auto r = std::make_shared<Clip>(c);
    if (r->phases.empty() || r->phases.back().kind != "air") return r;
    auto& p = r->phases.back(); const Change first = s.at(0, 0);
    for (size_t i = 0, n = p.samples.size(); i < n; ++i) add(p, i, first, smooth(2 * (n > 1 ? double(i) / (n - 1) : 0) - 1));
    return r;
}
}  // namespace detail

// Puts the style into the engine's whips (nullptr: back to the standard whip). `clips` are the engine's built-in clips
// by key. Call it between passes, not while a pass runs. The height is not in the clips: give each whip
// {"guideVz", style.takeoffVz(<its own guideVz>)}.
inline void use(const WhipStyle* s, const std::map<std::string, std::shared_ptr<Clip>>& clips) {
    static std::vector<std::string> mine;
    for (const auto& k : mine) tumble::PassController::setClip(k, nullptr);
    mine.clear();
    if (!s) return;
    auto set = [&](const std::string& k, std::shared_ptr<Clip> c) { tumble::PassController::setClip(k, std::move(c)); mine.push_back(k); };
    auto has = [&](const std::string& k) { return clips.count(k) > 0; };
    const auto std_ = clips.find("whip");
    if (std_ == clips.end()) return;
    for (const auto& [k, c] : clips) {
        if (k == "whip") set(k, detail::styled(*c, *s, true, true));
        else if (k.rfind("whip__to__", 0) == 0) set(k, detail::styled(*c, *s, true, false));
        else if (k.size() > 6 && k.compare(k.size() - 6, 6, "__whip") == 0 && k.find("__to__") == std::string::npos) set(k, detail::styled(*c, *s, false, true));
        else if (k.size() > 10 && k.compare(k.size() - 10, 10, "__to__whip") == 0 && !has(k.substr(0, k.size() - 10) + "__whip")) set(k, detail::into(*c, *s));
    }
    // a handspring uses one clip for every way out of it, and so does a whip into a handspring
    if (const auto h = clips.find("back_handspring"); h != clips.end()) {
        if (!has("back_handspring__to__whip")) set("back_handspring__to__whip", detail::into(*h->second, *s));
        if (!has("whip__to__back_handspring")) set("whip__to__back_handspring", detail::styled(*std_->second, *s, true, false));
    }
}

}  // namespace tumble_style
