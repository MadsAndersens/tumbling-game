#include "bench.hpp"
#include <algorithm>
#include <cmath>

using tumble::Piece;
using tumble::PieceKind;
using tumble::PieceSpec;
using tumble::Setup;

namespace {
constexpr float kFarthest = 80;       // m: further off the floor is taken as sky
constexpr float kNearRow = 2.5f;      // m to the side: from here on a piece has its place in the row
double usualRun(const Setup& s) { return tumble::runFor(s.pieces[s.pieces.size() > 1 ? 1 : 0].kind); }
double room(const Setup& s) { return std::max(0.0, tumble::kMostLength - s.length()); }
// The usual size, or as long as there is room for.
Piece fitting(PieceKind k, double room) {
    Piece p = tumble::makePiece(k);
    const PieceSpec& spec = tumble::pieceSpec(k);
    while (p.length > room + 1e-6 && p.length > spec.minLength) p.length -= spec.stepLength;
    return p;
}
bool same(const Setup& a, const Setup& b) { return tumble::setupText(a) == tumble::setupText(b); }
}  // namespace

PieceKind Bench::shelf(int i) {
    static const PieceKind kinds[kShelf] = {PieceKind::Track, PieceKind::AirTrack, PieceKind::MiniTramp, PieceKind::DoubleMini};
    return kinds[i];
}

void Bench::open(const Setup& s) {
    *this = Bench();
    setup_ = s;
    for (size_t i = 0; i < s.pieces.size(); ++i) ids_.push_back(nextId_++);
    chosen_ = std::min(1, int(s.pieces.size()) - 1);
}

bool Ray::onLevel(float z, gfx::V3& hit) const {
    const float t = std::fabs(dir.z) < 1e-6f ? -1 : (z - from.z) / dir.z;
    if (t <= 0 || t * gfx::length(dir) > kFarthest) return false;
    hit = from + dir * t;
    return true;
}

// The first piece the ray goes into, each taken as a box.
int Bench::pieceOn(const Ray& r) const {
    int found = -1;
    float nearest = 1e9f;
    for (int i = 0; i < int(setup_.pieces.size()); ++i) {
        const Piece& p = setup_.pieces[size_t(i)];
        const float half = float(tumble::pieceSpec(p.kind).width) / 2, x0 = float(setup_.start(i));
        const float lo[3] = {x0, -half, 0}, hi[3] = {x0 + float(p.length), half, std::max(0.05f, float(topOf(i)))};
        const float from[3] = {r.from.x, r.from.y, r.from.z}, dir[3] = {r.dir.x, r.dir.y, r.dir.z};
        float in = 0, out = 1e9f;
        for (int k = 0; k < 3; ++k) {
            if (std::fabs(dir[k]) < 1e-9f) { if (from[k] < lo[k] || from[k] > hi[k]) out = -1; continue; }
            const float a = (lo[k] - from[k]) / dir[k], b = (hi[k] - from[k]) / dir[k];
            in = std::max(in, std::min(a, b));
            out = std::min(out, std::max(a, b));
        }
        if (in <= out && in < nearest) { nearest = in; found = i; }
    }
    return found;
}

void Bench::look() {
    hover_ = on_;
    at_ = onAt_;
    if ((on_ == Grip::Length || on_ == Grip::Height) && at_ >= int(setup_.pieces.size())) hover_ = Grip::None;   // (that piece is gone)
    if (hover_ != Grip::None) return;
    at_ = pieceOn(ray_);
    if (at_ >= 0) hover_ = Grip::Piece;
}

bool Bench::point(const Ray& r, Grip on, int at) {
    ray_ = r;
    on_ = on;
    onAt_ = at;
    if (carrying_) return show();
    gfx::V3 hit;
    if (grip_ == Grip::Length) return ray_.onLevel(down_.z, hit) && length(chosen_, was_ + hit.x - down_.x);
    if (grip_ == Grip::Height) {   // on the upright plane through the grip that faces him
        const gfx::V3 n{ray_.dir.x, ray_.dir.y, 0};
        const float into = gfx::dot(ray_.dir, n);
        if (into < 1e-6f) return false;
        const float z = ray_.from.z + ray_.dir.z * gfx::dot(down_ - ray_.from, n) / into;
        if (off_.x == 0) { off_.x = 1; down_.z = z; }   // (he took hold here)
        return height(chosen_, was_ + z - down_.z);
    }
    if (grip_ == Grip::Piece) {
        if (end(chosen_) || !ray_.onLevel(down_.z, hit) || gfx::length(hit - down_) < 0.25f) return false;   // so far it is only a click
        return pickUp();
    }
    look();
    return false;
}

bool Bench::press() {
    if (grip_ != Grip::None) return false;
    bool changed = false;
    if (carrying_) {
        if (on_ != Grip::Shelf) return putDown();
        changed = cancel();   // another card instead
    }
    if (hover_ == Grip::None || (hover_ == Grip::Shelf && !noRoomIn(setup_, shelf(at_)).empty())) return changed;
    before_ = setup_;
    idsBefore_ = ids_;
    grip_ = hover_;
    if (grip_ == Grip::Shelf) {
        card_ = at_;
        return pickUp() || changed;
    }
    chosen_ = at_;
    const Piece& p = setup_.pieces[size_t(at_)];
    const float x0 = float(setup_.start(at_)), top = float(topOf(at_));
    if (grip_ == Grip::Height) {
        was_ = p.height;
        down_ = {x0 + float(p.length) / 2, 0, top};
        off_ = {};
        point(ray_, on_, onAt_);
    } else {
        was_ = p.length;
        down_ = {x0 + float(p.length), 0, top};
        ray_.onLevel(top, down_);
        off_ = gfx::V3{x0, 0, 0} - down_;
    }
    return changed;
}

// Off the floor, or from its card, into his hand.
bool Bench::pickUp() {
    rest_ = before_;
    restIds_ = idsBefore_;
    new_ = grip_ == Grip::Shelf;
    if (new_) {
        held_ = fitting(shelf(card_), room(before_));
        heldId_ = nextId_++;
        off_ = {-float(held_.length) / 2, 0, 0};
        down_ = {};
    } else {
        held_ = rest_.pieces[size_t(chosen_)];
        heldId_ = ids_[size_t(chosen_)];
        rest_.pieces.erase(rest_.pieces.begin() + chosen_);
        restIds_.erase(restIds_.begin() + chosen_);
    }
    hand_ = {};
    carrying_ = true;
    show();
    return true;
}

// The piece goes where the mouse points on the floor. Near the row the others make room for it: at the
// joint nearest to the mouse, or for one that lay in the row already, nearest to its front edge.
bool Bench::show() {
    gfx::V3 hit;
    const bool seen = ray_.onLevel(down_.z, hit);
    if (seen) hand_ = {hit.x + off_.x, hit.y + off_.y, 0};
    const Setup old = setup_;
    const bool was = chosen_ >= 0;
    setup_ = rest_;
    ids_ = restIds_;
    chosen_ = -1;
    if (seen && on_ != Grip::Shelf && std::fabs(hand_.y) < kNearRow) {
        const float want = new_ ? hit.x : hand_.x;
        int best = 1;
        for (int i = 2; i < int(rest_.pieces.size()); ++i)
            if (std::fabs(float(rest_.start(i)) - want) < std::fabs(float(rest_.start(best)) - want)) best = i;
        setup_.pieces.insert(setup_.pieces.begin() + best, held_);
        ids_.insert(ids_.begin() + best, heldId_);
        chosen_ = best;
    }
    return was != (chosen_ >= 0) || !same(old, setup_);
}

// One that was in the row and is let go away from it is taken away. A new one stays in his hand.
bool Bench::putDown() {
    if (chosen_ < 0 && new_) return false;
    carrying_ = new_ = false;
    grip_ = Grip::None;
    if (chosen_ < 0) chosen_ = std::min(1, int(setup_.pieces.size()) - 1);
    settle();
    look();
    return true;
}

bool Bench::release() {
    if (grip_ == Grip::None) return false;
    if (carrying_) {
        if (grip_ == Grip::Shelf && on_ == Grip::Shelf) { grip_ = Grip::None; return false; }   // a click on the card: he takes it along
        grip_ = Grip::None;
        return putDown();
    }
    grip_ = Grip::None;
    const bool changed = settle();
    look();
    return changed;
}

bool Bench::cancel() {
    if (!holding()) return false;
    const bool changed = carrying_ || !same(setup_, before_);
    setup_ = before_;
    ids_ = idsBefore_;
    grip_ = Grip::None;
    carrying_ = new_ = false;
    chosen_ = std::clamp(chosen_, 0, int(setup_.pieces.size()) - 1);
    look();
    return changed;
}

// After every change: the run-up a trampoline wants, or no longer; and a step to go back to.
bool Bench::settle() {
    if (same(setup_, before_)) return false;
    Piece& run = setup_.pieces[0];
    if (run.kind == PieceKind::Run && usualRun(setup_) != usualRun(before_)) {
        const double others = setup_.length() - run.length;
        run.length = std::max(tumble::pieceSpec(run.kind).minLength, std::min(usualRun(setup_), std::floor(tumble::kMostLength - others)));
    }
    undo_.push_back(before_);
    look();   // (another piece may lie under the mouse now)
    return true;
}

bool Bench::length(int i, double metres) {
    Piece& p = setup_.pieces[size_t(i)];
    const PieceSpec& spec = tumble::pieceSpec(p.kind);
    if (spec.stepLength <= 0) return false;
    const double was = p.length, most = std::max(was, std::min(spec.maxLength, was + room(setup_)));
    double to = spec.minLength + spec.stepLength * std::round((metres - spec.minLength) / spec.stepLength);
    while (to > most + 1e-6) to -= spec.stepLength;
    p.length = std::max(to, spec.minLength);
    return p.length != was;
}

bool Bench::height(int i, double metres) {
    Piece& p = setup_.pieces[size_t(i)];
    const PieceSpec& spec = tumble::pieceSpec(p.kind);
    if (spec.stepHeight <= 0) return false;
    const double was = p.height;
    p.height = std::clamp(spec.minHeight + spec.stepHeight * std::round((metres - spec.minHeight) / spec.stepHeight), spec.minHeight, spec.maxHeight);
    return std::fabs(p.height - was) > 1e-6;
}

void Bench::choose(int i) { chosen_ = std::clamp(i, 0, int(setup_.pieces.size()) - 1); }

std::string Bench::noRoomIn(const Setup& s, PieceKind k) {
    if (int(s.pieces.size()) >= kMostPieces) return "That is as many pieces as a setup can have";
    if (room(s) + 1e-6 < tumble::pieceSpec(k).minLength) return "The hall is full: make something shorter first";
    return "";
}

bool Bench::add(PieceKind k, int before) {
    if (holding() || !noRoomIn(setup_, k).empty()) return false;
    before_ = setup_;
    const Piece p = fitting(k, room(setup_));
    chosen_ = std::max(1, std::min(before, int(setup_.pieces.size()) - 1));
    setup_.pieces.insert(setup_.pieces.begin() + chosen_, p);
    ids_.insert(ids_.begin() + chosen_, nextId_++);
    return settle();
}

bool Bench::remove(int i) {
    if (holding() || end(i)) return false;
    before_ = setup_;
    setup_.pieces.erase(setup_.pieces.begin() + i);
    ids_.erase(ids_.begin() + i);
    choose(chosen_);
    return settle();
}

bool Bench::stretch(int i, int steps) {
    if (holding()) return false;
    before_ = setup_;
    const Piece& p = setup_.pieces[size_t(i)];
    return length(i, p.length + steps * tumble::pieceSpec(p.kind).stepLength) && settle();
}

bool Bench::raise(int i, int steps) {
    if (holding()) return false;
    before_ = setup_;
    const Piece& p = setup_.pieces[size_t(i)];
    return height(i, p.height + steps * tumble::pieceSpec(p.kind).stepHeight) && settle();
}

bool Bench::undo() {
    if (holding() || undo_.empty()) return false;
    const Setup to = undo_.back();
    undo_.pop_back();
    setup_ = to;
    ids_.clear();
    for (size_t i = 0; i < to.pieces.size(); ++i) ids_.push_back(nextId_++);
    choose(chosen_);
    look();
    return true;
}
