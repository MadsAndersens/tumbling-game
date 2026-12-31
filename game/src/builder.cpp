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
// What is wrong with it, and by how much where that helps.
std::string wrongWith(const Setup& s) {
    const double over = s.length() - tumble::kMostLength;
    const std::string why = tumble::setupProblem(s);
    return over > 1e-6 && why == "Too long for the hall" ? metres(over) + " too long for the hall" : why;
}
}  // namespace

const Setup* Frontend::setup() const {
    if (screen_ == Screen::Setups || screen_ == Screen::Builder) return &setup_;
    const bool passing = screen_ == Screen::None || screen_ == Screen::Pause || screen_ == Screen::Result || screen_ == Screen::Replay;
    return passing && mode_ == Mode::Freestyle && replayFrom_ != Screen::Best ? &setup_ : nullptr;
}

// The piece that is lit up: the one in his hand, under the mouse, or chosen.
int Frontend::markedPiece() const {
    if (!building()) return -1;
    if (loosePiece()) return int(setup_.pieces.size());
    return !bench_.holding() && bench_.under() == Bench::Grip::Piece ? bench_.hovered() : bench_.chosen();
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
            // (one that can't be tumbled on, such as a too long one from the first builder: he gets to change it)
            add(s.name, why.empty() ? inWords(s) : wrongWith(s) + ". Choose it to change it.", [this, why] { if (why.empty()) ready(Mode::Freestyle); else editSetup(false); });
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
    moving_ = {};
    grabbing_ = turning_ = false;
    spot_ = {{float(std::max(8.0, setup_.length() - 11)), 0, 0}, 17.f, 0.30f, 0.42f};
    spotNow_ = spot_;
    setupCam_ = false;   // (the list's camera starts afresh after this)
    open(Screen::Builder);
    host_.stand();       // the hall stands otherwise here: Layout::building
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
// The player builds in the hall itself. What his hands do to the pieces is in bench.*; here are the
// camera, what the mouse points at, and the little that is written over the hall.
// rects_: the buttons, then the cards.
enum : int { kUndo, kDone, kTry, kButtons };
namespace {
constexpr float kFov = 0.80f;

// From the hall to the screen and back. The hall as Bench has it: x from the front of the setup, z from the floor.
struct View {
    gfx::V3 eye, ahead, right, up;
    float W, H, scale;   // scale: pixels for something as wide as it is far away
    View(const gfx::V3& from, const gfx::V3& at, float w, float h) : eye(from), W(w), H(h), scale(h / 2 / std::tan(kFov / 2)) {
        ahead = gfx::normalize(at - from);
        right = gfx::normalize(gfx::cross(ahead, {0, 0, 1}));
        up = gfx::cross(right, ahead);
    }
    Ray ray(float x, float y) const { return {eye, gfx::normalize(ahead + right * ((x - W / 2) / scale) + up * ((H / 2 - y) / scale))}; }
    bool see(const gfx::V3& p, float& x, float& y) const {
        const gfx::V3 d = p - eye;
        const float far_ = gfx::dot(d, ahead);
        if (far_ < 0.3f) return false;
        x = W / 2 + gfx::dot(d, right) / far_ * scale;
        y = H / 2 - gfx::dot(d, up) / far_ * scale;
        return true;
    }
    void line(Hud& h, gfx::V3 a, gfx::V3 b, float w, Ink c) const {   // on the floor or in the air, cut off behind him
        const float da = gfx::dot(a - eye, ahead), db = gfx::dot(b - eye, ahead), near_ = 0.35f;
        if (da < near_ && db < near_) return;
        if (da < near_) a = gfx::lerp(a, b, (near_ - da) / (db - da));
        if (db < near_) b = gfx::lerp(b, a, (near_ - db) / (da - db));
        float x0, y0, x1, y1;
        if (see(a, x0, y0) && see(b, x1, y1)) h.line(x0, y0, x1, y1, w, c);
    }
};
}  // namespace

// Where the grips of a piece are: at its far end, and over its middle.
gfx::V3 Frontend::gripAt(int i, bool top) const {
    const Piece& p = setup_.pieces[size_t(i)];
    const float x0 = float(setup_.start(i)), z = float(bench_.topOf(i));
    return top ? gfx::V3{x0 + float(p.length) / 2, 0, z + 0.45f} : gfx::V3{x0 + float(p.length) - 0.15f, 0, z + 0.04f};
}

// The eye goes round a spot on the floor, inside the hall.
gfx::V3 Frontend::builderEye() const {
    const Spot& s = spotNow_;
    const gfx::V3 out{std::cos(s.pitch) * std::sin(s.yaw), -std::cos(s.pitch) * std::cos(s.yaw), std::sin(s.pitch)};
    float far_ = s.far;
    const float lo = -6.f, hi = 57.f, side = 10.5f;   // (people and boards stand behind these)
    if (out.x > 1e-3f) far_ = std::min(far_, (hi - s.at.x) / out.x);
    if (out.x < -1e-3f) far_ = std::min(far_, (lo - s.at.x) / out.x);
    if (std::fabs(out.y) > 1e-3f) far_ = std::min(far_, ((out.y > 0 ? side : -side) - s.at.y) / out.y);
    gfx::V3 eye = s.at + out * std::max(far_, 1.f);
    // over the pieces, not inside them: it climbs over the last metre and a half up to one
    for (int i = 0; i < int(setup_.pieces.size()); ++i) {
        const Piece& p = setup_.pieces[size_t(i)];
        const float x0 = float(setup_.start(i)), x1 = x0 + float(p.length), half = float(tumble::pieceSpec(p.kind).width) / 2;
        const float beside = std::hypot(std::max({x0 - eye.x, eye.x - x1, 0.f}), std::max(std::fabs(eye.y) - half, 0.f));
        eye.z = std::max(eye.z, (float(bench_.topOf(i)) + 0.4f) * (1 - beside / 1.5f));
    }
    return eye;
}

Camera Frontend::cameraBuilder() const {
    const gfx::V3 hall{float(host_.setupStart()), 0, kFloorZ};
    Camera c;
    c.eye = builderEye() + hall;
    c.at = spotNow_.at + hall;
    c.fovy = kFov;
    c.dof = 0;
    return c;
}

// The buttons and the cards, below in a row.
void Frontend::placeBuilder() {
    const float u = viewH_ / 1080.f, x = 60 * u, k = std::min(u, (viewW_ - 2 * x) / 1500.f), y = viewH_ - 150 * u;
    rects_.assign(size_t(kButtons + Bench::kShelf), {});
    for (int i = 0; i < Bench::kShelf; ++i) rects_[size_t(kButtons + i)] = {x + float(i) * 204 * k, y, 192 * k, 110 * u};
    const float w[kButtons] = {112, 112, 226};
    float right = viewW_ - x;
    for (int i = kButtons - 1; i >= 0; --i) {
        rects_[size_t(i)] = {right - w[i] * k, y + 46 * u, w[i] * k, 64 * u};
        right -= (w[i] + 12) * k;
    }
}

// What the mouse points at: a card, a grip, or something in the hall.
void Frontend::aim() {
    if (viewH_ <= 0) return;
    placeBuilder();   // (the mouse can move before the first picture of a visit)
    const View v(builderEye(), spotNow_.at, viewW_, viewH_);
    Bench::Grip on = Bench::Grip::None;
    int at = -1;
    for (int i = 0; i < Bench::kShelf; ++i) if (inside(rects_[size_t(kButtons + i)])) { on = Bench::Grip::Shelf; at = i; }
    if (const int i = bench_.chosen(); on == Bench::Grip::None && !bench_.holding() && i >= 0) {
        const Piece& p = setup_.pieces[size_t(i)];
        float x, y;
        const float near_ = 30 * viewH_ / 1080.f;
        if (Bench::canStretch(p) && v.see(gripAt(i, false), x, y) && std::hypot(mx_ - x, my_ - y) < near_) { on = Bench::Grip::Length; at = i; }
        if (Bench::canRaise(p) && v.see(gripAt(i, true), x, y) && std::hypot(mx_ - x, my_ - y) < near_) { on = Bench::Grip::Height; at = i; }
    }
    if (grabbing_) {   // the floor stays under the mouse
        gfx::V3 hit;
        if (v.ray(mx_, my_).onLevel(0, hit) && gfx::length(hit - spotNow_.at) < 45) {
            spot_.at += gfx::V3{grabbed_.x - hit.x, grabbed_.y - hit.y, 0};
            holdSpot();
            spotNow_.at = spot_.at;
        }
        return;
    }
    rebuilt(bench_.point(v.ray(mx_, my_), on, at));
}

void Frontend::holdSpot() {
    spot_.at.x = std::clamp(spot_.at.x, -2.f, 56.f);
    spot_.at.y = std::clamp(spot_.at.y, -4.f, 4.f);
    spot_.pitch = std::clamp(spot_.pitch, 0.16f, 1.35f);
    spot_.far = std::clamp(spot_.far, 4.f, 24.f);
}

void Frontend::updateBuilder(double dt) {
    if (viewH_ <= 0) return;
    placeBuilder();
    const float t = float(std::min(dt, 0.1));
    float ahead = float(moving_.ahead) - float(moving_.back), right = float(moving_.right) - float(moving_.left);
    if (bench_.carrying() && mx_ >= 0) {   // with a piece in his hand the hall goes along at the edges
        const float rim = my_ < rects_[kButtons].y ? 0.05f * viewW_ : 0.f;   // (not over the cards)
        right += mx_ < rim ? -1.f : mx_ > viewW_ - rim ? 1.f : 0.f;
    }
    const float by = t * (4 + 0.6f * spot_.far), cy = std::cos(spot_.yaw), sy = std::sin(spot_.yaw);
    spot_.at += gfx::V3{cy * right - sy * ahead, sy * right + cy * ahead, 0} * by;
    spot_.yaw += (float(moving_.turnRight) - float(moving_.turnLeft)) * 1.6f * t;
    holdSpot();
    const float k = 1 - std::exp(-14 * t);
    spotNow_.at += (spot_.at - spotNow_.at) * k;
    spotNow_.far += (spot_.far - spotNow_.far) * k;
    spotNow_.yaw += (spot_.yaw - spotNow_.yaw) * k;
    spotNow_.pitch += (spot_.pitch - spotNow_.pitch) * k;
    aim();

    // the pieces slide to their places
    std::map<int, gfx::V3> now;
    shifts_.clear();
    const auto slide = [&](int id, const gfx::V3& to, float speed) {
        const auto was = slid_.find(id);
        const gfx::V3 p = was == slid_.end() ? to : was->second + (to - was->second) * (1 - std::exp(-speed * t));
        return now[id] = gfx::length(to - p) < 0.002f ? to : p;
    };
    for (int i = 0; i < int(setup_.pieces.size()); ++i) {
        const float x = float(setup_.start(i));
        const bool held = bench_.carrying() && bench_.id(i) == bench_.carriedId();
        if (held && !slid_.count(bench_.id(i))) slid_[bench_.id(i)] = bench_.carriedAt();
        shifts_.push_back(slide(bench_.id(i), {x, 0, held ? 0.12f : 0.f}, 14) - gfx::V3{x, 0, 0});
    }
    if (bench_.carrying() && !bench_.inRow()) shifts_.push_back(slide(bench_.carriedId(), bench_.carriedAt() + gfx::V3{0, 0, 0.12f}, 40));
    slid_ = std::move(now);
}

bool Frontend::scroll(double by) {
    if (screen_ != Screen::Builder) return false;
    spot_.far *= std::exp(-0.10f * float(by));
    holdSpot();
    return true;
}

void Frontend::mouseTurn(bool down) { turning_ = down && screen_ == Screen::Builder; }

void Frontend::moveBuilder(float x, float y) {
    if (turning_ && viewH_ > 0) {
        spot_.yaw -= (x - mx_) / viewH_ * 3;
        spot_.pitch += (y - my_) / viewH_ * 2;
        holdSpot();
    }
    mx_ = x;
    my_ = y;
    aim();
}

// The hall shows the setup as it is now, also while a piece hangs on the mouse. It is written down when he lets go.
void Frontend::rebuilt(bool changed) {
    if (!changed) return;
    setup_ = bench_.setup();
    host_.stand();
    if (bench_.holding()) return;
    own_[size_t(ownAt_)] = setup_;
    save::storeSetups(own_);
    // he keeps the piece before his eyes: a trampoline makes the run-up before it grow, a track reaches far
    if (const int i = bench_.chosen(); i >= 0 && slid_.count(bench_.id(i))) {
        const float x0 = float(setup_.start(i)), x1 = x0 + float(setup_.pieces[size_t(i)].length), by = x0 - slid_[bench_.id(i)].x;
        if (std::fabs(by) > 3) spot_.at.x += by;
        spot_.at.x = std::max(spot_.at.x, std::min(x1 - 0.45f * spot_.far, x0 + 0.45f * spot_.far));
        holdSpot();
    }
}

void Frontend::builderButton(int i) {
    const int line = int(tumble::readySetups().size()) + ownAt_;
    if (i == kUndo) rebuilt(bench_.undo());
    else if (i == kDone) {
        if (newSetup_ && setup_.pieces.size() < 3) {   // nothing was built (one he had before stays: only the list throws those away)
            own_.erase(own_.begin() + ownAt_);
            save::storeSetups(own_);
        }
        setupAt_ = line;
        open(Screen::Setups);
    } else if (i == kTry && tumble::setupProblem(setup_).empty()) { setupAt_ = line; ready(Mode::Freestyle); }
}

bool Frontend::keyBuilder(int k, bool down) {
    switch (k) {   // held to go through the hall
        case GLFW_KEY_W: moving_.ahead = down; return true;
        case GLFW_KEY_S: moving_.back = down; return true;
        case GLFW_KEY_A: moving_.left = down; return true;
        case GLFW_KEY_D: moving_.right = down; return true;
        case GLFW_KEY_Q: moving_.turnLeft = down; return true;
        case GLFW_KEY_E: moving_.turnRight = down; return true;
        default: break;
    }
    if (!down) return true;
    if (bench_.holding()) {   // (his hand is full: only Esc puts it back)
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
    for (int i = 0; i < kButtons && i < int(rects_.size()); ++i)
        if (inside(rects_[size_t(i)])) {
            const bool held = bench_.holding();
            rebuilt(bench_.cancel());
            if (!held || i != kUndo) builderButton(i);   // (with a piece in his hand, Undo only lets go of it)
            return;
        }
    aim();
    if (bench_.under() == Bench::Grip::None && !bench_.holding()) {   // the bare floor: he pulls the hall along
        const View v(builderEye(), spotNow_.at, viewW_, viewH_);
        grabbing_ = viewH_ > 0 && v.ray(mx_, my_).onLevel(0, grabbed_) && gfx::length(grabbed_ - spotNow_.at) < 45;
        return;
    }
    rebuilt(bench_.press());
}

void Frontend::releaseBuilder() {
    grabbing_ = false;
    rebuilt(bench_.release());
}

Frontend::Pointer Frontend::pointer() const {
    if (screen_ != Screen::Builder) return Pointer::Arrow;
    if (turning_ || grabbing_ || bench_.carrying()) return Pointer::Hand;
    for (int i = 0; i < kButtons && i < int(rects_.size()); ++i) if (inside(rects_[size_t(i)])) return Pointer::Hand;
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
    // all of it, from beside the mat back up the track
    gfx::V3 at{x0 + len - 9.f, 0, 0.f}, eye{x0 + std::min(len + 6.f, kLongestBack + 14.f), 7.4f, 5.4f};   // (the hall ends behind the longest)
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
    else if (own >= 0 && own < int(own_.size()) && items_[size_t(sel_)].locked) hints(h, {{"Enter", "Change it"}, {"Backspace", "Throw it away"}, {"Esc", "Back"}});
    else if (own >= 0 && own < int(own_.size())) hints(h, {{"Enter", "Tumble on it"}, {"E", "Change it"}, {"Backspace", "Throw it away"}, {"Esc", "Back"}});
    else if (own >= 0) hints(h, {{"Enter", "Start"}, {"Esc", "Back"}});
    else hints(h, {{"Enter", "Tumble on it"}, {"E", "Change a copy"}, {"Esc", "Back"}});
}

// The cards and buttons in a row below, and at the piece he has chosen its name, its sizes and what to pull on.
void Frontend::drawBuilder(Hud& h) {
    using Grip = Bench::Grip;
    viewW_ = float(h.width());
    viewH_ = float(h.height());
    placeBuilder();
    const float u = viewH_ / 1080.f, W = viewW_, H = viewH_, x = 60 * u, k = rects_[size_t(kTry)].w / 226;
    const std::string why = tumble::setupProblem(setup_);
    const Grip under = bench_.under();
    const int on = bench_.hovered();
    const View v(builderEye(), spotNow_.at, W, H);

    // a run-up on the hall floor has nothing standing there: chalk lines
    if (setup_.runOnFloor()) {
        const float half = float(tumble::pieceSpec(PieceKind::Run).width) / 2, end = float(setup_.pieces[0].length);
        const bool lit = bench_.chosen() == 0 || (under == Grip::Piece && on == 0 && !bench_.holding());
        const Ink c = lit ? kSun : kChalk.alpha(0.75f);
        for (float y : {-half, half}) v.line(h, {0, y, 0.01f}, {end, y, 0.01f}, 4 * u, c);
        v.line(h, {0, -half, 0.01f}, {0, half, 0.01f}, 4 * u, c);
    }
    // a word at a place in the hall, on a dark ground so that it reads on any colour
    const auto tag = [&](float px, float py, const std::string& s, Ink c) {
        const float half = h.width(s, 26 * u, Face::Body) / 2 + 12 * u;
        h.box(px - half, py - 30 * u, 2 * half, 42 * u, 8 * u, kNight.alpha(0.82f));
        h.type(px, py, s, 26 * u, Face::Body, c, Align::Center);
    };
    // ---- the chosen piece
    if (const int i = bench_.chosen(); i >= 0 && !bench_.carrying()) {
        const Piece& p = setup_.pieces[size_t(i)];
        float px, py, qx, qy;
        const auto arrows = [&](const gfx::V3& at, const gfx::V3& along, bool lit) {
            if (!v.see(at, px, py) || !v.see(at + along * 0.3f, qx, qy)) return;
            const float len = std::max(1e-3f, std::hypot(qx - px, qy - py)), ax = (qx - px) / len, ay = (qy - py) / len;
            h.box(px - 26 * u, py - 26 * u, 52 * u, 52 * u, 26 * u, lit ? kSun : kNight.alpha(0.88f));
            const Ink ink = lit ? kNight : kChalk;
            for (float s : {-1.f, 1.f}) {
                const float bx = px + s * ax * 5 * u, by = py + s * ay * 5 * u;
                h.triangle(bx - ay * 9 * u, by + ax * 9 * u, bx + ay * 9 * u, by - ax * 9 * u, bx + s * ax * 13 * u, by + s * ay * 13 * u, ink);
            }
        };
        if (Bench::canStretch(p)) {
            arrows(gripAt(i, false), {1, 0, 0}, under == Grip::Length);
            if (v.see(gripAt(i, false), px, py)) tag(px, py + 64 * u, metres(p.length), under == Grip::Length ? kSun : kChalk);
        }
        if (Bench::canRaise(p)) {
            arrows(gripAt(i, true), {0, 0, 1}, under == Grip::Height);
            if (v.see(gripAt(i, true), px, py)) tag(px, py - 40 * u, under == Grip::Height ? metres(p.height) + " high" : std::string(tumble::pieceSpec(p.kind).name), under == Grip::Height ? kSun : kChalk);
        } else if (v.see(gripAt(i, true), px, py)) tag(px, py, i == 0 && setup_.runOnFloor() ? "Run-up, on the floor" : tumble::pieceSpec(p.kind).name, kChalk);
    }
    // ---- what is in his hand
    if (bench_.carrying() && !inside(rects_[size_t(kTry)])) {
        const bool away = !bench_.inRow() && !bench_.isNew();
        float px = mx_, py = my_ - 44 * u;
        if (const int i = bench_.chosen(); bench_.inRow() && i >= 0) {
            const Piece& p = setup_.pieces[size_t(i)];
            if (float sx, sy; v.see({float(setup_.start(i) + p.length / 2), 0, float(bench_.topOf(i)) + 0.5f}, sx, sy)) { px = std::clamp(sx, 100 * u, W - 100 * u); py = sy; }
        }
        tag(px, py, away ? "Take it away" : tumble::pieceSpec(bench_.carried().kind).name, away ? kRed : kChalk);
    }

    // ---- the row below
    h.shade(0, H - 225 * u, W, 225 * u, kNight.alpha(0.80f), kNight.alpha(0.80f));
    for (int i = 0; i < Bench::kShelf; ++i) {
        const PieceKind kind = Bench::shelf(i);
        const Piece p = tumble::makePiece(kind);
        const Rect& c = rects_[size_t(kButtons + i)];
        const bool can = bench_.noRoom(kind).empty(), mine = bench_.carrying() && bench_.isNew() && bench_.carried().kind == kind;
        const bool lit = can && (mine || (!bench_.holding() && under == Grip::Shelf && on == i));
        h.box(c.x, c.y, c.w, c.h, 8 * u, kChalk.alpha(lit ? 0.26f : 0.12f));
        if (lit) h.frame(c.x, c.y, c.w, c.h, 8 * u, 3 * u, kSun);
        const float half = std::min(float(p.length) * 30 * k, 70 * k);
        drawPiece(h, p, c.x + c.w / 2 - half, c.x + c.w / 2 + half, c.y + 64 * u, float(p.height) * (p.length < 4 ? 62 : 90) * u, false, u, can ? 1.f : 0.35f);
        h.type(c.x + c.w / 2, c.y + c.h - 15 * u, tumble::pieceSpec(kind).name, 26 * k, Face::Body, kChalk.alpha(can ? 1.f : 0.4f), Align::Center);
    }
    const struct { int i; const char* label; bool can; } buttons[] = {{kTry, "Tumble on it", why.empty()}, {kDone, "Done", true}, {kUndo, "Undo", bench_.canUndo() || bench_.holding()}};
    for (const auto& b : buttons) {
        const Rect& r = rects_[size_t(b.i)];
        const bool lit = b.can && inside(r), go = b.i == kTry && b.can;
        h.box(r.x, r.y, r.w, r.h, 8 * u, lit ? kChalk : go ? kSun : kChalk.alpha(0.12f));
        h.type(r.x + r.w / 2, r.y + 42 * u, b.label, 29 * k, Face::Body, lit || go ? kNight : kChalk.alpha(b.can ? 1.f : 0.35f), Align::Center);
    }
    // ---- one line: what he can do, or what is wrong
    std::string say = "Pick a piece and put it on the floor. Click one that lies there to change it, drag it to move it.";
    bool wrong = false;
    const std::string full = !bench_.holding() && under == Grip::Shelf ? bench_.noRoom(Bench::shelf(on)) : "";
    if (!full.empty()) { say = full + "."; wrong = true; }
    else if (bench_.carrying() && !bench_.inRow()) say = bench_.isNew() ? "Put it in the row: he tumbles straight ahead, from one piece to the next. Esc lets go of it." : "Let go here to take it away. Esc puts it back.";
    else if (setup_.pieces.size() < 3) say = "Pick a track or a trampoline and put it between the run-up and the landing mat.";
    else if (!why.empty()) { say = wrongWith(setup_) + (setup_.length() > tumble::kMostLength + 1e-6 ? ": click a piece and pull its end in." : "."); wrong = true; }
    else if (bench_.carrying()) say = bench_.isNew() ? "Click to put it down here." : "Let go to put it down here.";
    else if (under == Grip::Length) say = "Pull to make it longer or shorter.";
    else if (under == Grip::Height) say = "Pull up to raise it, down to lower it.";
    else if (under == Grip::Shelf) say = about(Bench::shelf(on));
    h.type(x, H - 176 * u, say, 27 * k, Face::Body, wrong ? kRed : kChalk);
    const std::string help = "Drag the floor to move, right button to look round, wheel to go closer";
    h.box(x - 14 * u, 34 * u, h.width(help, 24 * u, Face::Body) + 28 * u, 44 * u, 8 * u, kNight.alpha(0.72f));
    h.type(x, 64 * u, help, 24 * u, Face::Body, kChalk);
}
