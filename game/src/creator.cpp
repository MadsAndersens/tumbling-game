// "Your tumbler": the screen where the player chooses how he or she looks and
// tumbles. Left the choices, right the tumbler: standing for the looks (close
// up for hair and skin), in the skill in question for the style. Everything is
// put on and saved at once, there is nothing to confirm.
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include "frontend.hpp"
#include "style.hpp"

using Face = Hud::Face;
using Align = Hud::Align;

namespace {
constexpr Ink kNight{0.085f, 0.065f, 0.19f, 1}, kChalk{0.98f, 0.97f, 1.0f, 1}, kDusk{0.74f, 0.71f, 0.87f, 1}, kSun{1.0f, 0.74f, 0.18f, 1};

// The pass the style is shown in.
constexpr int kWhips = 1, kLayout = 3, kPike = 5, kTuck = 7;
Recording stylePass(double height) {
    using tumble::SkillId;
    LiveRun::whipHeight() = height;
    auto run = LiveRun::freePlay(SkillId::Whip, true);
    run->setAutoSequence({SkillId::Whip, SkillId::BackLayout, SkillId::Whip, SkillId::BackPike, SkillId::Whip, SkillId::BackTuck, SkillId::Whip});
    run->goAtOnce();
    std::vector<KeyEvent> none;
    while (!run->done() && run->time() < 15) run->advance(run->time() + 0.1, none, 1e9);
    Recording r;
    r.tl = run->timeline();
    r.out = run->outcome();
    r.trackEnd = run->trackEnd();
    r.extraRun = run->extraRun();
    return r;
}

template <class T> const char* nameOf(const std::vector<T>& v, int i) { return v[size_t(i)].name; }
const char* nameOf(const std::vector<const char*>& v, int i) { return v[size_t(i)]; }
}  // namespace

// One line of the screen: what it is called, what is chosen, and what Left and Right do.
struct Frontend::Choice {
    std::string label, value, note;
    std::function<void(int)> step;             // -1 or 1
    const tumbler::Colour* swatch = nullptr;
    const float* slider = nullptr;             // -1..1
    float from = -1, to = 1;                   // how far his levels let him
    bool locked = false;                       // the note says which upgrade it takes
    float wish = 0;                            // where he set it: may be further
    bool face = false;                         // looked at from close by
    int first = 0, last = 0;                   // style: the elements of the pass that show it
};

std::vector<Frontend::Choice> Frontend::choices() {
    std::vector<Choice> c;
    Look& l = mine_.look;
    auto turn = [](int& v, int d, size_t n) { v = (v + d + int(n)) % int(n); };
    if (!styleTab_) {
        auto pick = [&](const char* label, int& v, const auto& list, const char* note, bool face = false) {
            Choice q;
            q.label = label; q.value = nameOf(list, v); q.note = note; q.face = face;
            int* p = &v;
            const size_t n = list.size();
            q.step = [turn, p, n](int d) { turn(*p, d, n); };
            c.push_back(std::move(q));
        };
        static const std::vector<const char*> who = {"Man", "Woman"};
        pick("Tumbler", l.body, who, "Both tumble equally well.");
        c.back().step = [this](int) { std::swap(mine_.look, otherLook_); };
        pick("Head and hair", l.head, tumbler::heads(l.body), "", true);
        c.back().step = [this, turn](int d) { turn(mine_.look.head, d, tumbler::heads(mine_.look.body).size()); mine_.look.hair = mine_.look.skin = 0; };   // each head comes with its own colours
        pick("Hair colour", l.hair, tumbler::hairColours(), "", true);
        if (l.hair) c.back().swatch = &tumbler::hairColours()[size_t(l.hair)];
        pick("Skin", l.skin, tumbler::skinTones(), "", true);
        if (l.skin) c.back().swatch = &tumbler::skinTones()[size_t(l.skin)];
        pick("Top", l.top, tumbler::tops(l.body), "");
        pick("Legs", l.legs, tumbler::legs(l.body), "");
        // the man's team kit has its own colours: choosing one changes him into a tank top or plain shorts
        const char* team = l.body == 0 && (l.top == 0 || l.legs == 0) ? "The team kit has fixed colours. Choosing one here changes it." : "";
        auto kit = [&](const char* label, int& v, const auto& list, bool top, bool legs) {
            pick(label, v, list, team);
            c.back().step = [this, turn, p = &v, n = list.size(), top, legs](int d) {
                Look& k = mine_.look;
                turn(*p, d, n);
                if (k.body == 0 && top && k.top == 0) k.top = 1;
                if (k.body == 0 && legs && k.legs == 0) k.legs = 1;
            };
        };
        kit("Pattern", l.pattern, tumbler::patterns(), true, false);
        kit("Colour of the top", l.main, tumbler::kitColours(), true, false);
        c.back().swatch = &tumbler::kitColours()[size_t(l.main)];
        kit("Second colour", l.second, tumbler::kitColours(), true, false);
        c.back().swatch = &tumbler::kitColours()[size_t(l.second)];
        kit("Colour of the legs", l.third, tumbler::kitColours(), false, true);
        c.back().swatch = &tumbler::kitColours()[size_t(l.third)];
        pick("Feet", l.socks, tumbler::socks(), "");
        pick("Wrists", l.wrists, tumbler::wrists(), "");
        return c;
    }
    Style& s = mine_.style;
    const bool own = !data_.career.guest;
    const Style can = styleFor(own);
    {
        Choice q;
        int at = -1;
        const auto& ps = tumbler::presets();
        for (size_t i = 0; i < ps.size(); ++i) if (ps[i].style == s) at = int(i);
        q.label = "Style";
        const bool all = styleFor(own) == s;
        q.value = std::string(at < 0 ? "Your own" : ps[size_t(at)].name) + (all ? "" : ", in part");
        q.locked = !all;
        q.note = !all ? "Some of it is beyond his levels. He does it as far as he can, and more with each upgrade." : at < 0 ? "Left and Right start from a ready-made style." : ps[size_t(at)].about;
        q.first = kWhips; q.last = kTuck;
        q.step = [this, at](int d) {
            const int n = int(tumbler::presets().size());
            mine_.style = tumbler::presets()[size_t(((at < 0 ? (d > 0 ? -1 : 0) : at) + d + n) % n)].style;
        };
        c.push_back(std::move(q));
    }
    auto slide = [&](const char* label, float Style::*part, const char* low, const char* high, int first, int last, const char* note) {
        Choice q;
        const float v = can.*part;
        q.label = label; q.value = tumbler::words(low, high, v); q.note = note; q.slider = &(s.*part); q.first = first; q.last = last;
        q.wish = s.*part;
        if (own) {
            q.from = -career::reach(data_.career, part, -1);
            q.to = career::reach(data_.career, part, 1);
            std::string need;
            for (int end : {-1, 1}) {
                const std::string n = career::reachNeeds(data_.career, part, end);
                if (n.empty()) continue;
                need += std::string(" Next for ") + (end < 0 ? low : high) + ": " + n + ".";
            }
            if (!need.empty()) { q.note = "Locked past the thick line." + need; q.locked = true; }
        }
        // from where he is, not from a wish he can't do yet; a locked end stays where it is
        q.step = [p = &(s.*part), v, from = q.from, to = q.to](int d) {
            const float n = std::round(v * 4 + float(d)) / 4;
            if (n >= from && n <= to) *p = n;
        };
        c.push_back(std::move(q));
    };
    slide("Whips, height", &Style::whipHeight, "low", "high", kWhips, kWhips + 1, "High whips take longer. The last salto gets the same height either way.");
    slide("Whips, back", &Style::whipArch, "flat", "arched", kWhips, kWhips + 1, "");
    slide("Layouts, back", &Style::layoutArch, "hollow", "arched", kLayout, kLayout, "");
    slide("Layouts, arms", &Style::arms, "wide", "close", kLayout, kLayout, "");
    slide("Pikes", &Style::pike, "open", "tight", kPike, kPike, "");
    slide("Tucks", &Style::tuck, "open", "tight", kTuck, kTuck, "");
    slide("Tucks, knees", &Style::knees, "apart", "together", kTuck, kTuck, "");
    return c;
}

void Frontend::openTumbler() {
    mine_ = tumbler::load();
    otherLook_ = tumbler::standard(1 - mine_.look.body);
    styleTab_ = false;
    turned_ = 0;
    near_ = 0;
    dress(!data_.career.guest);
    showChoice();
}

// The picture that belongs to the chosen line.
void Frontend::showChoice() {
    if (styleTab_) {
        if (stylePass_.tl.s.empty() && !styleSoon_.valid()) flyStyle();
    } else host_.stand();
}

void Frontend::flyStyle() {
    const Style s = styleFor(!data_.career.guest);
    styleFlown_ = s.whipHeight;
    styleSoon_ = std::async(std::launch::async, stylePass, style::whipHeight(s));
}

void Frontend::changeTumbler(int by) {
    auto c = choices();
    c[size_t(sel_)].step(by);
    tumbler::repair(mine_.look);
    dress(!data_.career.guest);
    tumbler::store(mine_);
}

void Frontend::updateTumbler(double dt) {
    if (styleSoon_.valid() && styleSoon_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        stylePass_ = styleSoon_.get();
        if (styleTab_ && screen_ == Screen::Tumbler) host_.track(stylePass_.trackEnd, stylePass_.extraRun, false);
    }
    if (styleTab_ && !styleSoon_.valid() && styleFlown_ != styleFor(!data_.career.guest).whipHeight) flyStyle();
    const auto c = choices();
    const double k = 1 - std::exp(-dt * 6);
    near_ += ((!styleTab_ && c[size_t(sel_)].face ? 1.0 : 0.0) - near_) * k;
    around_ += (turned_ * 1.5708 - around_) * k;
}

Sample Frontend::stepTumbler(double dt) {
    const auto c = choices();
    const Choice& q = c[size_t(std::min(sel_, int(c.size()) - 1))];
    const auto& e = stylePass_.out.elements;
    double a = stylePass_.tl.t0(), b = stylePass_.tl.t1();
    if (int(e.size()) > q.last) {
        a = e[size_t(q.first)].tTakeoff - 0.25;
        b = e[size_t(q.last)].tTakeoff + e[size_t(q.last)].flight + 0.20;
    }
    styleT_ += dt * 0.5;                       // half speed: a whip is over in 0.4 s
    if (styleT_ < a || styleT_ > b) styleT_ = a;
    return stylePass_.tl.at(styleT_);
}

Camera Frontend::cameraTumbler(const Sample& s) const {
    Camera c;
    const float x = float(s.com.x), z = float(s.com.z);
    if (previewing()) {
        c.eye = {x + 0.5f, 5.2f, std::max(0.7f, z + 0.15f)};
        c.at = {x, 0, std::max(1.0f, z)};
        c.fovy = 0.60f;
        return c;
    }
    // he looks along the track (+x)
    const float n = float(near_), az = 0.62f + float(around_) + 0.30f * float(std::sin(clock_ * 0.5)), d = 4.1f - 2.65f * n;
    c.at = {x + 0.02f * n, 0, 0.93f + 0.60f * n};
    c.eye = {c.at.x + d * std::cos(az), d * std::sin(az), 1.25f + 0.35f * n};
    c.fovy = 0.56f - 0.10f * n;
    return c;
}

bool Frontend::keyTumbler(int k) {
    const int n = int(choices().size());
    auto tab = [&] { styleTab_ = !styleTab_; sel_ = 0; styleT_ = -99; showChoice(); if (styleTab_ && !stylePass_.tl.s.empty()) host_.track(stylePass_.trackEnd, stylePass_.extraRun, false); };
    if (k == GLFW_KEY_ESCAPE) back();
    else if (k == GLFW_KEY_TAB) tab();
    else if (k == GLFW_KEY_DOWN) sel_ = (sel_ + 1) % n;
    else if (k == GLFW_KEY_UP) sel_ = (sel_ + n - 1) % n;
    else if (k == GLFW_KEY_LEFT) changeTumbler(-1);
    else if (k == GLFW_KEY_RIGHT || k == GLFW_KEY_ENTER || k == GLFW_KEY_KP_ENTER || k == GLFW_KEY_SPACE) changeTumbler(1);
    else if (k == GLFW_KEY_C && !styleTab_) ++turned_;
    else if (k == GLFW_KEY_BACKSPACE || k == GLFW_KEY_DELETE) {   // as he came
        if (styleTab_) mine_.style = Style{};
        else mine_.look = tumbler::standard(mine_.look.body);
        dress(!data_.career.guest);
        tumbler::store(mine_);
    }
    return true;
}

// rects_: first the lines, then the two tabs
void Frontend::hoverTumbler() {
    const int n = int(choices().size());
    for (int i = 0; i < n && i < int(rects_.size()); ++i)
        if (inside(rects_[size_t(i)])) sel_ = i;
}
void Frontend::clickTumbler() {
    const auto c = choices();
    const size_t n = c.size();
    for (size_t i = 0; i < 2 && n + i < rects_.size(); ++i)
        if (inside(rects_[n + i]) && styleTab_ != (i == 1)) { keyTumbler(GLFW_KEY_TAB); return; }
    for (size_t i = 0; i < n && i < rects_.size(); ++i) {
        const Rect& r = rects_[i];
        if (!inside(r)) continue;
        sel_ = int(i);
        const float value = r.x + r.w * 0.45f;                 // the left part is the name
        if (mx_ < value) return;
        changeTumbler(mx_ < value + r.w * 0.55f * 0.5f ? -1 : 1);
        return;
    }
}

void Frontend::drawTumbler(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, w = 860 * u;
    h.shade(0, 0, h.width() * 0.68f, float(h.height()), kNight.alpha(0.94f), kNight.alpha(0.0f));
    h.type(x, 150 * u, "Your tumbler", 104 * u, Face::Display, kChalk);
    const auto c = choices();
    rects_.clear();
    const float top = 262 * u, step = std::min(58.f * u, (h.height() - 130 * u - top - 60 * u) / float(c.size()));
    for (size_t i = 0; i < c.size(); ++i) {
        const Choice& q = c[i];
        const bool on = int(i) == sel_;
        const Rect r{x - 16 * u, top + float(i) * step, w, step - 6 * u};
        rects_.push_back(r);
        if (on) h.box(r.x, r.y, r.w, r.h, 5 * u, kChalk);
        const Ink ink = on ? kNight : kChalk.alpha(0.9f);
        const float base = r.y + r.h * 0.70f, vx = r.x + r.w * 0.45f, vw = r.w * 0.55f;
        h.type(x, base, q.label, 31 * u, Face::Body, ink);
        if (on) {
            const float my = r.y + r.h / 2, s = 10 * u;
            h.triangle(vx + 14 * u, my, vx + 14 * u + s, my - s, vx + 14 * u + s, my + s, kNight);
            h.triangle(vx + vw - 14 * u, my, vx + vw - 14 * u - s, my - s, vx + vw - 14 * u - s, my + s, kNight);
        }
        float tx = vx + 44 * u;
        if (q.slider) {
            const float bw = 170 * u, by = r.y + r.h / 2;
            auto along = [&](float v) { return tx + bw * (v + 1) / 2; };
            h.line(tx, by, tx + bw, by, 2 * u, ink.alpha(on ? 0.30f : 0.25f));   // thin: still locked
            if (q.to > q.from) h.line(along(q.from), by, along(q.to), by, 7 * u, ink.alpha(on ? 0.45f : 0.55f));
            h.line(tx + bw / 2, by - 7 * u, tx + bw / 2, by + 7 * u, 3 * u, ink.alpha(0.5f));
            const float at = along(std::clamp(q.wish, q.from, q.to));
            if (q.wish < q.from || q.wish > q.to) h.frame(along(q.wish) - 8 * u, by - 12 * u, 16 * u, 24 * u, 5 * u, 2 * u, ink.alpha(0.6f));   // where he wants to get to
            h.box(at - 8 * u, by - 12 * u, 16 * u, 24 * u, 5 * u, on ? kNight : kSun);
            tx += bw + 22 * u;
        } else if (q.swatch) {
            const auto& s = *q.swatch;
            h.box(tx, r.y + r.h * 0.22f, 40 * u, r.h * 0.56f, 5 * u, Ink{s.r, s.g, s.b, 1});
            h.frame(tx, r.y + r.h * 0.22f, 40 * u, r.h * 0.56f, 5 * u, 1.5f * u, ink.alpha(0.5f));
            tx += 54 * u;
        }
        h.type(tx, base, q.value, (q.slider ? 27 : 31) * u, Face::Body, ink);
    }
    // tabs
    float tx = x;
    const char* tabs[2] = {"Looks", "Style"};
    for (int i = 0; i < 2; ++i) {
        const bool on = styleTab_ == (i == 1);
        const float tw = h.width(tabs[i], 46 * u, Face::Display);
        h.type(tx, 220 * u, tabs[i], 46 * u, Face::Display, on ? kSun : kDusk);
        if (on) h.line(tx, 236 * u, tx + tw, 236 * u, 4 * u, kSun);
        rects_.push_back({tx - 10 * u, 180 * u, tw + 20 * u, 62 * u});
        tx += tw + 44 * u;
    }
    const std::string note = styleTab_ && !previewing() ? "Warming up ..." : !c[size_t(sel_)].note.empty() ? c[size_t(sel_)].note : styleTab_ ? "Style is how it looks. Timing and difficulty stay the same." : "";
    if (!note.empty()) h.type(x, h.height() - 104 * u, note, 27 * u, Face::Body, c[size_t(sel_)].locked && previewing() ? kSun : kDusk);
    if (styleTab_) hints(h, {{"Up", ""}, {"Down", "Choose"}, {"Left", ""}, {"Right", "Change"}, {"Tab", "Looks"}, {"Backspace", "Start again"}, {"Esc", "Done"}});
    else hints(h, {{"Up", ""}, {"Down", "Choose"}, {"Left", ""}, {"Right", "Change"}, {"C", "Turn"}, {"Tab", "Style"}, {"Backspace", "Start again"}, {"Esc", "Done"}});
}
