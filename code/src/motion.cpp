#include "tumble/motion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include "tumble/sim.hpp"

namespace tumble {

RefMotion::RefMotion(std::string name, double t0, double dt, std::vector<MotionFrame> frames, Events events)
    : name_(std::move(name)), t0_(t0), dt_(dt), frames_(std::move(frames)), events_(std::move(events)) {
    if (frames_.size() < 2 || !(dt_ > 0)) throw std::runtime_error("motion " + name_ + ": needs at least two frames");
    // q and -q are the same orientation: keep neighbours on the same side so
    // they can be interpolated
    for (size_t i = 0; i < frames_.size(); ++i) {
        Quat& q = frames_[i].q;
        q = q.normalized();
        if (i == 0) continue;
        const Quat& b = frames_[i - 1].q;
        if (q.w * b.w + q.x * b.x + q.y * b.y + q.z * b.z < 0) q = q * -1.0;
    }
}

double RefMotion::event(const std::string& n) const {
    for (const auto& e : events_) if (e.first == n) return e.second;
    throw std::runtime_error("motion " + name_ + " has no event " + n);
}

MotionState RefMotion::at(double t) const {
    const int last = int(frames_.size()) - 1;
    const double s = std::clamp((t - t0_) / dt_, 0.0, double(last));
    const int i = std::min(int(s), last - 1);
    const double u = s - i, u2 = u * u, u3 = u2 * u;
    const MotionFrame &a = frames_[std::max(i - 1, 0)], &b = frames_[i], &c = frames_[i + 1], &d = frames_[std::min(i + 2, last)];
    // Catmull-Rom: cubic Hermite with central-difference slopes (one-sided at the ends)
    const double kb = i > 0 ? 0.5 : 1.0, kc = i + 2 <= last ? 0.5 : 1.0;
    const double h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
    const double d00 = 6 * u2 - 6 * u, d10 = 3 * u2 - 4 * u + 1, d01 = -d00, d11 = 3 * u2 - 2 * u;
    auto val = [&](const auto& A, const auto& B, const auto& C, const auto& D) {
        return B * h00 + (C + A * -1.0) * (kb * h10) + C * h01 + (D + B * -1.0) * (kc * h11);
    };
    auto rate = [&](const auto& A, const auto& B, const auto& C, const auto& D) {
        return (B * d00 + (C + A * -1.0) * (kb * d10) + C * d01 + (D + B * -1.0) * (kc * d11)) * (1.0 / dt_);
    };
    MotionState m;
    m.p = val(a.p, b.p, c.p, d.p);
    m.v = rate(a.p, b.p, c.p, d.p);
    for (int j = 1; j < kNumSeg; ++j) {
        m.a[j] = val(a.a[j], b.a[j], c.a[j], d.a[j]);
        m.ad[j] = rate(a.a[j], b.a[j], c.a[j], d.a[j]);
    }
    const Quat q = val(a.q, b.q, c.q, d.q), qd = rate(a.q, b.q, c.q, d.q);
    const double n = q.norm();
    m.q = q * (1.0 / n);
    // q-dot = 0.5 (0, w) q  =>  (0, w) = 2 q-dot q*  (the part along q only changes the length)
    const Quat conj{m.q.w, -m.q.x, -m.q.y, -m.q.z};
    const Quat w = (qd * (2.0 / n)) * conj;
    m.w = {w.x, w.y, w.z};
    return m;
}

void RefMotion::drive(Simulator& sim, double t, double dt, double rate) const {
    MotionState m = at(t * rate);
    for (int j = 1; j < kNumSeg; ++j) m.ad[j] = m.ad[j] * rate;
    sim.setTime(t - dt);
    sim.motor().setPose(m.a, m.ad, t);
    sim.stepKinematic(dt, m.p, m.v * rate, m.q, m.w * rate);
}

std::vector<double> contactLoads(const Body& body, const RefMotion& m, double t) {
    auto comZ = [&](double tt) {
        const MotionState s = m.at(tt);
        return (s.p + s.q.toMat() * body.aggregate(body.fk(s.a)).com).z;
    };
    const double h = 1.0 / 60, tc = std::clamp(t, m.t0() + h, m.t1() - h);
    const double az = (comZ(tc + h) - 2 * comZ(tc) + comZ(tc - h)) / (h * h);
    const double load = std::max(0.0, body.totalMass() * (az + 9.81));
    const MotionState s = m.at(t);
    const auto f = body.fk(s.a);
    const Mat3 R = s.q.toMat();
    const auto& cps = body.contacts();
    std::vector<double> out(cps.size(), 0.0);
    int n = 0;
    for (size_t j = 0; j < cps.size(); ++j) {
        const Vec3 x = s.p + R * (f.o[cps[j].seg] + f.R[cps[j].seg] * cps[j].local);
        if (x.z < 0.012) { out[j] = 1; ++n; }
    }
    for (double& v : out) v *= n ? std::max(load, 1.0) / n : 0.0;
    return out;
}

// ---------------------------------------------------------------- JSON
namespace {
// Reads the few shapes the clip format uses: objects, arrays, numbers, strings.
struct Reader {
    const char* s;
    const char* end;
    void ws() { while (s < end && std::strchr(" \t\r\n,:", *s)) ++s; }
    bool is(char c) { ws(); return s < end && *s == c; }
    void need(char c) {
        if (!is(c)) throw std::runtime_error(std::string("motion file: expected '") + c + "'");
        ++s;
    }
    std::string str() {
        need('"');
        std::string r;
        while (s < end && *s != '"') { if (*s == '\\') ++s; if (s < end) r += *s++; }
        need('"');
        return r;
    }
    double num() {
        ws();
        char* e = nullptr;
        const double v = std::strtod(s, &e);
        if (e == s) throw std::runtime_error("motion file: expected a number");
        s = e;
        return v;
    }
    void nums(double* v, int n) {
        need('[');
        for (int i = 0; i < n; ++i) v[i] = num();
        need(']');
    }
    void skip() {
        ws();
        if (is('"')) { str(); return; }
        if (is('{') || is('[')) {
            int depth = 0;
            do {
                if (is('"')) { str(); continue; }
                if (s >= end) throw std::runtime_error("motion file: unexpected end");
                if (*s == '{' || *s == '[') ++depth;
                if (*s == '}' || *s == ']') --depth;
                ++s;
            } while (depth > 0);
            return;
        }
        while (s < end && !std::strchr(",}] \t\r\n", *s)) ++s;
    }
};
}  // namespace

RefMotion RefMotion::load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + path);
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    Reader r{text.data(), text.data() + text.size()};
    std::string name = path;
    double dt = 0, t0 = 0;
    std::vector<MotionFrame> fr;
    Events ev;
    r.need('{');
    while (!r.is('}')) {
        const std::string key = r.str();
        if (key == "name") name = r.str();
        else if (key == "dt") dt = r.num();
        else if (key == "events") {
            r.need('{');
            while (!r.is('}')) { const std::string k = r.str(); ev.push_back({k, r.num()}); }
            r.need('}');
        } else if (key == "frames") {
            r.need('[');
            while (!r.is(']')) {
                MotionFrame c;
                double v[4];
                r.need('{');
                while (!r.is('}')) {
                    const std::string k = r.str();
                    if (k == "t") { const double t = r.num(); if (fr.empty()) t0 = t; }
                    else if (k == "p") { r.nums(v, 3); c.p = {v[0], v[1], v[2]}; }
                    else if (k == "q") { r.nums(v, 4); c.q = {v[0], v[1], v[2], v[3]}; }
                    else if (k == "a") {
                        r.need('[');
                        for (int j = 0; j < kNumSeg; ++j) { r.nums(v, 3); c.a[j] = {v[0], v[1], v[2]}; }
                        r.need(']');
                    } else r.skip();
                }
                r.need('}');
                fr.push_back(c);
            }
            r.need(']');
        } else r.skip();
    }
    return RefMotion(name, t0, dt, std::move(fr), std::move(ev));
}

// ---------------------------------------------------------------- built-in
namespace {
#include "round_off_motion.inc"
}

const RefMotion& roundOffMotion() {
    static const RefMotion motion = [] {
        std::vector<MotionFrame> fr;
        for (const auto& r : kRoundOffFrames) {
            MotionFrame c;
            c.p = {r[0], r[1], r[2]};
            c.q = {r[3], r[4], r[5], r[6]};
            for (size_t k = 0; k < std::size(kRoundOffDofs); ++k) c.a[kRoundOffDofs[k][0]][kRoundOffDofs[k][1]] = r[7 + k];
            fr.push_back(c);
        }
        RefMotion::Events ev;
        for (const auto& e : kRoundOffEvents) ev.push_back({e.name, e.t});
        return RefMotion("round_off", kRoundOffT0, kRoundOffDt, std::move(fr), std::move(ev));
    }();
    return motion;
}

}  // namespace tumble
