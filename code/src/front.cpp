#include "tumble/front.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>
#include "tumble/skills.hpp"

namespace tumble {
namespace {

constexpr double kG = 9.81;
constexpr double kLock = 0.24;         // s before he is down from which on he goes to the landing pose [GUESS]
constexpr double kDeg = kPi / 180;

double wrapPi(double a) { return std::remainder(a, 2 * kPi); }
double smooth(double u) { u = std::clamp(u, 0.0, 1.0); return u * u * (3 - 2 * u); }
Vec3 mul(const Mat3& R, const Vec3& v) { return R * v; }

// From x0, going at v0, to x1 at v1 in the time T; `out` gets the speed.
template <class V> V way(const V& x0, const V& v0, const V& x1, const V& v1, double T, double t, V* out = nullptr) {
    const double u = std::clamp(t / T, 0.0, 1.0), u2 = u * u, u3 = u2 * u;
    if (out) *out = (x1 - x0) * ((6 * u - 6 * u2) / T) + v0 * (1 - 4 * u + 3 * u2) + v1 * (3 * u2 - 2 * u);
    return x0 + (x1 - x0) * (3 * u2 - 2 * u3) + v0 * (T * (u - 2 * u2 + u3)) + v1 * (T * (u3 - u2));
}

struct Turned { double som = 0, lean = 0, twist = 0; };
Turned split(const Quat& q) {          // as in skills.cpp: somersault, side lean, twist
    const Mat3 R = q.toMat();
    const Vec3 a = R.col(2);
    Turned t;
    t.som = std::atan2(a.x, a.z);
    t.lean = -std::asin(std::clamp(a.y, -1.0, 1.0));
    const Mat3 S = (Quat::fromAxisAngle({0, 1, 0}, t.som) * Quat::fromAxisAngle({1, 0, 0}, t.lean)).toMat();
    t.twist = std::atan2(dot(S.col(1), R.col(0)), dot(S.col(0), R.col(0)));
    return t;
}

void both(Pose& p, int l, const Vec3& v) { p[l] = v; p[l + 3] = v; }
Vec3 ball(const Body& b, int side) {
    for (const auto& c : b.contacts()) if (c.seg == (side ? FootR : FootL) && c.name.rfind("ball", 0) == 0) return c.local;
    return {};
}

// The body on the bed at some moments of the contact. Traced as tools/make_bed_clip.py says, from
// two takeoffs off a mini-tramp seen from the side at 25 pictures a second (there about 0.24 s on
// the bed). The feet are out of sight in the bed. [foot: GUESS]
struct Key { double u, spine, neck, shoulder, abd, elbow, hip, knee, foot; };   // deg; foot: how the sole points, toes down +
constexpr Key kKeys[] = {
    {0.00, 14, -6, 82, 14, 32, 82, 38, -14},     // sat down behind his feet, which are far in front, the arms coming up from below
    {0.25, 5, -1, 97, 13, 52, 72, 60, -18},
    {0.50, 0, 8, 126, 12, 46, 44, 52, -12},      // deepest: the trunk upright, the hands before and over his head
    {0.75, 4, 19, 135, 12, 20, 26, 28, 8},
    {1.00, 11, 28, 128, 12, 4, 20, 9, 40},       // off over the toes in one long line, chin down, the arms up in front of him
};
// ... and in the first moments after it: his legs stay long behind him and swing up over him, before
// he goes into any shape (t: s since his feet left the bed)
struct Trail { double t, spine, neck, shoulder, elbow, hip, knee; };
constexpr Trail kTrail[] = {
    {0.00, 11, 28, 128, 4, 20, 9}, {0.04, 16, 33, 118, 4, 22, 10}, {0.08, 21, 35, 104, 4, 20, 12},
    {0.12, 25, 32, 86, 5, 14, 11}, {0.17, 27, 22, 66, 6, 6, 8}, {0.25, 14, 10, 52, 10, 0, 8},
};
Pose trailing(double t) {
    int i = 0;
    while (i < int(std::size(kTrail)) - 2 && t > kTrail[i + 1].t) ++i;
    const Trail &a = kTrail[i], &b = kTrail[i + 1];
    const double u = std::clamp((t - a.t) / (b.t - a.t), 0.0, 1.0);
    auto val = [&](double Trail::*m) { return (a.*m + (b.*m - a.*m) * u) * kDeg; };
    Pose p;
    p[Lumbar] = {0.5 * val(&Trail::spine), 0, 0}; p[Thoracic] = {0.5 * val(&Trail::spine), 0, 0}; p[Neck] = {val(&Trail::neck), 0, 0};
    both(p, ShoulderL, {val(&Trail::shoulder), 12 * kDeg, 0});
    both(p, ElbowL, {val(&Trail::elbow), 0, kForearmNeutral});
    both(p, HipL, {val(&Trail::hip), 0, 0});
    both(p, KneeL, {val(&Trail::knee), 0, 0});
    both(p, AnkleL, {40 * kDeg, 0, 0});
    return p;
}
// How much of that is left, by the shape he goes for: into a tuck he pulls soon after.
double trails(Shape s, double t) {
    const double from = s == Shape::Tuck || s == Shape::Pike ? 0.05 : 0.10, over = s == Shape::Tuck || s == Shape::Pike ? 0.11 : 0.15;
    return 1 - smooth((t - from) / over);
}
Pose keyed(double u, double& foot, double hip = -1) {
    constexpr int n = int(sizeof kKeys / sizeof kKeys[0]);
    auto val = [&](double Key::*m) {
        int i = 0;
        while (i < n - 2 && u > kKeys[i + 1].u) ++i;
        auto slope = [&](int k) {
            const int a = std::max(0, k - 1), b = std::min(n - 1, k + 1);
            return (kKeys[b].*m - kKeys[a].*m) / (kKeys[b].u - kKeys[a].u);
        };
        return way(kKeys[i].*m, slope(i), kKeys[i + 1].*m, slope(i + 1), kKeys[i + 1].u - kKeys[i].u, u - kKeys[i].u) * kDeg;
    };
    Pose p;
    const double s = val(&Key::spine);
    p[Lumbar] = {0.6 * s, 0, 0}; p[Thoracic] = {0.4 * s, 0, 0}; p[Neck] = {val(&Key::neck), 0, 0};
    both(p, ShoulderL, {val(&Key::shoulder), val(&Key::abd), 0});
    both(p, ElbowL, {val(&Key::elbow), 0, kForearmNeutral});
    both(p, HipL, {hip >= 0 ? hip : val(&Key::hip), 0, 0});
    both(p, KneeL, {val(&Key::knee), 0, 0});
    foot = val(&Key::foot);
    return p;
}
void setSole(Pose& p, double pitch, double foot) { both(p, AnkleL, {foot - pitch + p[HipL].x - p[KneeL].x, 0, 0}); }

struct At { Vec3 com, ball; };         // with the pelvis at the origin, turned over by `pitch`
At placed(const Body& b, const Pose& p, double pitch) {
    const auto f = b.fk(p);
    const Mat3 R = Quat::fromAxisAngle({0, 1, 0}, pitch).toMat();
    return {R * b.aggregate(f).com, R * (f.o[FootL] + f.R[FootL] * ball(b, 0))};
}
constexpr double kPitch0 = -5 * kDeg, kTurn0 = 1.5;   // how he comes down on it, and how fast he turns then (rad/s) [traced as above]

// How fast he turns in a shape at his best (rad/s). [GUESS: on film 2.1 to 2.5 a second
// tucked for a triple; the maintainer wants more, enough for four off a mini-tramp]
constexpr double kCatchUp = 0.38;   // somersaults a second more, in the first 0.3 s off the bed [GUESS]
double shapeSpin(Shape s, double since, double air) {
    switch (s) {
        // (a little faster at first: he goes into it taller than he used to, and is as far round soon after)
        case Shape::Tuck: return 2 * kPi * (2.56 + 0.16 * smooth((since - 0.1) / 0.6) + kCatchUp * (1 - smooth((air - 0.12) / 0.23)));
        case Shape::Pike: return 2 * kPi * (1.96 + 0.5 * kCatchUp * (1 - smooth((air - 0.12) / 0.25)));
        case Shape::Tight: return 2 * kPi * 1.62;
        default: return 0;
    }
}
double pace(Shape s) { return s == Shape::Open ? 15 : s == Shape::Tight ? 14 : 17; }   // how quick he gets into it (1/s) [GUESS]
constexpr double kTwistFast = 20;      // rad/s with Shift held, laid out [GUESS: about as fast as our saltos backwards] ...
constexpr double kTwistTight = 12.2;   // ... straight and tight, as backwards (skills.cpp: twistTight) ...
constexpr double kTwistTuck = 14.5;    // ... and tucked, as backwards (skills.cpp: twistTuck)
constexpr double kTuckSpin = 1.63;     // somersaults a second meanwhile, a good deal more open than in a ball [GUESS]
constexpr double kTwistMost = 26;      // the fastest he gets to finish one in time
constexpr double kStraightMost = 1.9;  // somersaults a second at most in a straight triple [GUESS]
constexpr double kThreeFrom = 0.62, kThreeSure = 0.86;   // s he holds a tight straight: up to here he opens for two, from there on he goes round three times [GUESS]
constexpr double kTap = 0.15;          // s: Shift let go sooner is a tap

Pose wrappedIn(Pose p, double w) {     // the arms across the chest for a twist
    for (int side = 0; side < 2; ++side) {
        const int sh = side ? ShoulderR : ShoulderL;
        p[sh] = p[sh] * (1 - w) + Vec3{0.45, 0.10, -0.55} * w;
        p[sh + 1] = p[sh + 1] * (1 - w) + Vec3{1.9, 0, kForearmNeutral} * w;
    }
    return p;
}

// Twisting in the tuck he is only half as tucked: the hips more open and the arms in on his
// chest, as backwards (the filmed full-full: clips/full_full_tuck.clip, 0.45 into its flight).
Pose tuckedTwist() {
    Pose p;
    p[Lumbar] = {12.8 * kDeg, 0, 0}; p[Thoracic] = {15.4 * kDeg, 0, 0}; p[Neck] = {-1.1 * kDeg, 0, 0};
    both(p, ShoulderL, {18.3 * kDeg, 29.2 * kDeg, -46.3 * kDeg});
    both(p, ElbowL, {133 * kDeg, 0, -80 * kDeg});
    both(p, HipL, {39.7 * kDeg, -2.9 * kDeg, 0});
    both(p, KneeL, {84.8 * kDeg, 0, 0});
    both(p, AnkleL, {48 * kDeg, 0, 0});
    return p;
}

// The leg from the hip: the ankle's place next to the pelvis.
Vec3 ankleAt(const Body& b, const Pose& a, int side) {
    const int hip = side ? HipR : HipL;
    const auto& s = b.segments();
    return s[hip].jointPos + mul(Body::jointRotation(hip, a[hip]), s[hip + 1].jointPos + mul(Body::jointRotation(hip + 1, a[hip + 1]), s[hip + 2].jointPos));
}

}  // namespace

Pose footStays(const Body& body, const Pose& a, const Quat& q, const Vec3& by, int side) {
    const int hip = side ? HipR : HipL;
    const Vec3 to = ankleAt(body, a, side) - q.toMat().transpose() * by;
    Pose p = a;
    for (int i = 0; i < 12; ++i) {
        const Vec3 e = to - ankleAt(body, p, side);
        if (std::fabs(e.x) + std::fabs(e.z) < 1e-9) break;
        Pose h = p, k = p;
        h[hip].x += 1e-5; k[hip + 1].x += 1e-5;
        const Vec3 at = ankleAt(body, p, side), dh = (ankleAt(body, h, side) - at) / 1e-5, dk = (ankleAt(body, k, side) - at) / 1e-5;
        // (damped: with the leg nearly straight, or the floor out of its reach, he stays near it and calm)
        constexpr double kDamp = 2e-4;   // m^2
        const double xx = dh.x * dh.x + dk.x * dk.x + kDamp, zz = dh.z * dh.z + dk.z * dk.z + kDamp, xz = dh.x * dh.z + dk.x * dk.z, det = xx * zz - xz * xz;
        const double u = (e.x * zz - e.z * xz) / det, w = (e.z * xx - e.x * xz) / det;
        const double knee = p[hip + 1].x + std::clamp(dk.x * u + dk.z * w, -0.3, 0.3), least = std::min(0.05, a[hip + 1].x);
        // (straight it does not go further: then only from the hip)
        p[hip].x += std::clamp(knee > least ? dh.x * u + dh.z * w : (dh.x * e.x + dh.z * e.z) / (dh.x * dh.x + dh.z * dh.z), -0.3, 0.3);
        p[hip + 1].x = std::max(least, knee);
    }
    p[hip + 2].x += (p[hip].x - a[hip].x) - (p[hip + 1].x - a[hip + 1].x);   // the sole keeps its direction
    return p;
}

// ---------------------------------------------------------------- on the bed

void FrontSalto::begin(const Body& body, const Setting& s, const Goals& goals) {
    *this = {};
    body_ = &body; s_ = s; goals_ = goals;
    double foot;
    a0_ = keyed(0, foot);
    th0_ = kPitch0;
    setSole(a0_, th0_, foot);
    const At at = placed(body, a0_, th0_);
    c0_ = Vec3{s_.bed.x, 0, s_.bed.z} + at.com - at.ball;
    c0_.y = 0;
    v0_ = {s_.vx, 0, -1.55};
    thd0_ = kTurn0;
    // how much he turns by letting go of each shape
    for (int k = 0; k < 5; ++k) {
        Pose a = k < 4 ? shapePose(Shape(k), 1) : tuckedTwist(), ad;
        const Pose to = shapePose(Shape::Open, 1);
        const double h = 1.0 / 240, w = pace(Shape::Open);
        double sum = 0;
        for (int i = 0; i < 480; ++i) {
            open_[k].push_back(sum);
            sum += h / inertia(a);
            for (int j = 1; j < kNumSeg; ++j) { ad[j] += ((to[j] - a[j]) * (w * w) - ad[j] * (2 * w)) * h; a[j] += ad[j] * h; }
        }
    }
    setGoal();
    planBed(0);
    c_ = c0_; v_ = v0_; th_ = th0_; thd_ = thd0_;
    const Joints j = onBedAt(0);
    a_ = j.a; ad_ = j.ad;
}

MotionState FrontSalto::touchdown(const Body& body, const Setting& s) {
    FrontSalto f;
    f.begin(body, s, Goals{});
    return f.state();
}

void FrontSalto::setGoal() {
    goal_ = backward() ? goals_.back : goals_.ahead;
    const Turned g = split(goal_.q);
    goalSom_ = g.som; goalLean_ = g.lean;
    goalTwist_ = wrapPi(g.twist - (backward() ? kPi : 0));
    if (!onBed()) {
        const double up = v_.z, drop = c_.z - goal_.comZ, disc = up * up + 2 * kG * drop;
        T_ = t_ - kOnBed + (up + std::sqrt(std::max(0.0, disc))) / kG;
    } else {
        const double drop = c1_.z - goal_.comZ, disc = v1_.z * v1_.z + 2 * kG * drop;
        T_ = (v1_.z + std::sqrt(std::max(0.0, disc))) / kG;
    }
}

// The way of his centre of mass over the bed, from the moment t0 on: to where his body is
// stretched over his toes, leaning as far as it takes him to get there at his speed.
void FrontSalto::planBed(double t0) {
    if (t0 > 0) { c0_ = c_; v0_ = v_; }
    tb_ = t0;
    const double left = kOnBed - t0;
    v1_.y = 0;
    v1_.z = s_.vz + s_.press * quality_;
    double foot;
    Pose p = keyed(1, foot);
    auto over = [&](double pitch) { setSole(p, pitch, foot); return placed(*body_, p, pitch); };
    v1_.x = 3.8;
    for (int i = 0; i < 6; ++i) {
        // as far as he comes, he should come down between x0 and x1; he can only do so much for that
        c1_.x = std::clamp(c0_.x + 0.5 * (v0_.x + v1_.x) * left, s_.bed.x + 0.18, s_.bed.x + 0.62);
        double lo = 0, hi = 1.0;
        for (int k = 0; k < 30; ++k) { const double m = 0.5 * (lo + hi); const At a = over(m); (a.com.x - a.ball.x < c1_.x - s_.bed.x ? lo : hi) = m; }
        th1_ = lo;
        const At a = over(th1_);
        c1_.z = s_.bed.z + a.com.z - a.ball.z;
        c1_.y = 0;
        setGoal();
        const double x = c1_.x + 3.8 * T_;
        v1_.x = std::clamp((std::clamp(x, s_.x0, s_.x1) - c1_.x) / T_, 1.4, 4.7);
    }
    thd1_ = std::clamp((landing(1) - th1_) / T_ * 2.4, 10.4, 11.4);   // (10.5 traced)
}

FrontSalto::Joints FrontSalto::onBedAt(double t) const {
    auto pose = [&](double tt) {
        const double u = std::clamp(tt / kOnBed, 0.0, 1.0);
        const double pitch = way(th0_, thd0_, th1_, thd1_, kOnBed, tt);
        const Vec3 c = way(c0_, v0_, c1_, v1_, kOnBed - tb_, tt - tb_);
        // the hips bend as far as it takes to have the feet where they are
        double foot, h = 25 * kDeg;
        Pose p;
        auto off = [&](double hip) {
            p = keyed(u, foot, 0); both(p, HipL, {hip, 0, 0});
            setSole(p, pitch, foot);
            const At a = placed(*body_, p, pitch);
            return a.ball.x - a.com.x - (s_.bed.x - c.x);
        };
        double e = off(h);
        for (int i = 0; i < 12 && std::fabs(e) > 1e-10; ++i) {
            const double d = (off(h + 1e-5) - e) / 1e-5;
            h = std::clamp(h - e / d, -0.6, 1.8);
            e = off(h);
        }
        off(h);
        return p;
    };
    const double h = 1e-4, a = std::max(0.0, t - h), b = std::min(kOnBed, t + h);
    const Pose p = pose(a), q = pose(b);
    Joints j;
    j.a = pose(t);
    for (int i = 1; i < kNumSeg; ++i) j.ad[i] = (q[i] - p[i]) / (b - a);
    return j;
}

void FrontSalto::press(double quality) {
    if (t_ > kLatePress || quality <= quality_) return;
    quality_ = quality;
    planBed(t_);
}

// ---------------------------------------------------------------- in the air

// As long as his legs trail he turns on with what he has from the bed: how much of it he
// goes over to the momentum of his shape with.
static double keeps(double air) { return smooth((air - 0.03) / 0.20); }

double FrontSalto::inertia(const Pose& a) const { return body_->aggregate(body_->fk(a)).inertia(1, 1); }

Pose FrontSalto::shapePose(Shape s, double since) const {
    Pose p;
    switch (s) {
        case Shape::Tuck: {
            p = tuckPose();
            const double m = 6 * kDeg * smooth((since - 0.3) / 0.3);   // tighter and tighter
            both(p, HipL, {128 * kDeg + m, 0.12, 0});
            both(p, KneeL, {138 * kDeg + m, 0, 0});
            break;
        }
        case Shape::Pike:
            p = pikePose();
            both(p, HipL, {122 * kDeg, 0, 0});
            both(p, KneeL, {4 * kDeg, 0, 0});
            both(p, ElbowL, {25 * kDeg, 0, kForearmNeutral});
            p[Lumbar] = {24 * kDeg, 0, 0};
            break;
        case Shape::Tight:   // straight, the arms close at his sides
            both(p, ShoulderL, {8 * kDeg, 7 * kDeg, 0});
            both(p, ElbowL, {10 * kDeg, 0, kForearmNeutral});
            p[Neck] = {8 * kDeg, 0, 0};
            break;
        default:             // laid out: a slight arch, the arms out from his sides
            p[Lumbar] = {-6 * kDeg, 0, 0}; p[Thoracic] = {-4 * kDeg, 0, 0}; p[Neck] = {-6 * kDeg, 0, 0};
            both(p, ShoulderL, {18 * kDeg, 38 * kDeg, 0});
            both(p, ElbowL, {16 * kDeg, 0, kForearmNeutral});
            both(p, HipL, {-4 * kDeg, 0, 0});
    }
    both(p, AnkleL, {45 * kDeg, 0, 0});
    return p;
}
// How fast he twists with Shift held: let go of the shape and he is long and thin, and goes faster.
double FrontSalto::twistPace() const { return held_ == Shape::Open ? kTwistFast : held_ == Shape::Tuck ? kTwistTuck : kTwistTight; }
// (a pike can't twist: Shift snaps him straight, as backwards)
Shape FrontSalto::now() const { return held_ == Shape::Pike && holdTwist_ ? Shape::Tight : held_; }
// Straight he turns at one even speed, the one that takes him round three times if he is high
// enough for that as he goes into it, and twice if not. Nothing is added on the way: held
// longer or shorter only decides whether he keeps that speed or opens and slows down for two.
bool FrontSalto::highForThree() const {
    return (landing(3) - th_) / std::max(0.1, left() - 0.04) < 2 * kPi * kStraightMost * s_.spin;
}
double FrontSalto::shapeRate(Shape s, double since) const {
    const double most = shapeSpin(s, since, heldFrom_ + since) * s_.spin;
    if (s != Shape::Tight || onBed() || left() <= kLock) return most;
    if (three_) return std::min((landing(3) - th_) / left(), 2 * kPi * kStraightMost * s_.spin);
    return std::clamp(1.05 * (landing(2) - th_) / left(), 0.75 * most, most);
}

double FrontSalto::leaves() const { return std::atan2(c1_.x - s_.bed.x, c1_.z - s_.bed.z); }
double FrontSalto::turned() const { return (th_ - leaves()) / (2 * kPi); }

// How far his arms are in for the twist (0 to 1).
double FrontSalto::wrap() const { return barani_ ? 0 : smooth(std::fabs(twd_) / 9); }

// The arms of a single half twist, by eye from two somersaults with a half out and with a half in,
// tucked, piked and straight, 25 pictures a second: hands at his thighs until he is a quarter round,
// then out to the sides, the one that leads first, back to his thighs if there is a somersault to go,
// and up over his head before he is down.
Pose FrontSalto::baraniArms(Pose p) const {
    const double q = std::fabs(tw_) / kPi, up = 1 - smooth((left() - 0.27) / 0.30);
    const double back = baraniAt_ ? 0 : smooth((left() - 0.70) / 0.25) * smooth((t_ - twEnd_ + 0.20) / 0.25);
    for (int side = 0; side < 2; ++side) {
        const int sh = side ? ShoulderR : ShoulderL;
        const double out = smooth((q - (side ? 0.12 : 0.26)) / 0.42) * (1 - back);
        const auto on = [&](const Vec3& a, const Vec3& b, const Vec3& c) { const Vec3 m = a * (1 - out) + b * out; return m * (1 - up) + c * up; };
        p[sh] = on({14 * kDeg, 7 * kDeg, 0}, {28 * kDeg, 72 * kDeg, 0}, {145 * kDeg, 18 * kDeg, 0});
        p[sh + 1] = on({10 * kDeg, 0, kForearmNeutral}, {35 * kDeg, 0, kForearmNeutral}, {10 * kDeg, 0, kForearmNeutral});
    }
    return p;
}

// How far he goes into his tuck or pike in a half twist he began before it: long until he is nearly a
// quarter round, and folded as it is done.
double FrontSalto::folded() const { return !barani_ ? 1 : baraniAt_ ? 0 : smooth((std::fabs(tw_) / kPi - 0.35) / 0.55); }

// Turns he makes (rad per unit of momentum) in the last `l` seconds, opening out of the shape he is in.
double FrontSalto::opening(double l, double wrap) const {
    const size_t i = std::min(open_[0].size() - 1, size_t(std::max(0.0, l) * 240));
    const double g = open_[int(held_)][i];
    // (out of the twist he throws the arms wide and slows down more than by the shape alone, as backwards)
    return held_ == Shape::Tuck ? g + (0.8 * open_[4][i] - g) * wrap : g;
}

// The body he goes for in the shape he holds, and the momentum he has in it.
Pose FrontSalto::aimed(double since, double air, double wrap, double* L) const {
    const Shape s = now();
    Pose p = shapePose(s, since);
    const double late = (1 - wrap) * trails(s, air);
    const auto after = [&](Pose q) {
        if (late <= 0) return q;
        const Pose t = trailing(air);
        for (int j = 1; j < kNumSeg; ++j) q[j] = q[j] * (1 - late) + t[j] * late;
        return q;
    };
    double rate = shapeRate(s, since);
    if (barani_) {
        if (s == Shape::Open || s == Shape::Tight) p = baraniArms(p);
        else if (const double k = folded(); k < 1) {
            const Pose l = baraniArms(shapePose(Shape::Tight, since));
            for (int j = 1; j < kNumSeg; ++j) p[j] = l[j] * (1 - k) + p[j] * k;
            // (chosen so that the moments to let go stay where they were [GUESS])
            rate = 2 * kPi * (s == Shape::Tuck ? 1.0 : 2.1) * s_.spin * (1 - k) + rate * k;
        }
        // from then on he goes backwards, and looks over his head for the mat
        p[Neck].x += (-26 * kDeg - p[Neck].x) * smooth((std::fabs(tw_) / kPi - 0.8) / 0.2) * smooth((left() - 0.35) / 0.25);
    }
    if (!barani_ && s == Shape::Open && floats_ > 0) {   // laid out wide: the arms straight out to the sides, his chest and hips open
        const double k = floats_ * (1 - wrap);
        const auto to = [&](int j, const Vec3& v) { p[j] = p[j] * (1 - k) + v * k; };
        to(Lumbar, {-11 * kDeg, 0, 0}); to(Thoracic, {-9 * kDeg, 0, 0}); to(Neck, {-14 * kDeg, 0, 0});
        for (int j : {HipL, HipR}) p[j].x -= 6 * kDeg * k;
        both(p, ShoulderL, {p[ShoulderL].x + (12 * kDeg - p[ShoulderL].x) * k, (38 + 47 * k) * kDeg, 0});
        both(p, ElbowL, {(16 - 12 * k) * kDeg, 0, kForearmNeutral});
    }
    if (L) *L = rate * inertia(p);
    if (s == Shape::Pike || wrap <= 0) return after(p);
    if (s != Shape::Tuck) {
        p = wrappedIn(p, wrap);
        if (L && s == Shape::Tight) *L = shapeRate(s, since) * inertia(p);
        return after(p);
    }
    const Pose w = tuckedTwist();
    if (L) *L += (2 * kPi * kTuckSpin * s_.spin * inertia(w) - *L) * wrap;
    for (int j = 1; j < kNumSeg; ++j) p[j] = p[j] * (1 - wrap) + w[j] * wrap;
    return after(p);
}

double FrontSalto::comes(double th, double L, double l, double since, double wrap) const {
    if (held_ == Shape::Tight && three_) return landing(2) + 2 * kPi * smooth((since - kThreeFrom) / (kThreeSure - kThreeFrom));
    const double kept = keeps(lands() - l - kOnBed);
    if (kept < 1) {   // (what he still has on top from the bed he loses as he opens: a tap makes no triple)
        double go;
        aimed(std::max(since, 0.4), lands() - l - kOnBed, wrap, &go);   // (nor does what he catches up with at first)
        L = std::min(L, go + 0.8 * (L - go) * kept);
    }
    if (barani_ && (held_ == Shape::Tuck || held_ == Shape::Pike)) L = std::min(L, shapeRate(held_, since) * inertia(shapePose(held_, since)));   // (still long he has more than he will have in it)
    return th + L * opening(l, wrap);
}
double FrontSalto::fromHere() const { return comes(th_, L_, left(), since_, wrap()); }

// Coming down so far round by himself (rad): how many somersaults that is, and how good.
// For a single he can kill much of the rotation.
void FrontSalto::judge(double at, int& n, int& came, bool& fall) const {
    double least = 1e9;
    n = 1; came = 0; fall = false;
    const double clean = s_.clean * (held_ == Shape::Tuck ? 1 + 0.4 * wrap() : 1);   // (half open he gains less by holding on, and has as long for it this way)
    for (int k = 1; k <= 4; ++k) {
        double off = at - landing(k);
        if (k == 1) off = off < 0 ? 0 : std::max(0.0, off - 0.7);
        const double a = std::fabs(off) / clean;
        if (a >= least) continue;
        least = a;
        n = k; came = a <= 1 ? 0 : off < 0 ? -1 : 1; fall = a > 2.4;
    }
}
void FrontSalto::letGo(int& n, int& came, bool& fall) const {
    if (onBed()) { n = 1; came = 0; fall = false; }
    else if (held_ == Shape::Open) { n = n_; came = came_; fall = fall_; }
    else judge(fromHere(), n, came, fall);
}

void FrontSalto::hold(Shape s) {
    if (s == held_ || locked_ || decided_) return;
    if (!onBed() && s == Shape::Open) judge(fromHere(), n_, came_, fall_);
    held_ = s;
    since_ = 0; nextLook_ = 0; best_ = 9;
    heldFrom_ = onBed() ? 0 : t_ - kOnBed;
    three_ = !onBed() && highForThree();
    if (s == Shape::Open && !onBed()) {
        makeWaiting();
        // Let go early with a long way down he turns slowly from here: he makes himself long and wide for it.
        const double turns = (landing(n_) - th_) / std::max(0.1, left()) / kDeg;   // deg/s [GUESS, both limits]
        floats_ = smooth((300 - turns) / 120);
    }
    if (s != Shape::Tuck && s != Shape::Pike && shift_) startTwist();
}

// Held on: how far round he comes at most, and the best moment to let go before that.
void FrontSalto::lookAhead() {
    const double h = 1.0 / 120;
    Pose a = a_, ad = ad_;
    double th = th_, L = L_, s = since_, l = left();
    const double in = holdTwist_ ? 1 : wrap();
    double was = fromHere(), at = was;
    best_ = 9;
    double past = -9;
    for (int k = 1; k <= 4; ++k) if (k > 1 && was - landing(k) > 0 && was - landing(k) < s_.clean * 1.2) past = -(was - landing(k)) / 9;
    for (; l > kLock; l -= h, s += h) {
        double go;
        const Pose to = aimed(s, lands() - l - kOnBed, in, &go);
        const double w = pace(now());
        for (int j = 1; j < kNumSeg; ++j) { ad[j] += ((to[j] - a[j]) * (w * w) - ad[j] * (2 * w)) * h; a[j] += ad[j] * h; }
        const double I = inertia(a);
        L += (go - L) * std::min(1.0, h / 0.07 * keeps(lands() - l - kOnBed));
        th += L / I * h;
        at = comes(th, L, l, s, in);
        if (best_ > 8)
            for (int k = 2; k <= 4; ++k) if (was < landing(k) && at >= landing(k)) best_ = s - since_;
        was = at;
    }
    most_ = at;
    if (best_ > 8 && past > -8) best_ = past;
    // he saves himself: past the last one he can still get to
    int n, came; bool fall;
    judge(fromHere(), n, came, fall);
    const double over = fromHere() - landing(n);
    if (s_.saves && best_ < 0 && n > 1 && over > 0.75 * s_.clean && most_ < landing(n + 1) - 1.8 * s_.clean) hold(Shape::Open);
}

// The twist goes as in a salto backwards: Shift held keeps him twisting, at one twist a somersault
// or so while he is in a shape, and faster once he has let go of that. What differs is where it
// ends: forwards on a half (1/2, 1 1/2, 2 1/2), which is what brings him down backwards.
void FrontSalto::twist(bool down) {
    if (down == shift_) return;
    shift_ = down;
    if (down) {
        shiftAt_ = t_;
        if (held_ != Shape::Tuck && held_ != Shape::Pike) startTwist();   // (folded a tap is a half as he opens: see step())
        return;
    }
    if (locked_ || decided_) return;
    const bool tap = t_ - shiftAt_ < kTap;
    if (holdTwist_) endTwist(tap);
    else if (tap && (onBed() || held_ == Shape::Tuck || held_ == Shape::Pike)) ++waiting_;
}
void FrontSalto::startTwist() {
    if (onBed() || locked_ || decided_ || holdTwist_) return;
    const int to = nextHalf();
    if ((to * kPi + goalTwist_ - tw_) * 1.9 > kTwistMost * (left() - 0.03)) return;   // (no time for it any more)
    holdTwist_ = true;
    barani_ = false; baraniAt_ = 0;
    if (halves_ != to) { halves_ = to; setGoal(); }
}
// The half he can stop at soonest from here, with an odd number of them made.
int FrontSalto::nextHalf() const {
    const double stop = twd_ * twd_ / (2 * 60);
    int to = std::max(1, int(std::ceil((tw_ + stop) / kPi - 0.15)));
    if (to % 2 == 0) ++to;
    if (!holdTwist_ && halves_ % 2 && to <= halves_) to = halves_ + 2;   // (Shift once more: one twist more)
    return to;
}
void FrontSalto::endTwist(bool tap) {
    const double most = left() - 0.03;
    holdTwist_ = false;
    setGoal();
    const double d = halves_ * kPi + goalTwist_ - tw_;
    if (tap && halves_ == 1 && tw_ < 0.5 * kPi) {   // (what he has begun with the tap comes to rest until then)
        planTwist(tw_ + 0.05 * twd_, 0.12);
        return makeBarani();
    }
    planTwist(halves_ * kPi + goalTwist_, tap && d < 1.2 * kPi ? std::clamp(left() - 0.12, 0.28, 0.50) : std::clamp(1.9 * d / std::max(6.0, twd_), std::min(0.22, most), most));
}
// The halves tapped while he was folded: he makes them now that he opens.
void FrontSalto::makeWaiting() {
    if (!waiting_) return;
    const int was = halves_;
    int to = halves_ + 2 * waiting_ - (halves_ % 2 ? 0 : 1);
    waiting_ = 0;
    while (to > was + 1 && (to * kPi - tw_) * 1.9 > kTwistMost * (left() - 0.03)) to -= 2;
    if (to < 1) return;
    halves_ = to;
    setGoal();
    if (halves_ == 1 && twd_ == 0) return makeBarani();
    barani_ = false; baraniAt_ = 0;
    planTwist(halves_ * kPi + goalTwist_, std::min(left() - 0.03, 0.34 + 0.12 * (to - was)));
}
// A single half twist he makes as he goes through head down, not at once: a quarter turn before it and
// a quarter after it (film: from 0.72 to 0.27 somersaults before he is upright again, in about 0.36 s).
// Open that is in the last somersault, straight in the one he is in; past it he makes it right away.
void FrontSalto::makeBarani() {
    barani_ = true;
    baraniAt_ = std::max(1, int(std::ceil(th_ / (2 * kPi) + 0.5 - 0.05)));
    if (held_ == Shape::Open) baraniAt_ = n_;
}
void FrontSalto::startBarani() {
    if (held_ == Shape::Open) baraniAt_ = std::min(baraniAt_, n_);
    const bool fold = held_ == Shape::Tuck || held_ == Shape::Pike;   // (then he starts it as he leaves the bed: a quarter round 0.42 somersaults over)
    const double at = !fold ? baraniAt_ - 0.5 : baraniAt_ == 1 ? 0.42 : 0;
    const double w = held_ == Shape::Open ? 0.3 * thd_ + 0.7 * (landing(n_) - th_) / std::max(0.1, left()) : thd_;   // (just opened he is slowing down)
    const double D = std::clamp(0.55 * 2 * kPi / std::max(1.0, w), 0.36, 0.52);
    if (th_ + w * D / 2 < 2 * kPi * at && left() > D + 0.15) return;
    baraniAt_ = 0;
    planTwist(halves_ * kPi + goalTwist_, D);
}
void FrontSalto::planTwist(double to, double D) {
    D = std::max(0.05, std::min(D, left() - 1e-3));
    const double x = to - tw_, v = twd_ * D, a = twdd_ * D * D;
    twC_[0] = tw_; twC_[1] = v; twC_[2] = a / 2;
    twC_[3] = 10 * x - 6 * v - 1.5 * a; twC_[4] = -15 * x + 8 * v + 1.5 * a; twC_[5] = 6 * x - 3 * v - 0.5 * a;
    twStart_ = t_; twEnd_ = t_ + D;
}

bool FrontSalto::settles(double dt) {
    if (onBed() || t_ - dt < kOnBed || decided_ || locked_ || left() - dt > kLock) return false;
    if (held_ != Shape::Open) hold(Shape::Open);
    if (holdTwist_) {   // held to the end: the half turn he can still finish
        holdTwist_ = false;
        twEnd_ = -1;
    }
    return decided_ = true;
}

void FrontSalto::lock(double dt) {
    settles(dt);
    setGoal();
    baraniAt_ = 0;
    planTwist(halves_ * kPi + goalTwist_, left() - 1e-3);   // (anew: how he is to come down is known only now)
    locked_ = true;
    tl_ = t_ - dt;
    lth_ = th_; lthd_ = thd_; llean_ = lean_; lleand_ = leand_; la_ = a_; lad_ = ad_;
    lthTo_ = landing(n_) + off_;
    lthdTo_ = std::clamp(1.5 * (lthTo_ - lth_) / left() - 0.5 * lthd_, 0.0, 9.0);
}

void FrontSalto::step(double dt) {
    const double t0 = t_;
    t_ += dt;
    if (onBed()) {
        c_ = way(c0_, v0_, c1_, v1_, kOnBed - tb_, t_ - tb_, &v_);
        th_ = way(th0_, thd0_, th1_, thd1_, kOnBed, t_, &thd_);
        const Joints j = onBedAt(t_);
        a_ = j.a; ad_ = j.ad;
        return;
    }
    if (t0 < kOnBed) {   // his feet leave the bed
        c_ = c1_; v_ = v1_; th_ = th1_; thd_ = thd1_;
        const Joints j = onBedAt(kOnBed);
        a_ = j.a; ad_ = j.ad;
        L_ = thd_ * inertia(a_);
        dt = t_ - kOnBed;
        setGoal();
        if (held_ == Shape::Open) makeWaiting();
        if (shift_ && held_ != Shape::Tuck && held_ != Shape::Pike) startTwist();
        since_ = heldFrom_ = 0; nextLook_ = 0;
        three_ = highForThree();
    }
    c_ = c_ + v_ * dt; c_.z -= 0.5 * kG * dt * dt; v_.z -= kG * dt;
    since_ += dt;
    if (!locked_) heldFor_[int(held_)] += dt;
    if (held_ != Shape::Open && heldFor_[int(held_)] > heldFor_[int(used_)] * (used_ == Shape::Open ? 0 : 1)) used_ = held_;
    if (!locked_ && left() <= kLock) lock(dt);
    if (!locked_ && held_ != Shape::Open && t_ >= nextLook_) { nextLook_ = t_ + 0.02; lookAhead(); }
    else if (best_ < 8) best_ -= dt;
    // the twist
    if (shift_ && !holdTwist_ && !locked_ && !waiting_ && t_ - std::max(shiftAt_, kOnBed) >= kTap && t_ - dt - std::max(shiftAt_, kOnBed) < kTap) startTwist();   // (folded: it is no tap)
    if (holdTwist_) {
        const int to = nextHalf();
        if (to != halves_) {   // past one: on to the next, if there is time to come round to it
            const double v = std::max(twd_, twistPace());
            if (to * kPi + goalTwist_ - tw_ < v * (left() - 0.06) - v * v / (2 * 60)) halves_ = to;
            else endTwist(false);
        }
    }
    if (baraniAt_ && !locked_) startBarani();
    if (holdTwist_) { const double a = std::clamp((twistPace() - twd_) * 14, -120.0, 120.0); twdd_ += (a - twdd_) * std::min(1.0, dt / 0.03); twd_ += twdd_ * dt; tw_ += twd_ * dt; }
    else if (t_ < twEnd_ + dt) {
        const double D = twEnd_ - twStart_, u = std::min(1.0, (t_ - twStart_) / D);
        const double* k = twC_;
        tw_ = k[0] + u * (k[1] + u * (k[2] + u * (k[3] + u * (k[4] + u * k[5]))));
        twd_ = (k[1] + u * (2 * k[2] + u * (3 * k[3] + u * (4 * k[4] + u * 5 * k[5])))) / D;
        twdd_ = (2 * k[2] + u * (6 * k[3] + u * (12 * k[4] + u * 20 * k[5]))) / (D * D);
    } else twd_ = twdd_ = 0;
    if (locked_) {
        const double T = lands() - tl_, s = t_ - tl_;
        th_ = way(lth_, lthd_, lthTo_, lthdTo_, T, s, &thd_);
        lean_ = way(llean_, lleand_, goalLean_, 0.0, T, s, &leand_);
        for (int j = 1; j < kNumSeg; ++j) a_[j] = way(la_[j], lad_[j], goal_.pose[j], goal_.rate[j], T, s, &ad_[j]);
        return;
    }
    // the joints go to the shape, as fast as he gets into it
    double go;
    const Pose to = aimed(since_, t_ - kOnBed, wrap(), &go);
    const double w = pace(now());
    for (int j = 1; j < kNumSeg; ++j) { ad_[j] += ((to[j] - a_[j]) * (w * w) - ad_[j] * (2 * w)) * dt; a_[j] += ad_[j] * dt; }
    const double I = inertia(a_);
    const double want = held_ == Shape::Open ? (landing(n_) + 0.2 * came_ - th_) / std::max(0.1, left()) * inertia(to) : go;
    L_ += (want - L_) * std::min(1.0, dt / 0.07 * keeps(t_ - kOnBed));
    thd_ = L_ / I;
    th_ += thd_ * dt;
    // twisting tips the long axis to the side: part of the momentum is along it then
    const double leanTo = -(now() == Shape::Tuck ? 0.02 : 0.012) * twd_;
    leand_ += ((leanTo - lean_) * 400 - leand_ * 40) * dt;
    lean_ += leand_ * dt;
}

MotionState FrontSalto::state() const {
    MotionState m;
    const Quat ry = Quat::fromAxisAngle({0, 1, 0}, th_), rx = Quat::fromAxisAngle({1, 0, 0}, lean_);
    m.q = ry * rx * Quat::fromAxisAngle({0, 0, 1}, tw_);
    m.w = Vec3{0, thd_, 0} + ry.toMat() * Vec3{leand_, 0, 0} + (ry * rx).toMat() * Vec3{0, 0, twd_};
    m.a = a_; m.ad = ad_;
    const double h = 1e-5;
    Pose b = a_;
    for (int j = 1; j < kNumSeg; ++j) b[j] += ad_[j] * h;
    const Vec3 r = body_->aggregate(body_->fk(a_)).com, r1 = body_->aggregate(body_->fk(b)).com;
    const Mat3 R = m.q.toMat();
    m.p = c_ - R * r;
    m.v = v_ - cross(m.w, R * r) - R * ((r1 - r) / h);
    return m;
}

// ---------------------------------------------------------------- the run

namespace {
Vec3 comOf(const Body& b, const MotionState& m) { return m.p + m.q.toMat() * b.aggregate(b.fk(m.a)).com; }
}
double hurdleSpeed(const Body& body, const RefMotion& run, double leave, double pace) {
    const double h = 2e-3;
    return (comOf(body, run.at(leave)) - comOf(body, run.at(leave - h))).x / h * pace;
}

RefMotion runOntoBed(const Body& body, const RefMotion& run, double leave, const FrontSalto::Setting& s, double floor, double pace) {
    constexpr double dt = 1.0 / 240, kPush = 0.12;   // s of the last step in which he pushes off higher [GUESS]
    const MotionState end = FrontSalto::touchdown(body, s);
    MotionState off = run.at(leave);
    for (int j = 1; j < kNumSeg; ++j) off.ad[j] = off.ad[j] * pace;
    off.w = off.w * pace;
    const Vec3 c1 = comOf(body, end);
    Vec3 c0 = comOf(body, off) + Vec3{0, 0, floor};
    // (onto the higher bed of a double mini he jumps longer, so that the push stays the same)
    constexpr double vz1 = -1.55, kLift = 0.10;
    const double T = std::clamp((-vz1 + std::sqrt(vz1 * vz1 + 2 * kG * std::max(0.0, c1.z - c0.z - kLift))) / kG, FrontSalto::kHurdle, 0.60), vz0 = vz1 + kG * T;
    // (his height at the push and the time in the air have to fit; what is left is made up in the push)
    double lift = c1.z - 0.5 * (vz0 + vz1) * T - c0.z;
    const double had = (comOf(body, run.at(leave)) - comOf(body, run.at(leave - 2e-3))).z / 2e-3 * pace;
    const auto pushed = [&](double u) {   // the pose `u` seconds into the push: the leg he pushes with stretches as he rises
        const MotionState m = run.at(leave + (u - kPush) * pace);
        return footStays(body, m.a, m.q, {0, 0, way(0.0, 0.0, lift, vz0 - had, kPush, u)}, 0);
    };
    for (int i = 0; i < 6; ++i) {   // (stretched, his centre of mass is elsewhere in him)
        MotionState m = off;
        m.a = pushed(kPush);
        c0 = comOf(body, m) + Vec3{0, 0, floor};
        lift = c1.z - 0.5 * (vz0 + vz1) * T - c0.z;
    }
    off.a = pushed(kPush);
    { const Pose b = pushed(kPush - 1e-3); for (int j = 1; j < kNumSeg; ++j) off.ad[j] = (off.a[j] - b[j]) / 1e-3; }
    const double vx = hurdleSpeed(body, run, leave, pace);
    const double x = c1.x - 0.5 * (vx + s.vx) * T - c0.x;   // how far the run moves along the hall
    std::vector<MotionFrame> f;
    const double tLeave = -T, start = tLeave - (leave - run.t0()) / pace;
    const int n = int(std::ceil(-start / dt));
    // The hurdle, traced from the same two takeoffs: the knee he swings leads and stretches in front of him,
    // the other leg folds up behind and comes past it at the end; the arms swing down in front
    // and up again. (u: part of it; deg)
    struct Hurdle { double u, spine, neck, shoulder, elbow, hipB, kneeB, hipF, kneeF; };   // B: the leg he pushed off with, F: the other one
    static constexpr Hurdle kHurdles[] = {
        {0.05, -8, 14, 160, 18, -18, 34, 58, 101}, {0.24, -5, 24, 104, 50, -16, 64, 66, 94}, {0.35, -1, 26, 66, 74, -4, 92, 72, 84},
        {0.47, 6, 20, 34, 78, 20, 110, 76, 77}, {0.59, 13, 11, 20, 60, 50, 112, 81, 70}, {0.71, 16, 1, 32, 34, 74, 96, 86, 60},
        {0.82, 16, -6, 56, 22, 84, 70, 88, 49}, {0.94, 15, -7, 76, 26, 85, 45, 86, 40}, {1.00, 14, -6, 82, 32, 82, 38, 82, 38}};
    const auto bump = [](double v) { return 16 * std::pow(v * (1 - v), 2); };
    const double high = s.bed.slope == 0 ? 1.0 : 0.0;   // (over the front of a double mini he has to pull his legs up more [GUESS])
    const auto bent = [](double k) { const double a = 115 * kDeg, b = 22 * kDeg; return k < a ? k : a + b * (1 - std::exp((a - k) / b)); };   // a knee comes to its end softly
    auto poseIn = [&](double u) {
        Pose p;
        for (int j = 1; j < kNumSeg; ++j) p[j] = way(off.a[j], off.ad[j], end.a[j], end.ad[j], T, u);
        const double v = u / T, up = high * smooth(v / 0.3) * (1 - smooth((v - 0.74) / 0.26)), w = smooth(v / 0.35) * (1 - smooth((v - 0.8) / 0.2));
        constexpr int n = int(std::size(kHurdles));
        int i = 0;
        while (i < n - 2 && v > kHurdles[i + 1].u) ++i;
        auto val = [&](double Hurdle::*m) {
            auto slope = [&](int k) { const int a = std::max(0, k - 1), b = std::min(n - 1, k + 1); return (kHurdles[b].*m - kHurdles[a].*m) / (kHurdles[b].u - kHurdles[a].u); };
            return way(kHurdles[i].*m, slope(i), kHurdles[i + 1].*m, slope(i + 1), kHurdles[i + 1].u - kHurdles[i].u, v - kHurdles[i].u) * kDeg;
        };
        auto go = [&](int j, double x) { p[j].x += (x - p[j].x) * w; };
        go(Lumbar, 0.6 * val(&Hurdle::spine)); go(Thoracic, 0.4 * val(&Hurdle::spine)); go(Neck, val(&Hurdle::neck));
        for (int side = 0; side < 2; ++side) {
            go(side ? ShoulderR : ShoulderL, val(&Hurdle::shoulder)); go(side ? ElbowR : ElbowL, val(&Hurdle::elbow));
            go(side ? HipR : HipL, val(side ? &Hurdle::hipF : &Hurdle::hipB) + 28 * kDeg * up); go(side ? KneeR : KneeL, bent(val(side ? &Hurdle::kneeF : &Hurdle::kneeB) + 34 * kDeg * up));
        }
        return p;
    };
    Turned q0 = split(off.q), q1 = split(end.q);
    q0.twist = wrapPi(q0.twist);
    const double h = 1e-3;
    const MotionState before = run.at(leave - h);
    const Turned qb = split(before.q);
    auto rate = [&](double a, double b) { return wrapPi(a - b) / h * pace; };
    for (int i = 0; i <= n; ++i) {
        const double t = -(n - i) * dt;
        MotionFrame k;
        if (t < tLeave) {
            const double rt = leave + (t - tLeave) * pace;
            const MotionState m = run.at(rt);
            k = {m.p + Vec3{x, 0, floor}, m.q, m.a};
            const double u = t - (tLeave - kPush);
            if (u > 0) {
                const Vec3 by{0, 0, way(0.0, 0.0, lift, vz0 - had, kPush, u)};
                k.p += by;
                k.a = pushed(u);
            }
        } else {
            const double u = t - tLeave;
            const Turned g{way(q0.som, rate(q0.som, qb.som), q1.som, kTurn0, T, u) - 7 * kDeg * bump(u / T), way(q0.lean, rate(q0.lean, qb.lean), 0.0, 0.0, T, u), way(q0.twist, rate(q0.twist, qb.twist), 0.0, 0.0, T, u)};
            k.q = Quat::fromAxisAngle({0, 1, 0}, g.som) * Quat::fromAxisAngle({1, 0, 0}, g.lean) * Quat::fromAxisAngle({0, 0, 1}, g.twist);
            k.a = poseIn(u);
            Vec3 c = way(Vec3{c0.x + x, c0.y, 0}, Vec3{vx, 0, 0}, Vec3{c1.x, 0, 0}, Vec3{s.vx, 0, 0}, T, u);
            c.z = c1.z - vz1 * (T - u) - 0.5 * kG * (T - u) * (T - u);
            k.p = c - k.q.toMat() * body.aggregate(body.fk(k.a)).com;
        }
        f.push_back(k);
    }
    return RefMotion("run_onto_bed", -n * dt, dt, std::move(f), {{"leave", tLeave}});
}

}  // namespace tumble
