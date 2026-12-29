// Freestyle: the list of setups, and the screen where the player puts one together.
// The equipment stands in the hall as it is chosen; below it the whole setup from the
// side. Part of Frontend. What a setup is: ../../code/include/tumble/setup.hpp.
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include "frontend.hpp"
#include "env.hpp"

using tumble::Piece;
using tumble::PieceKind;
using tumble::PieceSpec;
using tumble::Setup;
using Face = Hud::Face;
using Align = Hud::Align;

namespace {
constexpr Ink kNight{0.085f, 0.065f, 0.19f, 1}, kChalk{0.98f, 0.97f, 1.0f, 1}, kDusk{0.74f, 0.71f, 0.87f, 1}, kSun{1.0f, 0.74f, 0.18f, 1}, kRed{1.0f, 0.45f, 0.40f, 1};
constexpr int kMostOwn = 8, kMostPieces = 12;

std::string metres(double v) {   // 12 m, 0.9 m, 1.25 m
    std::string s = score::fixed(v, 2);
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s + " m";
}

const char* about(PieceKind k) {
    switch (k) {
        case PieceKind::Run: return "Where he picks up speed. About 25 m to a trampoline.";
        case PieceKind::Track: return "The sprung track of the competitions: fast and firm.";
        case PieceKind::AirTrack: return "Softer than the sprung track. Pile them up for a plateau.";
        case PieceKind::MiniTramp: return "One bounce off a tilted bed: up onto a plateau, or a big salto onto the mat.";
        case PieceKind::DoubleMini: return "A sloping bed and a flat one.";
        case PieceKind::Mat: return "Every setup ends on one.";
        case PieceKind::Count: break;
    }
    return "";
}

std::string inWords(const Setup& s) {
    std::string t;
    for (size_t i = 1; i < s.pieces.size(); ++i) {
        const Piece& p = s.pieces[i];
        std::string w = tumble::pieceSpec(p.kind).name;
        if (p.height > tumble::kTrackTop + 0.01 && tumble::pieceSpec(p.kind).stepHeight > 0) w += " " + metres(p.height) + " up";
        if (i > 1) w[0] = char(std::tolower((unsigned char)w[0]));
        t += (i > 1 ? ", " : "") + w;
    }
    return t + ".";
}
}  // namespace

const Setup* Frontend::setup() const {
    if (screen_ == Screen::Setups || screen_ == Screen::Builder) return &setup_;
    const bool passing = screen_ == Screen::None || screen_ == Screen::Pause || screen_ == Screen::Result || screen_ == Screen::Replay;
    return passing && mode_ == Mode::Freestyle && replayFrom_ != Screen::Best ? &setup_ : nullptr;
}

// ---------------------------------------------------------------- the list
// rects_ and items_: the ready-made ones, his own, then "Build your own" and "Surprise me".
void Frontend::openSetups() {
    own_ = save::loadSetups(kMostOwn);
    auto add = [&](const std::string& l, const std::string& n, std::function<void()> f) { items_.push_back({l, n, std::move(f)}); };
    const auto& ready_ones = tumble::readySetups();
    for (const auto* list : {&ready_ones, static_cast<const std::vector<Setup>*>(&own_)})
        for (const Setup& s : *list) {
            const std::string why = tumble::setupProblem(s);
            add(s.name, why.empty() ? inWords(s) : why + ". E to change it.", [this, why] { if (why.empty()) ready(Mode::Freestyle); });
            items_.back().locked = !why.empty();
        }
    if (int(own_.size()) < kMostOwn)
        add("Build your own", "Choose the pieces yourself, one behind the other.", [this] { editSetup(true); });
    add("Surprise me", "A new setup every time.", [this] { setup_ = tumble::randomSetup(seed_++); host_.stand(); });
    sel_ = std::clamp(setupAt_, 0, int(items_.size()) - 1);
    lookAtSetup();
}

// The chosen one stands in the hall.
void Frontend::lookAtSetup() {
    setupAt_ = sel_;
    const int ready_ones = int(tumble::readySetups().size());
    if (sel_ < ready_ones) setup_ = tumble::readySetups()[size_t(sel_)];
    else if (sel_ < ready_ones + int(own_.size())) setup_ = own_[size_t(sel_ - ready_ones)];
    else if (setup_.pieces.empty()) setup_ = tumble::readySetups().front();
    host_.stand();
}

// Opens the builder on his own setup, or on a copy of the one on show.
void Frontend::editSetup(bool copy) {
    const int own = sel_ - int(tumble::readySetups().size());
    if (!copy && own >= 0 && own < int(own_.size())) ownAt_ = own;
    else {
        if (int(own_.size()) >= kMostOwn) return;
        int n = 1;
        const auto taken = [&](const std::string& name) { return std::any_of(own_.begin(), own_.end(), [&](const Setup& s) { return s.name == name; }); };
        while (taken("My setup " + std::to_string(n))) ++n;
        setup_.name = "My setup " + std::to_string(n);
        ownAt_ = int(own_.size());
        own_.push_back(setup_);
        save::storeSetups(own_);
    }
    pieceAt_ = std::min(1, int(setup_.pieces.size()) - 1);
    open(Screen::Builder);
}

bool Frontend::keySetups(int k) {
    const int n = int(items_.size()), own = sel_ - int(tumble::readySetups().size());
    const bool mine = own >= 0 && own < int(own_.size());
    if (k == GLFW_KEY_ESCAPE) back();
    else if (k == GLFW_KEY_DOWN || k == GLFW_KEY_UP) { sel_ = (sel_ + (k == GLFW_KEY_DOWN ? 1 : n - 1)) % n; lookAtSetup(); }
    else if (k == GLFW_KEY_ENTER || k == GLFW_KEY_KP_ENTER || k == GLFW_KEY_SPACE) { setupAt_ = sel_; const auto go = items_[size_t(sel_)].go; go(); }
    else if (k == GLFW_KEY_E) editSetup(!mine);
    else if (k == GLFW_KEY_T && tumble::setupProblem(setup_).empty()) { setupAt_ = sel_; ready(Mode::Freestyle); }   // (the surprise)
    else if ((k == GLFW_KEY_BACKSPACE || k == GLFW_KEY_DELETE) && mine) {
        if (sure_ != sel_) { sure_ = sel_; return true; }   // asks once
        own_.erase(own_.begin() + own);
        save::storeSetups(own_);
        open(Screen::Setups);
    }
    if (k != GLFW_KEY_BACKSPACE && k != GLFW_KEY_DELETE) sure_ = -1;
    return true;
}

// ---------------------------------------------------------------- the builder
enum : int { kPiece, kWhat, kLength, kHeight, kAdd, kRemove, kRandom, kTry, kLines };

void Frontend::changePiece(int line, int by) {
    auto& ps = setup_.pieces;
    const int n = int(ps.size());
    Piece& p = ps[size_t(pieceAt_)];
    const PieceSpec& spec = tumble::pieceSpec(p.kind);
    const auto usualRun = [&] { return tumble::runFor(ps[ps.size() > 1 ? 1 : 0].kind); };
    const double runBefore = usualRun();
    switch (line) {
        case kPiece: pieceAt_ = std::clamp(pieceAt_ + by, 0, n - 1); return;
        case kWhat: {   // run-up and mat have their places at the ends
            if (pieceAt_ == 0 || pieceAt_ == n - 1) return;
            static const PieceKind kinds[] = {PieceKind::Track, PieceKind::AirTrack, PieceKind::MiniTramp, PieceKind::DoubleMini};
            int at = 0;
            while (at < 3 && kinds[at] != p.kind) ++at;
            p = tumble::makePiece(kinds[(at + by + 4) % 4]);
            break;
        }
        case kLength: p.length = std::clamp(p.length + by * spec.stepLength, spec.minLength, spec.maxLength); break;
        case kHeight: p.height = std::clamp(p.height + by * spec.stepHeight, spec.minHeight, spec.maxHeight); break;
        case kAdd:
            if (n >= kMostPieces) return;
            pieceAt_ = std::min(pieceAt_ + 1, n - 1);   // (never behind the mat)
            ps.insert(ps.begin() + pieceAt_, tumble::makePiece(PieceKind::AirTrack));
            sel_ = kWhat;
            break;
        case kRemove:
            if (pieceAt_ == 0 || pieceAt_ == n - 1) return;
            ps.erase(ps.begin() + pieceAt_);
            pieceAt_ = std::min(pieceAt_, int(ps.size()) - 1);
            break;
        case kRandom: {
            const std::string name = setup_.name;
            setup_ = tumble::randomSetup(seed_++);
            setup_.name = name;
            pieceAt_ = 1;
            break;
        }
        case kTry: if (tumble::setupProblem(setup_).empty()) { setupAt_ = int(tumble::readySetups().size()) + ownAt_; ready(Mode::Freestyle); } return;
        default: return;
    }
    if (const double run = usualRun(); run != runBefore) ps[0].length = run;   // (a trampoline now comes first, or no longer)
    own_[size_t(ownAt_)] = setup_;
    save::storeSetups(own_);
    host_.stand();
}

bool Frontend::keyBuilder(int k) {
    const bool enter = k == GLFW_KEY_ENTER || k == GLFW_KEY_KP_ENTER;
    if (k == GLFW_KEY_ESCAPE) { setupAt_ = int(tumble::readySetups().size()) + ownAt_; open(Screen::Setups); }
    else if (k == GLFW_KEY_DOWN) sel_ = (sel_ + 1) % kLines;
    else if (k == GLFW_KEY_UP) sel_ = (sel_ + kLines - 1) % kLines;
    else if (k == GLFW_KEY_TAB) pieceAt_ = (pieceAt_ + 1) % int(setup_.pieces.size());
    else if (k == GLFW_KEY_BACKSPACE || k == GLFW_KEY_DELETE) changePiece(kRemove, 1);
    else if (k == GLFW_KEY_SPACE) changePiece(kTry, 1);
    else if (sel_ < kAdd && (k == GLFW_KEY_LEFT || k == GLFW_KEY_RIGHT || enter)) changePiece(sel_, k == GLFW_KEY_LEFT ? -1 : 1);
    else if (enter) changePiece(sel_, 1);
    return true;
}

// rects_: the lines, then the pieces in the side view
void Frontend::clickBuilder() {
    for (size_t i = 0; i < rects_.size(); ++i) {
        const Rect& r = rects_[i];
        if (!inside(r)) continue;
        if (i >= size_t(kLines)) { pieceAt_ = std::min(int(i) - kLines, int(setup_.pieces.size()) - 1); return; }
        sel_ = int(i);
        const float value = r.x + r.w * 0.40f;
        if (sel_ >= kAdd) changePiece(sel_, 1);
        else if (mx_ >= value) changePiece(sel_, mx_ < value + r.w * 0.30f ? -1 : 1);
        return;
    }
}

Camera Frontend::cameraSetup() {
    const float x0 = float(host_.setupStart()), len = float(setup_.length());
    Camera c;
    gfx::V3 at, eye;
    if (screen_ == Screen::Builder) {   // the piece he is changing, with its neighbours
        const Piece& p = setup_.pieces[size_t(std::min(pieceAt_, int(setup_.pieces.size()) - 1))];
        const float mid = x0 + float(setup_.start(pieceAt_) + p.length / 2), far_ = 5.5f + 0.42f * float(p.length);
        at = {mid, 0, 0.25f};
        // (from the run-up's side when the next one would stand in front of it)
        const bool hidden = pieceAt_ + 1 < int(setup_.pieces.size()) && setup_.pieces[size_t(pieceAt_ + 1)].height > 0.31;
        eye = {mid + (hidden ? -0.5f : 0.62f) * far_, 0.80f * std::min(far_, 9.f), 1.2f + 0.30f * far_};
    } else {                            // all of it, from beside the mat back up the track
        at = {x0 + len - 9.f, 0, 0.f};
        eye = {x0 + std::min(len + 6.f, kLongestBack + 14.f), 7.4f, 5.4f};   // (the hall ends behind the longest)
    }
    // (kept in the hall's own place, which moves with the setup's length: he would glide through its walls)
    const gfx::V3 hall{x0 + std::min(len - kHallMatEnd, kLongestBack), 0, 0};
    at = at - hall; eye = eye - hall;
    const float k = setupCam_ ? 1 - std::exp(-float(std::min(0.1, clock_ - setupSeen_)) * 6) : 1.f;
    setupAtNow_ += (at - setupAtNow_) * k;
    setupEye_ += (eye - setupEye_) * k;
    setupCam_ = true;
    setupSeen_ = clock_;
    c.at = setupAtNow_ + hall;
    c.eye = setupEye_ + hall;
    c.fovy = 0.62f;
    c.dof = 0;
    return c;
}

// The whole setup from the side, heights three times as large as lengths.
void Frontend::drawSide(Hud& h, float x, float y, float w, float ht, bool pick) {
    const float u = h.height() / 1080.f, m = w / float(std::max(30.0, setup_.length())), up = std::min(3 * m, (ht - 50 * u) / 1.4f);
    const float floor = y + ht - 34 * u;
    h.line(x, floor, x + w, floor, 2 * u, kDusk.alpha(0.5f));
    for (int i = 0; i < int(setup_.pieces.size()); ++i) {
        const Piece& p = setup_.pieces[size_t(i)];
        const bool on = pick && i == pieceAt_;
        const float a = x + float(setup_.start(i)) * m, b = a + float(p.length) * m;
        const bool springs = p.kind == PieceKind::MiniTramp || p.kind == PieceKind::DoubleMini;
        const Ink c = p.kind == PieceKind::Mat ? Ink{0.86f, 0.24f, 0.18f, 1} : p.kind == PieceKind::Track ? Ink{0.88f, 0.42f, 0.20f, 1} : p.kind == PieceKind::Run ? kDusk.alpha(0.45f) : springs ? Ink{0.45f, 0.75f, 1.f, 1} : Ink{0.62f, 0.62f, 0.70f, 1};
        if (springs) {
            const float bend = p.kind == PieceKind::DoubleMini ? a + (b - a) * float(tumble::kDoubleSlope) : b;
            const float lo = floor - float(setup_.topAt(setup_.start(i))) * up, hi = floor - float(p.height) * up;
            h.line(a + 2 * u, lo, bend - 1 * u, hi, 6 * u, c);
            if (bend < b - 1) h.line(bend, hi, b - 2 * u, hi, 6 * u, c);
            h.line(a + 3 * u, lo, a + 3 * u, floor, 3 * u, c.alpha(0.7f));
            h.line(b - 3 * u, hi, b - 3 * u, floor, 3 * u, c.alpha(0.7f));
        } else if (i > 0 || !setup_.runOnFloor()) {
            const int layers = p.kind == PieceKind::Run ? 1 : std::max(1, int(p.height / 0.3 + 0.5));
            const float t = float(p.height) * up * (p.kind == PieceKind::Run ? 0.35f : 1.f) / float(layers);
            for (int k = 0; k < layers; ++k) h.box(a + 1.5f * u, floor - t * float(k + 1) + 1.5f * u, b - a - 3 * u, t - 2 * u, 4 * u, c);
        }
        if (on) {
            h.frame(a - 3 * u, floor - 1.35f * up - 4 * u, b - a + 6 * u, 1.35f * up + 10 * u, 6 * u, 3 * u, kSun);
            h.type(std::clamp((a + b) / 2, x + 60 * u, x + w - 60 * u), floor + 30 * u, tumble::pieceSpec(p.kind).name, 24 * u, Face::Narrow, kSun, Align::Center);
        }
        if (pick) rects_.push_back({a, y, b - a, ht});
    }
    if (!pick) h.type(x + w, floor + 30 * u, metres(setup_.length()), 24 * u, Face::Narrow, kDusk, Align::Right);
}

void Frontend::drawSetups(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, W = float(h.width()), H = float(h.height());
    h.shade(0, 0, W * 0.55f, H, kNight.alpha(0.93f), kNight.alpha(0.0f));
    h.type(x, 150 * u, "Freestyle", 110 * u, Face::Display, kChalk);
    const float room = H - 420 * u - 200 * u, each = std::min(56 * u, room / float(items_.size()));
    list(h, x, 200 * u, each / 1.22f, each * 0.08f, 620 * u);
    h.shade(0, H - 330 * u, W, 330 * u, kNight.alpha(0.95f), kNight.alpha(0.80f));
    drawSide(h, x, H - 290 * u, W - 2 * x, 130 * u, false);
    const bool ask = sure_ == sel_;
    const std::string say = ask ? "Backspace again throws it away." : sel_ + 1 == int(items_.size()) ? inWords(setup_) : items_[size_t(sel_)].note;
    h.type(x, H - 104 * u, say, 28 * u, Face::Body, ask ? kRed : kChalk);
    const int own = sel_ - int(tumble::readySetups().size());
    if (sel_ + 1 == int(items_.size())) hints(h, {{"Enter", "Another one"}, {"T", "Tumble on it"}, {"E", "Keep and change it"}, {"Esc", "Back"}});
    else if (own >= 0 && own < int(own_.size())) hints(h, {{"Enter", "Tumble on it"}, {"E", "Change it"}, {"Backspace", "Throw it away"}, {"Esc", "Back"}});
    else if (own >= 0) hints(h, {{"Enter", "Start"}, {"Esc", "Back"}});
    else hints(h, {{"Enter", "Tumble on it"}, {"E", "Change a copy"}, {"Esc", "Back"}});
}

void Frontend::drawBuilder(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, W = float(h.width()), H = float(h.height()), w = 700 * u;
    h.shade(0, 0, W * 0.30f, H, kNight.alpha(0.90f), kNight.alpha(0.78f));
    h.shade(W * 0.30f, 0, W * 0.26f, H, kNight.alpha(0.78f), kNight.alpha(0.0f));
    h.type(x, 150 * u, setup_.name, 104 * u, Face::Display, kChalk);
    const Piece& p = setup_.pieces[size_t(pieceAt_)];
    const PieceSpec& spec = tumble::pieceSpec(p.kind);
    const int n = int(setup_.pieces.size());
    const bool end = pieceAt_ == 0 || pieceAt_ == n - 1;
    const std::string why = tumble::setupProblem(setup_);
    const struct { const char* label; std::string value; bool can; } lines[kLines] = {
        {"Piece", std::to_string(pieceAt_ + 1) + " of " + std::to_string(n), true},
        {"What", spec.name, !end},
        {"Length", metres(p.length), spec.maxLength > spec.minLength},
        {"Height", pieceAt_ == 0 && setup_.runOnFloor() ? "On the floor" : metres(p.height), spec.maxHeight > spec.minHeight},
        {"Add a piece behind it", "", n < kMostPieces},
        {"Take it away", "", !end},
        {"Surprise me", "", true},
        {"Tumble on it", "", why.empty()}};
    rects_.clear();
    const float top = 200 * u, step = 54 * u;
    for (int i = 0; i < kLines; ++i) {
        const auto& q = lines[i];
        const bool on = i == sel_;
        const Rect r{x - 16 * u, top + float(i) * step + (i >= kAdd ? 14 * u : 0), w, step - 6 * u};
        rects_.push_back(r);
        if (on) h.box(r.x, r.y, r.w, r.h, 5 * u, kChalk);
        const Ink ink = on ? kNight.alpha(q.can ? 1.f : 0.5f) : kChalk.alpha(q.can ? 0.9f : 0.4f);
        const float base = r.y + r.h * 0.70f, vx = r.x + r.w * 0.40f, vw = r.w * 0.60f;
        h.type(x, base, q.label, 31 * u, Face::Body, ink);
        if (i >= kAdd) continue;
        if (on && q.can) {
            const float my = r.y + r.h / 2, s = 10 * u;
            h.triangle(vx + 14 * u, my, vx + 14 * u + s, my - s, vx + 14 * u + s, my + s, kNight);
            h.triangle(vx + vw - 14 * u, my, vx + vw - 14 * u - s, my - s, vx + vw - 14 * u - s, my + s, kNight);
        }
        h.type(vx + 44 * u, base, q.value, 31 * u, Face::Body, ink);
    }
    h.shade(0, H - 330 * u, W, 330 * u, kNight.alpha(0.95f), kNight.alpha(0.80f));
    drawSide(h, x, H - 290 * u, W - 2 * x, 130 * u, true);
    if (!why.empty()) h.type(x, H - 104 * u, why + ".", 28 * u, Face::Body, kRed);
    else h.type(x, H - 104 * u, sel_ == kTry ? "It is saved as you build." : about(p.kind), 28 * u, Face::Body, kDusk);
    hints(h, {{"Up", ""}, {"Down", "Choose"}, {"Left", ""}, {"Right", "Change"}, {"Tab", "Next piece"}, {"Space", "Tumble on it"}, {"Esc", "Done"}});
}
