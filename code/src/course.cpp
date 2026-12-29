// PassController over a freestyle setup: the front salto off the first trampoline and how
// the pass goes on from it, and the heights of the pieces.
#include <algorithm>
#include <cmath>
#include "tumble/skills.hpp"

namespace tumble {
namespace {
constexpr double kFaster = 0.5;        // the part of the way from there to the hands in which he comes up to speed [GUESS]
constexpr double kHurdleFoot = -0.744, kLungeFoot = -0.345;   // roundOffMotion(): the right foot comes down before the hurdle, and after it
constexpr double kHurdleWay = 6.1;     // m from there to his second hand, with the hurdle (from the same motion)
const char* kSaltos[] = {"", "Front", "Double front", "Triple front", "Quad front"};
}

Bed bedOf(const Setup& s, int piece) {
    const Piece& p = s.pieces[piece];
    const bool two = p.kind == PieceKind::DoubleMini;   // forwards he takes the flat part (film: once, in one contact)
    Bed b;
    b.x = s.start(piece) + p.length * (two ? 0.70 : 0.50);
    b.z = s.zAt(b.x);
    b.slope = two ? 0 : std::atan2(p.height - pieceSpec(p.kind).front, p.length);
    return b;
}

void PassController::setCourse(const Setup& s, double x0) {
    course_ = s;
    courseX_ = x0;
    onCourse_ = !s.pieces.empty();
}
double PassController::groundAt(double x) const { return onCourse_ ? course_.zAt(x - courseX_) : 0.0; }
int PassController::pieceAt(double x) const { return onCourse_ ? course_.at(x - courseX_) : -1; }

FrontSalto::Setting PassController::frontSetting(const Setup& s, double x0, int piece, const Athlete& a, double level) {
    FrontSalto::Setting f;
    f.bed = bedOf(s, piece);
    f.bed.x += x0;
    f.vx = 5.8 * runPace(a);
    const double next = x0 + s.start(piece + 1), len = piece + 1 < int(s.pieces.size()) ? s.pieces[piece + 1].length : 6;
    // Film: 3.5 m from the bed on the mat. On a track as near to its beginning as he comes, there has to be room behind him.
    if (piece + 1 < int(s.pieces.size()) && s.pieces[piece + 1].kind == PieceKind::Mat) { f.x0 = next + 1.6; f.x1 = next + 2.8; }
    else { f.x0 = next + 0.9; f.x1 = next + std::min(3.4, 0.40 * len); }
    const double by = level < 0.5 ? 0 : level < 1.5 ? 1 : 2;
    // (on film 5.9 up onto a plateau and 6.9 at a triple down onto the mat; the maintainer wants him higher than that)
    f.vz = 6.5 + 0.7 * able(a.strength, 0.2) - 0.1 * by;
    f.press = 1.2;
    f.spin = able(a.rotation, 0.86);
    f.clean = (by == 0 ? 1.2 : by == 1 ? 0.9 : 0.6) * able(a.technique, 0.75);
    f.saves = by < 2;
    return f;
}

// Where he comes down: for the next element, facing back down the pass, or on the right foot
// into a round-off (on the mat: to stand), facing along it.
FrontSalto::Goals PassController::frontGoals() {
    FrontSalto::Goals g;
    const auto from = [](const LandTarget& l) { return FrontSalto::Goal{l.pose, l.rate, l.q, l.comZ}; };
    LandTarget l;
    const SkillId was = variant_[0];
    frontBack_ = true;
    if (pass_[1] == SkillId::Landing) variant_[0] = SkillId::DoubleBackTuck;
    landAhead_ = aheadFor(1, front_.speed());
    if (landTarget(l)) g.back = from(l);
    landAhead_ = 0;
    if (pass_[1] == SkillId::Landing) {
        frontBack_ = false;
        variant_[0] = SkillId::HalfTwist;   // (as that one lands: facing along the pass)
        if (landTarget(l)) g.ahead = from(l);
    } else {
        // (with a step and a hurdle if there is room for his hands before the edge, or else at once)
        const double x = front_.com().x + front_.vcom().x * front_.left();
        const int on = pieceAt(x);
        double end = on < 0 ? 1e9 : courseX_ + course_.start(on);
        for (int i = std::max(0, on); i < int(course_.pieces.size()) && on >= 0 && std::fabs(course_.pieces[i].height - course_.pieces[on].height) < 0.05; ++i) end += course_.pieces[i].length;
        footDown_ = x + 0.25 + kHurdleWay + 0.2 < end ? kHurdleFoot : kLungeFoot;
        const MotionState m = roundOffMotion().at(footDown_);
        const double v = (sampleOf(footDown_ + 1e-3) - sampleOf(footDown_ - 1e-3)).x / 2e-3;
        roRate_ = std::clamp(front_.speed() / v, 0.3, 1.0);
        g.ahead.pose = m.a;
        for (int j = 1; j < kNumSeg; ++j) g.ahead.rate[j] = m.ad[j] * roRate_;
        g.ahead.q = m.q;
        g.ahead.comZ = sampleOf(footDown_).z;
    }
    variant_[0] = was;
    frontBack_ = false;
    g.back.comZ += landZ_;
    g.ahead.comZ += landZ_;
    return g;
}
// The round-off's centre of mass (m).
Vec3 PassController::sampleOf(double t) const {
    const MotionState m = roundOffMotion().at(t);
    return m.p + m.q.toMat() * sim_->body().aggregate(sim_->body().fk(m.a)).com;
}

void PassController::drive(const MotionState& m, double t, double dt) {
    sim_->setTime(t - dt);
    sim_->motor().setPose(m.a, m.ad, t);
    sim_->stepKinematic(dt, m.p, m.v, m.q, m.w);
}

void PassController::frontStart() {
    int piece = 0;
    while (piece < int(course_.pieces.size()) && course_.pieces[piece].kind != PieceKind::MiniTramp && course_.pieces[piece].kind != PieceKind::DoubleMini) ++piece;
    if (!onCourse_ || piece == int(course_.pieces.size())) return;
    const auto s = frontSetting(course_, courseX_, piece, athlete, pd("level", 1));
    landZ_ = groundAt(0.5 * (s.x0 + s.x1));
    const auto next = course_.pieces.begin() + std::min(piece + 1, int(course_.pieces.size()) - 1);
    frontMat_ = next->kind == PieceKind::Mat;
    fronting_ = true;
    front_.begin(sim_->body(), s, {});
    front_.aim(frontGoals());
    front_.begin(sim_->body(), s, frontGoals());
    front_.hold(held_);
    drive(front_.state(), 0.0, 1e-4);
    const auto k = sim_->kinematics();
    prevAxis_ = k.origin[Head] - k.origin[Pelvis];
    theta_ = std::atan2(prevAxis_.x, prevAxis_.z);
    psi_ = 0;
    SkillReport r;
    r.id = SkillId::FrontSalto;
    r.style = styleNow();
    r.free = true;
    r.xStart = front_.com().x;
    reports_.push_back(r);
    phase_ = Phase::FeetContact;
    tPhase_ = tContactStart_ = 0;
}

bool PassController::punch(double quality) {
    if (!fronting_ || front_.t() > FrontSalto::kLatePress) return false;
    front_.press(quality);
    return true;
}
double PassController::toBed() const { return fronting_ ? -front_.t() : 9; }

void PassController::frontStep(double dt) {
    dt = std::min(dt, std::max(1e-6, front_.left()));   // (to the very moment he is down)
    const double t = sim_->state().t + dt;
    auto& r = reports_.back();
    if (front_.settles(dt)) {
        r.came = front_.came();
        if (front_.backward() && !front_.falls() && r.came != 0 && !frontMat_) {   // as out of any double: a high whip, or forced into a handspring
            exitIdx_ = 0; exitKind_ = r.came;
            if (pass_.size() == 2) {   // (a short track, and he was going to stand on it: he still ends with a landing)
                pass_.push_back(SkillId::Landing); variant_.push_back(SkillId::Landing);
                free_.push_back(0); params_.emplace_back(); overrides_.emplace_back();
            }
            pass_[1] = variant_[1] = r.came > 0 ? SkillId::BackHandspring : SkillId::Whip;
            free_[1] = 0;
            for (int i = 1; i < int(pass_.size()); ++i) params_[i] = buildParams(i, overrides_[i]);
        }
        if (!front_.backward() && !frontMat_) {   // he comes down running: nothing else but a round-off fits
            const auto put = [](auto& v, const auto& x) { v.insert(v.begin() + 1, x); };
            put(pass_, SkillId::RoundOff); put(variant_, SkillId::RoundOff); put(free_, char(0)); put(params_, Params{}); put(overrides_, Params{});
            params_[1] = buildParams(1, {});
        }
        if (front_.falls() && front_.backward()) {   // the same falls as out of any salto
            fly_.fall = r.came;
            fallOver_ = r.came > 0;
            if (!frontMat_) {
                for (auto* v : {&pass_, &variant_}) { v->resize(2); (*v)[1] = SkillId::Landing; }
                free_.resize(2); params_.resize(2); overrides_.resize(2);
                free_[1] = 0;
                overrides_[1].clear();
                params_[1] = buildParams(1, {});
                sim_->setOnLandingMat(true);
            }
        }
        // (on the mat he comes down leaning and has to step for it; a fall, a whip and the
        // round-off begin as they always do. Facing forward there is no fall to play: a big
        // step, or on into the round-off all the same.)
        const double off = !frontMat_ || fly_.fall ? 0 : r.came * (front_.falls() ? 0.33 : 0.20);
        flyShort_ = -off;
        front_.lead(frontGoals(), off);
    }
    const bool bed = front_.onBed();
    front_.step(dt);
    drive(front_.state(), t, dt);
    updateAngles();
    psi_ = front_.twisted() * 2 * kPi;
    if (bed && !front_.onBed()) {
        r.tTakeoff = t; r.contactTime = t;
        r.vTakeoff = front_.vcom();
        r.LTakeoff = sim_->state().L;
        r.comTakeoff = front_.com().z;
        thetaTakeoff_ = front_.leaves();   // (his trunk is much further over already)
        psiTakeoff_ = 0;
        phase_ = Phase::Flight;
        tPhase_ = t;
    }
    if (bed) return;
    r.peakCom = std::max(r.peakCom, front_.com().z);
    r.shape = front_.used();
    if (!front_.done()) return;
    // he is down
    fronting_ = false;
    frontBack_ = front_.backward();
    tLastContact_ = t;
    sim_->shift({0, 0, -landZ_});
    lift_ = landZ_;
    if (pass_[1] != SkillId::RoundOff) {
        variant_[0] = frontBack_ ? SkillId::DoubleBackTuck : SkillId::HalfTwist;   // (that is what the next one's clip goes by; the report has what it was)
        onFlightLanded();
        return;
    }
    r.flightTime = t - r.tTakeoff;
    r.somersault = (theta_ - thetaTakeoff_) / (2 * kPi);
    r.twist = 0.5 * front_.halves();
    r.vLandVert = front_.vcom().z; r.vLandHoriz = front_.vcom().x;
    // Out of a front salto without a half: down on the right foot, and on into the hurdle of
    // the round-off as after the run. Its movement is the same; he only comes up to its speed.
    cur_ = 1;
    SkillReport n;
    n.id = SkillId::RoundOff;
    n.style = styleNow();
    n.tStart = t; n.xStart = front_.com().x;
    reports_.push_back(n);
    playing_ = true;
    playRate_ = 0.85;
    playIn_ = -footDown_ / (0.5 * kFaster * roRate_ + (1 - 0.5 * kFaster) * playRate_);   // s until the hands are down
    playT0_ = t + playIn_;
    playX_ = front_.com().x - sampleOf(footDown_).x;
    playFall_ = front_.vcom().z - roRate_ * (sampleOf(footDown_ + 1e-3) - sampleOf(footDown_ - 1e-3)).z / 2e-3;
    playSide_ = front_.com().y - sampleOf(footDown_).y;
    phase_ = Phase::HandContact;
    tPhase_ = tContactStart_ = t;
    hold_ = Hold::None; armWay_.clear(); clipPhase_ = -1; kin_ = false;
}

// ... from there to the hands: faster and faster, and his fall caught by the leg he lands on.
void PassController::playInStep(double dt) {
    const double t = sim_->state().t + dt, since = t - (playT0_ - playIn_);
    const auto at = [&](double s) {
        const double Tf = kFaster * playIn_, u = std::clamp(s / Tf, 0.0, 1.0), up = playRate_ - roRate_;
        const double mt = footDown_ + roRate_ * std::min(s, Tf) + Tf * up * (u * u * u - 0.5 * u * u * u * u) + playRate_ * std::max(0.0, s - Tf), rate = roRate_ + up * u * u * (3 - 2 * u);
        MotionState m = roundOffMotion().at(mt);
        m.v = m.v * rate; m.w = m.w * rate;
        for (int j = 1; j < kNumSeg; ++j) m.ad[j] = m.ad[j] * rate;
        constexpr double kCatch = 0.24;   // s he takes to catch the fall [GUESS]
        const double c = std::min(1.0, s / kCatch);
        const Vec3 by{0, 0, playFall_ * kCatch * c * (1 - c) * (1 - c)};
        const double side = playSide_ * (1 - u * u * (3 - 2 * u));
        if (by.z < 0) m.a = footStays(sim_->body(), m.a, m.q, by, 1);
        m.p += by + Vec3{playX_, side, 0};
        m.v += Vec3{0, 0, c < 1 ? playFall_ * (1 - c) * (1 - 3 * c) : 0};
        return m;
    };
    MotionState m = at(since);
    const double h = 1e-4;
    const MotionState b = at(since + h), a = at(std::max(0.0, since - h));
    for (int j = 1; j < kNumSeg; ++j) m.ad[j] = (b.a[j] - a.a[j]) / (since > h ? 2 * h : since + h);
    drive(m, t, dt);
    updateAngles();
}

// Out of tumbling he takes a trampoline backwards. On film it is always the flat part of a
// double mini, in one contact of 0.15 to 0.24 s, and then 1.31 to 1.52 s in the air.
int PassController::trampolineAt(double x) const {
    const int i = pieceAt(x);
    if (i < 0) return -1;
    const PieceKind k = course_.pieces[i].kind;
    return k == PieceKind::MiniTramp || (k == PieceKind::DoubleMini && x - courseX_ > course_.start(i) + kDoubleSlope * course_.pieces[i].length - 0.1) ? i : -1;
}

void PassController::onTrampoline() {
    bed_ = onCourse_ && cur_ > 0 && !inRollout_ && id() != SkillId::Landing ? trampolineAt(reports_.back().xStart + kFeetAhead) : -1;
    if (bed_ >= 0) bedGives(params_[cur_]);
}

// What a trampoline does that a track does not, as parameters of the element that takes off from it.
void PassController::bedGives(Params& q) const {
    q["feetMost"] = 0.21;      // s
    q["airStay"] = 1.0;        // (trampoline.clip has its own time already)
    q["overStay"] = 0.20;
    const bool mini = course_.pieces[bed_].kind == PieceKind::MiniTramp;
    q["sinkSome"] = mini ? 0.16 : 0.30;   // m the bed gives [GUESS: a trampoline gives more than the air track; the small one stands low]
    q["sinkMost"] = mini ? 0.18 : 0.38;
    q["sinkPace"] = mini ? 2.8 : 1.4;
    q["airTurn"] = 1.0;        // (film: triples with one and two twists off it: he turns as from the track)
    q["tuckPullT"] = 1.2;
    q["shapeT"] = 1.25;
    q["tuckEaseT"] = 1.46;
}

// It throws him up more than any track does, and the way he goes along is what is left to the
// middle of the next piece. How well he hits it (`o`) counts as in any takeoff.
void PassController::offTrampoline(const Takeoff& o, double& vx, double& vz) const {
    const double in = std::clamp((vxArrive_ - 3.6) / 2.4, 0.0, 1.0);   // (a faster pass gives more)
    vz = (7.6 + 0.55 * able(athlete.strength, 0.2) + 0.45 * in) * o.keep * (1 - 0.08 * o.late - 0.06 * o.early);
    const double from = reports_.back().xStart + 0.35, T = 2 * vz / 9.81;
    double to = from + 3.3;
    if (bed_ + 1 < int(course_.pieces.size())) {
        const double next = courseX_ + course_.start(bed_ + 1), len = course_.pieces[bed_ + 1].length;
        to = std::clamp(to, next + 0.9, next + std::max(1.0, len - 2.2));
    }
    vx = std::clamp((to - from) / T, 1.4, 3.4) * (1 + 0.25 * o.late - 0.12 * o.early);   // (late: long and low)
}

// Is there a trampoline still to come, further along the pass than x?
bool PassController::trampolineAhead(double x) const {
    for (int i = 0; onCourse_ && i < int(course_.pieces.size()); ++i) {
        const PieceKind k = course_.pieces[i].kind;
        if ((k == PieceKind::MiniTramp || k == PieceKind::DoubleMini) && courseX_ + course_.start(i) > x) return true;
    }
    return false;
}

// A salto that comes down near a trampoline goes for its bed: he takes off longer or shorter, up
// to nearly half, and what counts as his speed stays the same (`pace_`). Farther away he goes as far
// as he goes. liftStep() does the rest in the air.
void PassController::ontoTrampoline(double& vx, double vz) {
    toBed_ = -1;
    if (!onCourse_) return;
    const double from = reports_.back().xStart + kFeetAhead, T = 2 * vz / 9.81, lands = from + vx * T;
    for (int i = 0; i < int(course_.pieces.size()); ++i) {
        const Piece& p = course_.pieces[i];
        const double at = courseX_ + course_.start(i);
        if (i == bed_ || at + 0.5 * p.length < from) continue;
        double a, b;
        if (p.kind == PieceKind::MiniTramp) a = b = courseX_ + bedOf(course_, i).x;
        else if (p.kind == PieceKind::DoubleMini) { a = at + kDoubleSlope * p.length + 0.15; b = at + p.length - 0.85; }
        else continue;
        const double f = (std::clamp(lands, a, b) - from) / (lands - from);
        if (f > 0.62 && f < 1.5) { vx *= f; pace_ *= f; toBed_ = i; }   // [GUESS: as much as still looks like the same salto]
        return;
    }
}

// Does he come down on a bed out of this flight?
bool PassController::ontoBed() const {
    if (!onCourse_ || fronting_) return false;
    return trampolineAt(edgeAt_ != 0 ? edgeAt_ : feetTo_) >= 0;
}

// The whips before a trampoline are a little longer or shorter, as those before the end mat are,
// so that he comes down on the flat of its bed; and his feet stay off the edge between two pieces.
void PassController::aimOnCourse() {
    if (!onCourse_ || inRollout_) return;
    aim_ = Aim{};
    const double x = reports_.back().xStart, v = std::max(vxArrive_, speedCarried());
    for (int i = std::max(0, pieceAt(x + 1.0)); i < int(course_.pieces.size()); ++i) {
        const Piece& p = course_.pieces[i];
        if (p.kind != PieceKind::MiniTramp && p.kind != PieceKind::DoubleMini && p.kind != PieceKind::Mat) continue;
        const double at = courseX_ + course_.start(i);
        double a, b;
        if (p.kind == PieceKind::Mat) { a = at - 2.7; b = at - 1.1; }
        else if (p.kind == PieceKind::MiniTramp) a = b = at + 0.5 * p.length - kFeetAhead;
        else { a = at + (kDoubleSlope + 0.10) * p.length - kFeetAhead; b = at + 0.60 * p.length - kFeetAhead; }   // (film: just past the bend)
        const auto each = [&](double v) { return whipReach(std::clamp(v, 4.5, 7.2), 1.82, false); };
        if (b < x + 0.6 * each(v + 0.3) && p.kind != PieceKind::Mat) continue;   // (too near for this one: he goes over it)
        // (every whip is a little faster and longer than the one before)
        int n = 1;
        double at1 = x + each(v + 0.3), fast = v + 0.3;
        const double mid = 0.5 * (a + b);
        while (at1 < mid) {
            fast += std::max(0.0, 0.1 * (9.3 - fast));   // (as he gathers speed on the track, fitted)
            const double more = each(fast);
            if (at1 + 0.5 * more > mid) break;
            at1 += more; ++n;
        }
        aim_ = {cur_ + n, a, b, 0.45};
        return;
    }
}

// How much further on (m, or less far: negative) his feet have to come down than at x, not to
// be on the edge between two pieces of different heights.
double PassController::offEdge(double x) const {
    if (!onCourse_ || inRollout_) return 0;
    for (int i = 1; i < int(course_.pieces.size()); ++i) {
        const double at = courseX_ + course_.start(i), before = at - 0.30, behind = at + 0.45;
        if (x <= before || x >= behind || std::fabs(course_.zAt(at - courseX_ - 0.01) - course_.zAt(at - courseX_ + 0.01)) < 0.05) continue;
        return x - before < 0.4 * (behind - x) ? before - x : behind - x;
    }
    return 0;
}

// How high he stands: the pieces he goes over are not all as high as the track. The engine
// tumbles on level ground at z = 0; lift() is how high that is now. A drop is spread over the
// flight so that he falls further with a little more weight, and lands harder for it; up to a
// higher piece he leaves the floor faster. [Our own way of doing it: the clips stay as they are.]
void PassController::liftStep(double dt) {
    if (!onCourse_) return;
    const double t = sim_->state().t, was = lift_;
    if (fronting_) { fallV_ = -front_.vcom().z; return bedHolds(!front_.onBed()); }
    const bool air = !finished_ && (phase_ == Phase::Flight || phase_ == Phase::Flight1);
    if (air && !liftAir_) {
        const double T = std::max(0.1, timeToLanding() - (playing_ ? 0.05 : 0.0));   // (the round-off ends a little after his feet are down)
        liftFrom_ = lift_; liftT0_ = t; liftT_ = T;
        liftTo_ = groundAt(sim_->state().com.x + sim_->state().vcom.x * T + 0.4);
    }
    if (!air && liftAir_) {   // down: what is left of the fall goes into the floor
        const double u = std::clamp((t - liftT0_) / liftT_, 0.0, 1.0), d = liftTo_ - liftFrom_;
        liftDown_ = t;
        toBed_ = -1;
        liftV_ = d < 0 ? 2 * d * u / liftT_ : 0;
        liftOff_ = lift_ - liftTo_;
    }
    liftAir_ = air;
    // His feet would come down on the edge between two pieces: he goes a little less far, or further.
    if (air && phase_ == Phase::Flight) {
        const double left = std::max(0.08, liftT0_ + liftT_ - t);
        LandTarget l;
        double ahead = kFeetAhead;
        if (landTarget(l)) {
            const auto f = sim_->body().fk(l.pose);
            const Quat q = Quat::fromAxisAngle({0, 1, 0}, -flyShort_) * l.q;
            ahead = (q.toMat() * (0.5 * (f.o[FootL] + f.o[FootR]) - sim_->body().aggregate(f).com)).x + 0.05;
        }
        const double feet = feetTo_ = sim_->state().com.x + sim_->state().vcom.x * left + ahead, none = 9;
        // (to the side whose height he is falling to)
        const auto good = [&](double x) { return offEdge(x) == 0 && std::fabs(groundAt(x) - liftTo_) < 0.05; };
        double by = none;
        if (edgeAt_ == 0 && toBed_ < 0 && trampolineAt(feet) < 0 && !good(feet))
            for (double d = 0.05; d < 0.9 && by == none; d += 0.05) by = good(feet + d) ? d : good(feet - d) ? -d : none;
        if (by != none) edgeAt_ = feet + by;
        const int bed = toBed_ >= 0 ? toBed_ : trampolineAt(feet);   // down on the middle of a mini-tramp's short bed, and off the pads at the ends of a double mini's
        if (edgeAt_ == 0 && bed >= 0) {
            const double at = courseX_ + course_.start(bed), len = course_.pieces[bed].length;
            const double to = course_.pieces[bed].kind == PieceKind::MiniTramp ? courseX_ + bedOf(course_, bed).x
                                                                              : std::clamp(feet, at + kDoubleSlope * len + 0.35, at + len - 0.75);
            if (to != feet) edgeAt_ = to;
        }
        if (edgeAt_ != 0 && t < liftT0_ + liftT_) {
            driftV_ += dt * (6 * std::clamp(edgeAt_ - feet, -0.6, 0.6) / (left * left) - 4 * driftV_ / left);
            sim_->shift({driftV_ * dt, 0, 0});
        }
    } else { edgeAt_ = driftV_ = 0; feetTo_ = kNowhere; }
    if (air) {
        const double u = std::clamp((t - liftT0_) / liftT_, 0.0, 1.0), d = liftTo_ - liftFrom_;
        lift_ = liftFrom_ + d * (d < 0 ? u * u : 1 - (1 - u) * (1 - u));
    } else if (liftDown_ >= 0) {
        const double D = 0.14, u = std::min(1.0, (t - liftDown_) / D);
        lift_ = liftTo_ + liftOff_ * (1 - u * u * (3 - 2 * u)) + liftV_ * D * u * (1 - u) * (1 - u);
    }
    bedHolds(air);
    if (air) fallV_ = -sim_->state().vcom.z - (lift_ - was) / dt;
    matGives(air);
}

// The mat at the end is soft foam: on film (24 a second) he is in it to the knees about 0.1 s
// after his feet touch it, deepest at 0.12 to 0.20 s, and out of the hollow 0.4 to 0.5 s after.
// The engine lands him on its firm mat; here he goes down with that surface, all of him. It
// starts and ends without a jerk, so his feet and hips go on down as the clip slows them.
void PassController::matGives(bool air) {
    const double t = sim_->state().t;
    if (matT0_ < 0) {
        const int i = pieceAt(sim_->state().com.x);
        if (air || i < 0 || course_.pieces[i].kind != PieceKind::Mat || (id() != SkillId::Landing && !finished_)) return;
        matT0_ = t;
        const double most = matMost(course_.pieces[i]);
        matDeep_ = std::clamp(0.08 * fallV_, 0.10, most) * (falling_ || landHands_ ? 0.6 : 1.0);   // (on his hands or his back more of the mat carries him)
    }
    constexpr double kIn = 0.20, kOut = 0.55, kStays = 0.30;   // s, s, and the part of it he still stands in [GUESS]
    const double u = std::min(1.0, (t - matT0_) / kIn), v = std::clamp((t - matT0_ - kIn) / kOut, 0.0, 1.0);
    matSunk_ = matDeep_ * u * u * (6 - 8 * u + 3 * u * u) * (1 - (1 - kStays) * v * v * (3 - 2 * v));
}

// A bed gives only so far: what the engine sinks him deeper than that, he is held up. (His feet
// went right through a mini-tramp.) The first part of the way down stays as it is.
void PassController::bedHolds(bool air) {
    const auto k = sim_->kinematics();
    const double feet = 0.5 * (k.origin[FootL].x + k.origin[FootR].x);
    const bool lands = !air && holdBed_ < 0 && phase_ == Phase::FeetContact;
    if (lands) holdBed_ = trampolineAt(feet);
    bedHold_ = 0;
    if (holdBed_ < 0) return;
    const Bed b = bedOf(course_, holdBed_);
    const bool mini = course_.pieces[holdBed_].kind == PieceKind::MiniTramp;
    const double easy = 0.10, most = mini ? 0.30 : 0.36;   // m [GUESS: the small one stands 0.35 to 0.75 m high]
    double deep = 0;
    const auto& cps = sim_->body().contacts();
    for (size_t i = 0; i < cps.size(); ++i)
        if (cps[i].seg == FootL || cps[i].seg == FootR) deep = std::max(deep, b.z + std::tan(b.slope) * (k.cp[i].x - courseX_ - b.x) - (k.cp[i].z + lift_));
    if (lands) holdFrom_ = deep;   // (on the sloping bed his toes are in it a little already)
    if (!fronting_ && deep > holdFrom_) {   // (evenly all the way down and up, or he is lifted with a jerk at the bottom)
        const double soft = 0.06, share = mini ? 0.44 : 0.4, full = mini ? 0.24 : 0.24;
        const double down = deep - holdFrom_, held = share * (down - soft * (1 - std::exp(-down / soft))), in = deep - held - full;
        bedHold_ = held + (in > 0 ? in - (most - full) * (1 - std::exp(-in / (most - full))) : 0.0);
    } else if (fronting_ && deep > easy) bedHold_ = deep - easy - (most - easy) * (1 - std::exp(-(deep - easy) / (most - easy)));
    else if (air && deep <= easy) holdBed_ = -1;
}

PassController::Air PassController::frontAir() const {
    Air a;
    if (front_.onBed()) return a;
    a.salto = true;
    a.shape = front_.shape();
    a.out = front_.shape() == Shape::Open;
    a.again = !front_.settled();
    a.twisting = front_.twisting();
    a.som = front_.turned();
    a.twist = front_.twisted();
    a.twistTo = a.twistMost = 0.5 * front_.halves();
    a.spin = front_.spin();
    int n;
    front_.letGo(n, a.came, a.falls);
    a.landsAs = SkillId::FrontSalto;
    a.kickOut = front_.toBest();
    a.left = front_.left();
    a.falls &= front_.backward();   // (facing forward he saves it)
    a.name = frontName(n, front_.halves(), front_.used());
    return a;
}

std::string frontName(int somersaults, int halves, Shape s) {
    std::string n = kSaltos[std::clamp(somersaults, 1, 4)];
    if (s == Shape::Tuck) n += " tuck";
    if (s == Shape::Pike) n += " pike";
    if (s == Shape::Tight && somersaults > 1) n += " straight";
    if (halves == 1) n += " with a half";
    else if (halves == 2) n += " with a full";
    else if (halves % 2) n += " with " + std::to_string(halves / 2) + " 1/2 twists";
    else if (halves > 0) n += " with " + std::to_string(halves / 2) + " twists";
    return n;
}

}  // namespace tumble
