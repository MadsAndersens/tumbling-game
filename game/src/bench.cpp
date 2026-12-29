#include "bench.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>

using tumble::Piece;
using tumble::PieceKind;
using tumble::PieceSpec;
using tumble::Setup;

namespace {
constexpr double kHighest = 1.2;      // m: the highest a piece can be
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

void Bench::place(Box floor, float top, const Box (&shelf)[kShelf], float unit) {
    floor_ = floor;
    top_ = top;
    unit_ = unit;
    std::copy(std::begin(shelf), std::end(shelf), shelf_);
    // (a setup from an older version or another player may be longer than the hall)
    along_ = floor.w / float(std::max(tumble::kMostLength, (holding() ? before_ : setup_).length()));
    up_ = (floor.y - top - 40 * unit) / float(kHighest);   // 40: the grip on top of the highest
    if (!holding()) look();
}

Bench::Box Bench::piece(int i) const {
    const Piece& p = setup_.pieces[size_t(i)];
    const float tall = std::max(float(p.height) * up_, 40 * unit_);
    return {x(setup_.start(i)), floor_.y - tall, float(p.length) * along_, tall};
}

Bench::Box Bench::lengthGrip(int i) const {
    const Piece& p = setup_.pieces[size_t(i)];
    const PieceSpec& spec = tumble::pieceSpec(p.kind);
    if (spec.maxLength <= spec.minLength) return {};
    const Box b = piece(i);
    return {b.x + b.w - 30 * unit_, b.y, 30 * unit_, b.h};
}

Bench::Box Bench::heightGrip(int i) const {
    const Piece& p = setup_.pieces[size_t(i)];
    const PieceSpec& spec = tumble::pieceSpec(p.kind);
    if (spec.maxHeight <= spec.minHeight) return {};
    const Box b = piece(i);
    return {b.x + b.w / 2 - 40 * unit_, b.y - 34 * unit_, 80 * unit_, 40 * unit_};
}

// What the mouse is on. The grips come before the pieces they stand on.
void Bench::look() {
    hover_ = Grip::None;
    at_ = -1;
    for (int i = 0; i < kShelf; ++i) if (shelf_[i].has(mx_, my_)) { hover_ = Grip::Shelf; at_ = i; return; }
    const int n = int(setup_.pieces.size());
    for (int i = 0; i < n; ++i) {
        if (lengthGrip(i).has(mx_, my_)) { hover_ = Grip::Length; at_ = i; return; }
        if (heightGrip(i).has(mx_, my_)) { hover_ = Grip::Height; at_ = i; return; }
    }
    for (int i = 0; i < n; ++i) {
        Box b = piece(i);
        b.h += 40 * unit_;   // with its name below it
        if (b.has(mx_, my_)) { hover_ = Grip::Piece; at_ = i; return; }
    }
}

bool Bench::press() {
    if (holding() || hover_ == Grip::None) return false;
    before_ = setup_;
    idsBefore_ = ids_;
    downX_ = mx_;
    downY_ = my_;
    grip_ = hover_;
    if (grip_ == Grip::Shelf) return false;
    chosen_ = at_;
    const Piece& p = setup_.pieces[size_t(at_)];
    if (grip_ == Grip::Length) was_ = p.length;
    if (grip_ == Grip::Height) was_ = p.height;
    return false;
}

bool Bench::move(float px, float py) {
    mx_ = px;
    my_ = py;
    if (!holding()) { look(); return false; }
    if (grip_ == Grip::Length) return length(chosen_, was_ + (mx_ - downX_) / along_);
    if (grip_ == Grip::Height) return height(chosen_, was_ - (my_ - downY_) / up_);
    if (carrying_) return show();
    if (std::hypot(mx_ - downX_, my_ - downY_) < 6 * unit_) return false;   // so far it is only a click
    if (grip_ == Grip::Shelf) {
        const PieceKind k = shelf(at_);
        if (!noRoomIn(before_, k).empty()) return false;
        held_ = fitting(k, room(before_));
        heldId_ = nextId_++;
        rest_ = before_;
        restIds_ = idsBefore_;
        offX_ = -float(held_.length) * along_ / 2;
        offY_ = float(held_.height) * up_ / 2;
    } else {
        if (end(chosen_)) return false;
        const Box b = piece(chosen_);
        held_ = setup_.pieces[size_t(chosen_)];
        heldId_ = ids_[size_t(chosen_)];
        rest_ = setup_;
        restIds_ = ids_;
        rest_.pieces.erase(rest_.pieces.begin() + chosen_);
        restIds_.erase(restIds_.begin() + chosen_);
        offX_ = b.x - downX_;
        offY_ = floor_.y - downY_;
    }
    carrying_ = true;
    return show();
}

Bench::Box Bench::carriedAt() const {
    const float tall = float(held_.height) * up_;
    return {mx_ + offX_, my_ + offY_ - tall, float(held_.length) * along_, tall};
}

// The others make room where the piece in his hand would go: at the joint nearest to the
// mouse, or for one that lay on the floor already, nearest to its front end.
bool Bench::show() {
    const Setup old = setup_;
    setup_ = rest_;
    ids_ = restIds_;
    chosen_ = -1;
    if (my_ >= top_) {
        const float want = grip_ == Grip::Shelf ? mx_ : mx_ + offX_;
        int best = 1;
        for (int i = 2; i < int(rest_.pieces.size()); ++i)
            if (std::fabs(x(rest_.start(i)) - want) < std::fabs(x(rest_.start(best)) - want)) best = i;
        setup_.pieces.insert(setup_.pieces.begin() + best, held_);
        ids_.insert(ids_.begin() + best, heldId_);
        chosen_ = best;
    }
    return !same(old, setup_);
}

bool Bench::release() {
    if (!holding()) return false;
    const bool click = grip_ == Grip::Shelf && !carrying_ && at_ >= 0;
    const int shelfAt = at_;
    grip_ = Grip::None;
    carrying_ = false;
    if (click) {   // without dragging it goes in front of the mat
        look();
        return add(shelf(shelfAt), int(setup_.pieces.size()) - 1);
    }
    if (chosen_ < 0) chosen_ = std::min(1, int(setup_.pieces.size()) - 1);
    const bool changed = settle();
    look();
    return changed;
}

bool Bench::cancel() {
    if (!holding()) return false;
    const bool changed = !same(setup_, before_);
    setup_ = before_;
    ids_ = idsBefore_;
    grip_ = Grip::None;
    carrying_ = false;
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

bool Bench::replace(const Setup& s) {
    if (holding()) return false;
    undo_.push_back(setup_);
    const std::string name = setup_.name;
    setup_ = s;
    setup_.name = name;
    ids_.clear();
    for (size_t i = 0; i < s.pieces.size(); ++i) ids_.push_back(nextId_++);
    choose(1);
    look();
    return true;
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
