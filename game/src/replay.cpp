#include "replay.hpp"
#include <algorithm>
#include <cmath>

using gfx::V3;

const char* ReplayShow::viewName(int v) {
    static const char* n[] = {"From the side", "From ahead", "Low by the track", "From behind", "From the mat", "Around him"};
    return v < 0 || v >= kViews ? "Automatic" : n[v];
}

void ReplayShow::start(const Recording* r, bool loop) {
    rec_ = r;
    loop_ = loop;
    shots_.clear();
    shot_ = 0;
    own_ = 0;
    view_ = shownView_ = -1;
    paused_ = over_ = false;
    const Timeline& tl = r->tl;
    end_ = tl.t1() + 0.8;
    // the saltos: slow, and the hardest of them once more at the end
    struct Big { double a, b, weight; };
    std::vector<Big> big;
    const auto& el = r->out.elements;
    for (size_t i = 0; i < el.size(); ++i)
        if (el[i].kind == 3 && el[i].tTakeoff > 0)
            big.push_back({el[i].tTakeoff - 0.10, el[i].tTakeoff + std::max(0.5, el[i].flight) + 0.12, el[i].somersault + 0.6 * std::fabs(el[i].twist)});
    double t = std::max(tl.t0(), -2.4);
    auto add = [&](double to, double speed, int view) { if (to > t + 0.02) { shots_.push_back({t, to, speed, view}); t = to; } };
    add(-0.75, 1.0, Ahead);
    add(0.35, 1.0, Low);
    for (size_t i = 0; i < big.size(); ++i) {
        add(big[i].a, 1.0, Side);
        const bool last = i + 1 == big.size();
        add(big[i].b, 0.45, last ? Around : Low);
    }
    add(std::max(t, end_ - 0.9), 1.0, Side);
    add(end_, 1.0, Mat);
    repeat_ = shots_.size();
    if (!loop && !big.empty()) {
        const Big* b = &big[0];
        for (const auto& q : big) if (q.weight >= b->weight) b = &q;
        shots_.push_back({b->a, b->b + 0.1, 0.22, b == &big.back() ? Side : Ahead});
    }
    t_ = shots_.front().t0;
}

double ReplayShow::speed() const { return own_ > 0 ? own_ : shots_[shot_].speed; }

void ReplayShow::faster(int d) {
    static const double steps[] = {0.1, 0.25, 0.5, 1.0, 2.0};
    int at = 0;
    for (int i = 0; i < 5; ++i) if (std::fabs(steps[i] - speed()) < std::fabs(steps[at] - speed())) at = i;
    own_ = steps[std::clamp(at + d, 0, 4)];
}

void ReplayShow::nextView() { view_ = view_ + 1 >= kViews ? -1 : view_ + 1; }

void ReplayShow::wind(double s) {
    t_ = std::clamp(t_ + s, from(), end_ - 1e-3);
    shot_ = 0;
    while (shot_ + 1 < repeat_ && t_ >= shots_[shot_].t1) ++shot_;
    over_ = false;
    shownView_ = -1;
}

Sample ReplayShow::step(double dt) {
    if (!paused_ && !over_) {
        t_ += dt * speed();
        if (t_ >= shots_[shot_].t1) {
            if (shot_ + 1 < shots_.size()) {
                ++shot_;
                if (shot_ >= repeat_) t_ = shots_[shot_].t0;
            } else if (loop_) {
                shot_ = 0;
                t_ = shots_[0].t0;
                shownView_ = -1;
            } else over_ = true;
        }
    }
    const Timeline& tl = rec_->tl;
    const Sample s = tl.at(t_);
    return t_ > tl.t1() && !rec_->out.crashed ? secondaryMotion(s, t_ - tl.t1(), 1.0, true) : s;
}

Camera ReplayShow::camera(const Sample& s, double dt) {
    const int v = view_ >= 0 ? view_ : shots_[shot_].view;
    const V3 com{float(s.com.x), float(s.com.y), float(s.com.z)};
    // coming down it aims at where he is about to be, as the follow lags: his feet stay in the picture as he lands
    const Timeline& tl = rec_->tl;
    const float zSoon = t_ + 0.16 < tl.t1() ? std::min(com.z, float(tl.at(t_ + 0.16).com.z)) : com.z;
    const V3 want{com.x + 0.12f * float(s.vcom.x), com.y * 0.5f, 0.55f + 0.5f * zSoon + 0.35f * std::max(0.f, zSoon - 1.2f)};
    if (v != shownView_) { focus_ = want; shownView_ = v; around_ = 0; }
    const float pace = float(dt) * (paused_ ? 0.f : 1.f);
    const float sp = float(std::max(0.35, speed()));
    focus_.x += (want.x - focus_.x) * (1 - std::exp(-pace * 9 * sp));
    focus_.y += (want.y - focus_.y) * (1 - std::exp(-pace * 5 * sp));
    focus_.z += (want.z - focus_.z) * (1 - std::exp(-pace * 5 * sp));
    around_ += pace * speed();
    const float high = std::max(0.f, com.z - 1.2f);
    Camera c;
    c.at = focus_;
    // the background goes softer the slower he is shown, and behind the long lens at the mat
    c.dof = v == Mat ? 3.5f : speed() < 0.7 ? 2.2f : 1.4f;
    switch (v) {
        case Side: c.eye = {focus_.x - 0.4f, 6.2f, 1.5f}; c.fovy = 0.46f + 0.06f * high; break;
        case Ahead: c.eye = {focus_.x + 5.4f, 3.4f, 1.6f}; c.fovy = 0.52f + 0.08f * high; break;
        case Low: c.eye = {focus_.x + 2.4f, 5.0f, 0.55f}; c.at.z -= 0.12f; c.fovy = 0.60f + 0.10f * high; break;
        case Behind: c.eye = {focus_.x - 6.5f, 1.6f, 2.0f}; c.fovy = 0.52f + 0.06f * high; break;
        case Mat: {
            const float e = float(rec_->trackEnd);
            c.eye = {e + 10.0f, 2.6f, 1.9f};
            c.at = {focus_.x, 0, 0.35f + 0.6f * focus_.z};
            c.fovy = std::clamp(3.4f / std::max(1.f, c.eye.x - focus_.x), 0.11f, 0.6f);
            break;
        }
        default: {   // a slow walk around him while he is in the air
            const double a = 1.75 - 0.75 * std::clamp(around_ / 1.3, 0.0, 1.0);   // from the side a little behind to three-quarter ahead
            c.eye = {focus_.x + 5.8f * float(std::cos(a)), 5.8f * float(std::sin(a)), 1.1f};
            c.fovy = 0.50f + 0.07f * high;
        }
    }
    return c;
}
