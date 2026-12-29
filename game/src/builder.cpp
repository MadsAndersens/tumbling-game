// Freestyle: the list of setups, and the screen where the player puts one together.
// The equipment stands in the hall as it is chosen; below it the whole setup from the
// side. Part of Frontend. What a setup is: ../../code/include/tumble/setup.hpp.
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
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
constexpr int kMostOwn = 8;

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
        add("Build your own", "Drag the pieces onto the floor as you like them.", [this] {   // it begins with what every setup has
            setup_.pieces = {tumble::makePiece(PieceKind::Run), {PieceKind::Mat, tumble::pieceSpec(PieceKind::Mat).length, tumble::kTrackTop}};   // (a mat he can also get onto from a track)
            host_.stand();
            editSetup(true);
            newSetup_ = true;
        });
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
    newSetup_ = false;
    bench_.open(setup_);
    slid_.clear();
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
// What the mouse and the keys do to the pieces is in bench.*. rects_: the buttons.
enum : int { kUndo, kRandom, kDone, kTry, kButtons };

// The hall shows the setup as it is now, also while a piece hangs on the mouse. It is written down when he lets go.
void Frontend::rebuilt(bool changed) {
    if (!changed) return;
    setup_ = bench_.setup();
    host_.stand();
    if (bench_.holding()) return;
    own_[size_t(ownAt_)] = setup_;
    save::storeSetups(own_);
}

void Frontend::builderButton(int i) {
    const int line = int(tumble::readySetups().size()) + ownAt_;
    if (i == kUndo) rebuilt(bench_.undo());
    else if (i == kRandom) rebuilt(bench_.replace(tumble::randomSetup(seed_++)));
    else if (i == kDone) {
        if (newSetup_ && setup_.pieces.size() < 3) {   // nothing was built (one he had before stays: only the list throws those away)
            own_.erase(own_.begin() + ownAt_);
            save::storeSetups(own_);
        }
        setupAt_ = line;
        open(Screen::Setups);
    }
    else if (i == kTry && tumble::setupProblem(setup_).empty()) { setupAt_ = line; ready(Mode::Freestyle); }
}

bool Frontend::keyBuilder(int k) {
    if (bench_.holding()) {   // (the mouse has it: only Esc puts it back)
        if (k == GLFW_KEY_ESCAPE) rebuilt(bench_.cancel());
        return true;
    }
    const int at = bench_.chosen(), n = int(setup_.pieces.size());
    if (k == GLFW_KEY_ESCAPE) builderButton(kDone);
    else if (k == GLFW_KEY_SPACE) builderButton(kTry);
    else if (k == GLFW_KEY_Z) builderButton(kUndo);
    else if (k == GLFW_KEY_TAB) bench_.choose((at + 1) % n);
    else if (k == GLFW_KEY_LEFT || k == GLFW_KEY_RIGHT) rebuilt(bench_.stretch(at, k == GLFW_KEY_LEFT ? -1 : 1));
    else if (k == GLFW_KEY_UP || k == GLFW_KEY_DOWN) rebuilt(bench_.raise(at, k == GLFW_KEY_UP ? 1 : -1));
    else if (k == GLFW_KEY_BACKSPACE || k == GLFW_KEY_DELETE) rebuilt(bench_.remove(at));
    else if (k >= GLFW_KEY_1 && k < GLFW_KEY_1 + Bench::kShelf) rebuilt(bench_.add(Bench::shelf(k - GLFW_KEY_1), at + 1));
    return true;
}

void Frontend::clickBuilder() {
    for (size_t i = 0; i < rects_.size(); ++i) if (inside(rects_[i])) { builderButton(int(i)); return; }
    bench_.press();
}

Frontend::Pointer Frontend::pointer() const {
    if (screen_ != Screen::Builder) return Pointer::Arrow;
    for (const Rect& r : rects_) if (!bench_.holding() && inside(r)) return Pointer::Hand;
    switch (bench_.under()) {
        case Bench::Grip::Length: return Pointer::Sideways;
        case Bench::Grip::Height: return Pointer::UpDown;
        case Bench::Grip::Shelf: case Bench::Grip::Piece: return Pointer::Hand;
        case Bench::Grip::None: break;
    }
    return Pointer::Arrow;
}

Camera Frontend::cameraSetup() {
    const float x0 = float(host_.setupStart()), len = float(setup_.length());
    Camera c;
    gfx::V3 at, eye;
    if (screen_ == Screen::Builder) {   // the piece he is changing, with its neighbours
        if (bench_.chosen() >= 0) lookAt_ = bench_.chosen();   // (else where the one in his hand was last)
        const int i = std::min(lookAt_, int(setup_.pieces.size()) - 1);
        const Piece& p = setup_.pieces[size_t(i)];
        const float mid = x0 + float(setup_.start(i) + p.length / 2), far_ = 7.f + 0.35f * float(p.length);
        at = {mid, 0, 0.25f};
        // (from this side the pass goes to the right, as in the drawing)
        eye = {mid + 0.18f * far_, -0.95f * std::min(far_, 9.5f), 1.2f + 0.30f * far_};
        at.z -= 0.30f * gfx::length(at - eye);   // aims below it: the lower half of the picture is the bench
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

namespace {
// A piece from the side: from a to b, its top `tall` above the floor.
void drawPiece(Hud& h, const Piece& p, float a, float b, float floor, float tall, bool onFloor, float u, float alpha = 1) {
    const bool springs = p.kind == PieceKind::MiniTramp || p.kind == PieceKind::DoubleMini;
    Ink c = p.kind == PieceKind::Mat ? Ink{0.86f, 0.24f, 0.18f, 1} : p.kind == PieceKind::Track ? Ink{0.88f, 0.42f, 0.20f, 1} : p.kind == PieceKind::Run ? kDusk.alpha(0.45f) : springs ? Ink{0.45f, 0.75f, 1.f, 1} : Ink{0.62f, 0.62f, 0.70f, 1};
    c.a *= alpha;
    if (springs) {
        const float bend = p.kind == PieceKind::DoubleMini ? a + (b - a) * float(tumble::kDoubleSlope) : b;
        const float lo = floor - tall * float(tumble::pieceSpec(p.kind).front / p.height), hi = floor - tall;
        h.line(a + 2 * u, lo, bend - 1 * u, hi, 6 * u, c);
        if (bend < b - 1) h.line(bend, hi, b - 2 * u, hi, 6 * u, c);
        h.line(a + 3 * u, lo, a + 3 * u, floor, 3 * u, c.alpha(0.7f * alpha));
        h.line(b - 3 * u, hi, b - 3 * u, floor, 3 * u, c.alpha(0.7f * alpha));
    } else if (!onFloor) {
        const int layers = p.kind == PieceKind::Run ? 1 : std::max(1, int(p.height / 0.3 + 0.5));
        const float t = tall * (p.kind == PieceKind::Run ? 0.35f : 1.f) / float(layers);
        for (int k = 0; k < layers; ++k) h.box(a + 1.5f * u, floor - t * float(k + 1) + 1.5f * u, b - a - 3 * u, t - 2 * u, 4 * u, c);
    }
}
}  // namespace

// The whole setup from the side, heights three times as large as lengths.
void Frontend::drawSide(Hud& h, float x, float y, float w, float ht) {
    const float u = h.height() / 1080.f, m = w / float(std::max(30.0, setup_.length())), up = std::min(3 * m, (ht - 50 * u) / 1.4f);
    const float floor = y + ht - 34 * u;
    h.line(x, floor, x + w, floor, 2 * u, kDusk.alpha(0.5f));
    for (int i = 0; i < int(setup_.pieces.size()); ++i) {
        const Piece& p = setup_.pieces[size_t(i)];
        const float a = x + float(setup_.start(i)) * m;
        drawPiece(h, p, a, a + float(p.length) * m, floor, float(p.height) * up, i == 0 && setup_.runOnFloor(), u);
    }
    h.type(x + w, floor + 30 * u, metres(setup_.length()), 24 * u, Face::Narrow, kDusk, Align::Right);
}

void Frontend::drawSetups(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, W = float(h.width()), H = float(h.height());
    h.shade(0, 0, W * 0.55f, H, kNight.alpha(0.93f), kNight.alpha(0.0f));
    h.type(x, 150 * u, "Freestyle", 110 * u, Face::Display, kChalk);
    const float room = H - 420 * u - 200 * u, each = std::min(56 * u, room / float(items_.size()));
    list(h, x, 200 * u, each / 1.22f, each * 0.08f, 620 * u);
    h.shade(0, H - 330 * u, W, 330 * u, kNight.alpha(0.95f), kNight.alpha(0.80f));
    drawSide(h, x, H - 290 * u, W - 2 * x, 130 * u);
    const bool ask = sure_ == sel_;
    const std::string say = ask ? "Backspace again throws it away." : sel_ + 1 == int(items_.size()) ? inWords(setup_) : items_[size_t(sel_)].note;
    h.type(x, H - 104 * u, say, 28 * u, Face::Body, ask ? kRed : kChalk);
    const int own = sel_ - int(tumble::readySetups().size());
    if (sel_ + 1 == int(items_.size())) hints(h, {{"Enter", "Another one"}, {"T", "Tumble on it"}, {"E", "Keep and change it"}, {"Esc", "Back"}});
    else if (own >= 0 && own < int(own_.size())) hints(h, {{"Enter", "Tumble on it"}, {"E", "Change it"}, {"Backspace", "Throw it away"}, {"Esc", "Back"}});
    else if (own >= 0) hints(h, {{"Enter", "Start"}, {"Esc", "Back"}});
    else hints(h, {{"Enter", "Tumble on it"}, {"E", "Change a copy"}, {"Esc", "Back"}});
}

// The setup lies on the hall floor from the side, with grips to pull on; above it the shelf with the pieces to drag in.
void Frontend::drawBuilder(Hud& h) {
    using Grip = Bench::Grip;
    const float u = h.height() / 1080.f, x = 90 * u, W = float(h.width()), H = float(h.height()), wide = W - 2 * x;
    const float k = std::min(u, wide / 1720.f);   // the row of cards and buttons gets smaller in a narrow window
    const float floor = H - 190 * u, shelfY = H - 534 * u, shelfH = 128 * u;
    for (int i = 0; i < 50; ++i) h.shade(0, float(i) * 4 * u, W * 0.6f, 4 * u, kNight.alpha(0.85f * (1 - float(i) / 50)), kNight.alpha(0.f));
    h.shade(0, shelfY - 28 * u, W, H - shelfY + 28 * u, kNight.alpha(0.95f), kNight.alpha(0.88f));
    h.type(x, 130 * u, setup_.name, 92 * u, Face::Display, kChalk);

    Bench::Box cards[Bench::kShelf];
    for (int i = 0; i < Bench::kShelf; ++i) cards[i] = {x + float(i) * 236 * k, shelfY, 224 * k, shelfH};
    bench_.place({x, floor, wide, 0}, floor - 184 * u, cards, u);

    const std::string why = tumble::setupProblem(setup_);
    const Grip under = bench_.under();
    const int on = bench_.hovered();
    // ---- the shelf
    for (int i = 0; i < Bench::kShelf; ++i) {
        const PieceKind kind = Bench::shelf(i);
        const Piece p = tumble::makePiece(kind);
        const Bench::Box& c = cards[i];
        const bool can = bench_.noRoom(kind).empty(), lit = under == Grip::Shelf && on == i;
        h.box(c.x, c.y, c.w, c.h, 8 * u, kChalk.alpha(lit && can ? 0.24f : 0.10f));
        if (lit && can) h.frame(c.x, c.y, c.w, c.h, 8 * u, 3 * u, kSun);
        const float half = std::min(float(p.length) * 34 * k, 84 * k);
        drawPiece(h, p, c.x + c.w / 2 - half, c.x + c.w / 2 + half, c.y + 74 * u, float(p.height) * (p.length < 4 ? 72 : 100) * u, false, u, can ? 1.f : 0.35f);
        h.type(c.x + c.w / 2, c.y + c.h - 18 * u, tumble::pieceSpec(kind).name, 28 * k, Face::Body, kChalk.alpha(can ? 1.f : 0.4f), Align::Center);
    }
    // ---- the buttons
    rects_.assign(size_t(kButtons), {});
    const struct { int i; const char* label; float w; bool can; } buttons[] = {
        {kTry, "Tumble on it", 236, why.empty()}, {kDone, "Done", 116, true}, {kRandom, "Surprise me", 208, true}, {kUndo, "Undo", 116, bench_.canUndo()}};
    float right = W - x;
    for (const auto& b : buttons) {
        const Rect r{right - b.w * k, shelfY + 32 * u, b.w * k, 64 * u};
        right = r.x - 12 * k;
        rects_[size_t(b.i)] = r;
        const bool lit = b.can && !bench_.holding() && inside(r);
        if (b.i == kTry && b.can) h.box(r.x, r.y, r.w, r.h, 8 * u, lit ? kChalk : kSun);
        else h.box(r.x, r.y, r.w, r.h, 8 * u, lit ? kChalk : kChalk.alpha(0.10f));
        h.type(r.x + r.w / 2, r.y + 42 * u, b.label, 30 * k, Face::Body, lit || (b.i == kTry && b.can) ? kNight : kChalk.alpha(b.can ? 1.f : 0.35f), Align::Center);
    }
    // ---- the floor, with what lies on it
    const double len = setup_.length();
    h.line(x, floor, x + wide, floor, 3 * u, kDusk.alpha(0.6f));
    h.line(x + wide, floor - 60 * u, x + wide, floor + 10 * u, 3 * u, kDusk.alpha(0.6f));   // the hall ends here
    if (len < tumble::kMostLength - 6) h.type(x + wide - 12 * u, floor - 16 * u, "Room for " + metres(std::floor(tumble::kMostLength - len)), 24 * u, Face::Narrow, kDusk, Align::Right);
    const float glide = 1 - std::exp(-float(std::clamp(clock_ - slidSeen_, 0.0, 0.1)) * 16);
    slidSeen_ = clock_;
    std::map<int, float> now;   // where each piece is drawn: they slide apart, and together again
    float nameEnd = 0;
    for (int i = 0; i < int(setup_.pieces.size()); ++i) {
        const Piece& p = setup_.pieces[size_t(i)];
        const PieceSpec& spec = tumble::pieceSpec(p.kind);
        const int id = bench_.id(i);
        const float to = bench_.x(setup_.start(i));
        const auto was = slid_.find(id);
        const float a = now[id] = was == slid_.end() ? to : was->second + (to - was->second) * glide;
        const float b = a + float(p.length) * bench_.along(), mid = (a + b) / 2, tall = float(p.height) * bench_.up();
        const bool chosen = i == bench_.chosen(), slot = bench_.carrying() && id == bench_.carriedId(), hover = !bench_.holding() && on == i && under != Grip::Shelf && under != Grip::None;
        const bool onFloor = i == 0 && setup_.runOnFloor();
        const Bench::Box box = bench_.piece(i);
        if (slot) {   // here it would go
            h.box(a, floor - box.h, b - a, box.h, 6 * u, kSun.alpha(0.25f));
            h.frame(a, floor - box.h, b - a, box.h, 6 * u, 3 * u, kSun);
        } else {
            drawPiece(h, p, a, b, floor, tall, onFloor, u);
            if (chosen || hover) h.frame(a - 2 * u, box.y - 2 * u, b - a + 4 * u, box.h + 4 * u, 6 * u, 3 * u, chosen ? kSun : kChalk.alpha(0.7f));
        }
        // its length in it, its name below it where there is room for that
        const std::string size = metres(p.length);
        if (spec.maxLength > spec.minLength && b - a > h.width(size, 26 * u, Face::Narrow) + 70 * u) h.type(mid, floor - 11 * u, size, 26 * u, Face::Narrow, kChalk, Align::Center);
        const std::string name = onFloor ? "Run-up, on the floor" : spec.name;
        const float half = h.width(name, 24 * u, Face::Narrow) / 2;
        const float at = std::max(mid, x + half);
        if (!slot && (at - half > nameEnd || chosen || hover) && !(bench_.carrying() && at - half <= nameEnd)) {
            h.type(at, floor + 30 * u, name, 24 * u, Face::Narrow, chosen ? kSun : kDusk, Align::Center);
            nameEnd = at + half + 14 * u;
        }
        // the grips
        if (bench_.carrying()) continue;
        const float slide = a - to;   // (they go with the piece)
        if (const Bench::Box g = bench_.lengthGrip(i); g.w > 0) {
            const bool lit = under == Grip::Length && (bench_.holding() ? chosen : on == i);
            const Ink ink = lit ? kSun : kChalk.alpha(chosen || hover ? 0.95f : 0.55f);
            const float gx = g.x + slide + g.w / 2 + 2 * u, gy = g.y + g.h / 2;
            h.triangle(gx - 14 * u, gy, gx - 3 * u, gy - 12 * u, gx - 3 * u, gy + 12 * u, ink);
            h.triangle(gx + 14 * u, gy, gx + 3 * u, gy - 12 * u, gx + 3 * u, gy + 12 * u, ink);
        }
        if (const Bench::Box g = bench_.heightGrip(i); g.w > 0) {
            const bool lit = under == Grip::Height && (bench_.holding() ? chosen : on == i);
            const Ink ink = lit ? kSun : kChalk.alpha(chosen || hover ? 0.95f : 0.55f);
            const float gx = g.x + slide + g.w / 2, gy = floor - box.h - 18 * u;
            h.triangle(gx - 12 * u, gy - 2 * u, gx + 12 * u, gy - 2 * u, gx, gy - 13 * u, ink);
            h.triangle(gx - 12 * u, gy + 2 * u, gx + 12 * u, gy + 2 * u, gx, gy + 13 * u, ink);
            if (lit || p.height > tumble::kTrackTop + 0.01) h.type(gx + 22 * u, gy + 8 * u, metres(p.height) + " high", 24 * u, Face::Narrow, lit ? kSun : kDusk);
        }
    }
    slid_ = std::move(now);
    // ---- the piece in his hand
    const bool away = bench_.carrying() && bench_.chosen() < 0;
    if (bench_.carrying()) {
        const Bench::Box c = bench_.carriedAt();
        drawPiece(h, bench_.carried(), c.x, c.x + c.w, c.y + c.h, c.h, false, u, away ? 0.55f : 0.9f);
        if (away && !bench_.fromShelf()) {
            const float half = h.width("Take it away", 28 * u, Face::Body) / 2 + 14 * u, mid = c.x + c.w / 2;
            h.box(mid - half, c.y - 58 * u, 2 * half, 44 * u, 8 * u, kNight.alpha(0.9f));
            h.type(mid, c.y - 27 * u, "Take it away", 28 * u, Face::Body, kRed, Align::Center);
        }
    }
    // ---- what he can do, or what is wrong
    std::string say = "Drag pieces onto the floor, along it to move them, off it to take them away.";
    bool wrong = false;
    const std::string full = !bench_.holding() && under == Grip::Shelf ? bench_.noRoom(Bench::shelf(on)) : "";
    if (away) say = bench_.fromShelf() ? "Let go of it down on the floor." : "Let go here to take it away. Esc puts it back.";
    else if (!full.empty()) { say = full + "."; wrong = true; }
    else if (setup_.pieces.size() < 3 && under != Grip::Shelf) say = "Drag a track or a trampoline down between the run-up and the landing mat.";
    else if (!why.empty() && setup_.pieces.size() >= 3) { say = why + "."; wrong = true; }
    else if (under == Grip::Length) say = "Pull this way or that to make it longer or shorter.";
    else if (under == Grip::Height) say = "Pull up to raise it, down to lower it.";
    else if (under == Grip::Shelf) say = about(Bench::shelf(on));
    else if (under == Grip::Piece && !bench_.holding()) say = about(setup_.pieces[size_t(on)].kind);
    h.type(x, H - 100 * u, say, 28 * u, Face::Body, wrong ? kRed : kChalk);
    hints(h, {{"Space", "Tumble on it"}, {"Z", "Undo"}, {"Backspace", "Take it away"}, {"Esc", bench_.holding() ? "Put it back" : "Done"}});
}
