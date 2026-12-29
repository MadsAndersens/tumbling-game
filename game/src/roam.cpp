#include "roam.hpp"
#include "gait_motion.inc"
#include <algorithm>
#include <cmath>

using namespace tumble;

namespace roam {
namespace {

constexpr double kDeg = kPi / 180;

double ramp(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
double mixed(double a, double b, double u) { return a + (b - a) * u; }
double around(double a) { while (a > kPi) a -= 2 * kPi; while (a < -kPi) a += 2 * kPi; return a; }
Vec3 way(double yaw) { return {std::cos(yaw), std::sin(yaw), 0}; }
Vec3 unit(const Vec3& v) { const double n = norm(v); return n > 1e-9 ? v * (1 / n) : Vec3{0, 0, 1}; }
Mat3 rotAbout(const Vec3& axis, double a) { return Quat::fromAxisAngle(axis, a).toMat(); }
Mat3 yawed(double a) { return rotAbout({0, 0, 1}, a); }
Mat3 pitched(double a) { return rotAbout({0, 1, 0}, a); }

Quat quatOf(const Mat3& R) {   // (from the largest of the four, so that it holds for every turn)
    const double t[4] = {1 + R(0, 0) + R(1, 1) + R(2, 2), 1 + R(0, 0) - R(1, 1) - R(2, 2), 1 - R(0, 0) + R(1, 1) - R(2, 2), 1 - R(0, 0) - R(1, 1) + R(2, 2)};
    const int k = int(std::max_element(t, t + 4) - t);
    const double s = 0.5 / std::sqrt(t[k]);
    const double a = R(2, 1) - R(1, 2), b = R(0, 2) - R(2, 0), c = R(1, 0) - R(0, 1), d = R(0, 1) + R(1, 0), e = R(0, 2) + R(2, 0), f = R(1, 2) + R(2, 1);
    const Quat q[4] = {{t[0], a, b, c}, {a, t[1], d, e}, {b, d, t[2], f}, {c, e, f, t[3]}};
    return (q[k] * s).normalized();
}
Mat3 between(const Mat3& A, const Mat3& B, double u) {
    const Quat a = quatOf(A);
    Quat b = quatOf(B);
    double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0) { b = b * -1.0; d = -d; }
    if (d > 0.9995) return (a * (1 - u) + b * u).normalized().toMat();
    const double th = std::acos(d);
    return (a * std::sin((1 - u) * th) + b * std::sin(u * th)).normalized().toMat();
}
const Body& figure() { static const Body b; return b; }

void touchPoints(Sample& s) {
    s.cp.clear();
    for (const auto& c : figure().contacts()) s.cp.push_back(s.o[c.seg] + s.R[c.seg] * c.local);
    Vec3 com;
    for (int i = 0; i < kNumSeg; ++i) com = com + (s.o[i] + s.R[i] * figure().segments()[i].com) * (figure().segments()[i].mass / figure().totalMass());
    s.com = com;
}

// What he walks round: x and y from, to. Read off venues.cpp (the gym) and the people in it.
struct Box { double x0, y0, x1, y1; };
const Box kThings[] = {
    {-29.5, -12.5, -21.0, -6.6},                              // foam pit
    {-41.2, -10.7, -31.8, -6.3},                              // trampoline and its decks
    {-4.7, -12.5, 12.2, -9.7}, {-4.4, -7.5, -1.1, -6.7},      // piles of mats, vaulting box
    {-15.0, -5.0, -7.6, -3.7},                                // team on the bench
    {-18.4, -11.4, -5.8, -9.4}, {-11.3, -8.6, -9.6, -7.0},    // blocks and people on the carpet
    {3.4, -4.3, 4.4, -3.4}, {-42.8, -3.5, -39.6, -1.9},       // people
    {15.2, -12.5, 17.0, 9.0}, {-46.5, 6.2, -42.8, 9.2},       // mats on the far wall, in the corner
    {-33.0, 8.1, -26.0, 9.2},
};
constexpr double kRoom[4] = {-44.2, -11.8, 16.0, 8.7};        // the walls, half a shoulder in

bool blocked(double x, double y, double from, double room) {   // (room: how far he keeps from things)
    const double in = room - 0.25;
    if (x < kRoom[0] + in || x > kRoom[2] - in || y < kRoom[1] + in || y > kRoom[3] - in) return true;
    for (const Box& b : kThings) if (x > b.x0 - room && x < b.x1 + room && y > b.y0 - room && y < b.y1 + room) return true;
    for (const auto& l : lanes()) {                           // not onto a trampoline
        const int i = l.setup->at(x - l.x);
        if (i < 0 || std::abs(y - l.y) > pieceSpec(l.setup->pieces[size_t(i)].kind).width / 2 + room) continue;
        const PieceKind k = l.setup->pieces[size_t(i)].kind;
        if (k == PieceKind::MiniTramp || k == PieceKind::DoubleMini) return true;
    }
    return ground(x, y) > from + 0.65;                        // higher than he steps
}

}  // namespace

const std::vector<Layout::Lane>& lanes() {
    static const std::vector<Layout::Lane> v = [] {
        using K = PieceKind;
        std::vector<Layout::Lane> l;
        const auto add = [&](Setup s, double y) {
            const float x = float(kHallMatEnd - s.length());
            l.push_back({std::make_shared<Setup>(std::move(s)), x, float(y)});
        };
        add({"Track", {{K::Run, 14, 0.3}, {K::Track, 26, 0.3}, {K::Mat, 6, 0.3}}}, 0);
        add({"Mini-tramp", {{K::Run, 22, 0.3}, makePiece(K::MiniTramp), {K::AirTrack, 18, 0.3}, {K::Mat, 6, 0.3}}}, 5.0);
        return l;
    }();
    return v;
}

double ground(double x, double y) {
    for (const auto& l : lanes()) {
        const int i = l.setup->at(x - l.x);
        if (i < 0 || (i == 0 && l.setup->runOnFloor())) continue;
        if (std::abs(y - l.y) <= pieceSpec(l.setup->pieces[size_t(i)].kind).width / 2) return l.setup->zAt(x - l.x);
    }
    return x > -19.5 && x < -5.5 && y > -11.3 && y < -4.9 ? kFloorZ + 0.10 : kFloorZ;   // the gym's sprung carpet
}

int nearest(double, double y) {
    int best = 0;
    for (int i = 1; i < int(lanes().size()); ++i) if (std::abs(y - lanes()[size_t(i)].y) < std::abs(y - lanes()[size_t(best)].y)) best = i;
    return best;
}

Sample mix(const Sample& a, const Sample& b, double u) {
    if (u >= 1) return b;
    Sample r = b;
    r.o[Pelvis] = a.o[Pelvis] + (b.o[Pelvis] - a.o[Pelvis]) * u;
    for (int i = 0; i < kNumSeg; ++i) {
        r.R[i] = between(a.R[i], b.R[i], u);
        const auto& g = figure().segments()[i];
        if (g.parent >= 0) r.o[i] = r.o[g.parent] + r.R[g.parent] * g.jointPos;
    }
    r.fist = float(mixed(a.fist, b.fist, u));
    touchPoints(r);
    return r;
}

// ---------------------------------------------------------------- him
Walker::Walker() {
    const Sample s = standingSample(0);
    stand_ = s.o[Pelvis].z;                                  // (on the track, z = 0)
}

Vec3 Walker::home(int side, double yaw) const { return yawed(yaw) * Vec3{ahead_, side ? -wide_ : wide_, 0}; }

void Walker::place(double x, double y, double yaw) {
    p_ = {x, y, 0}; v_ = {}; yaw_ = yaw; turn_ = 0; wx_ = wy_ = 0; auto_ = false;
    phase_ = 0.60; amp_ = pace_ = look_ = sink_ = floorV_ = sinkV_ = lean_ = slant_ = 0; still_ = 0; wasOver_ = 0;
    for (int k = 0; k < 2; ++k) {
        foot_[k] = {};
        foot_[k].ball = p_ + home(k, yaw);
        foot_[k].ball.z = ground(foot_[k].ball.x, foot_[k].ball.y);
        foot_[k].yaw = yaw;
        foot_[k].next = foot_[k].last = foot_[k].ball.z;
    }
    floor_ = 0.5 * (foot_[0].ball.z + foot_[1].ball.z);
}

void Walker::from(const Sample& s) {
    const Vec3 f = s.R[Pelvis].col(0);
    const double yaw = std::hypot(f.x, f.y) > 0.3 ? std::atan2(f.y, f.x) : yaw_;
    const Vec3 mid = (s.o[FootL] + s.o[FootR]) * 0.5;
    place(mid.x, mid.y, yaw);
    was_ = s; wasFor_ = 0; wasOver_ = 0.9;
}

void Walker::goTo(const Sample& s) {
    const Vec3 ball = figure().contacts()[2].local;           // (left foot: palm, heel, ball, toe)
    const Vec3 l = s.o[FootL] + s.R[FootL] * ball, r = s.o[FootR] + s.R[FootR] * figure().contacts()[6].local;
    goal_ = {s.o[Pelvis].x, 0.5 * (l.y + r.y), 0};
    ahead_ = std::clamp(0.5 * (l.x + r.x) - goal_.x, -0.05, 0.25);
    wide_ = std::clamp(0.5 * (l.y - r.y), 0.05, 0.25);
    goalYaw_ = 0;
    auto_ = true;
    rounds_ = false;
    const auto& lane = lanes()[size_t(nearest(goal_.x, goal_.y))];
    for (const PieceKind k : {PieceKind::MiniTramp, PieceKind::DoubleMini}) {   // in his way: past it on the side he is on
        const int i = lane.setup->next(k);
        if (i < 0 || p_.x < lane.x + lane.setup->start(i) - 0.5) continue;
        rounds_ = true;
        round_ = {lane.x + lane.setup->start(i) - 1.0, lane.y + (p_.y > lane.y ? 1.6 : -1.6), 0};
    }
}

bool Walker::there() const {
    if (!auto_ || norm(Vec3{p_.x - goal_.x, p_.y - goal_.y, 0}) > 0.05 || std::abs(around(yaw_ - goalYaw_)) > 3 * kDeg || norm(v_) > 0.05) return false;
    for (int k = 0; k < 2; ++k) if (!foot_[k].down || norm(Vec3{foot_[k].ball.x, foot_[k].ball.y, 0} - Vec3{p_.x, p_.y, 0} - home(k, yaw_)) > 0.08) return false;
    return true;
}

Sample Walker::step(double dt) {
    clock_ += dt;
    Vec3 want{wx_, wy_, 0};
    double face = yaw_;
    if (auto_) {
        if (rounds_ && norm(Vec3{round_.x - p_.x, round_.y - p_.y, 0}) < 0.4) rounds_ = false;
        const Vec3 mark = rounds_ ? round_ : goal_, to{mark.x - p_.x, mark.y - p_.y, 0};
        const double far = norm(to) + (rounds_ ? 2 : 0);
        want = far > 0.02 ? to * (std::min(far > 3.5 ? kRun : kWalk, (far > 3.5 ? 1.6 : 3.2) * far) / far) : Vec3{};
        if (far < 0.35) face = goalYaw_;
    }
    const double wish = norm(want);
    const bool steers = wish > (auto_ ? 0.75 : 0.05);         // (the last bit to his mark he may go sideways)
    if (steers) face = std::atan2(want.y, want.x);
    const double off = around(face - yaw_);
    // turns first when it is behind him, on the spot or nearly
    const double most = std::min(5.5, 8.0 / std::max(0.5, norm(v_)));   // (as fast as the floor holds him) [GUESS]
    const double turn = std::clamp(off * 7, -most, most);
    turn_ += (turn - turn_) * (1 - std::exp(-dt * 14));
    yaw_ += turn_ * dt;                                       // (never wrapped: the feet follow it the way he turns)
    if (steers) want = way(yaw_) * (wish * std::max(0.0, std::cos(std::min(std::abs(off), kPi / 2))));
    // round things, along them where he can; he sees them coming
    const double here = ground(p_.x, p_.y);
    const auto free = [&](const Vec3& d) { return !blocked(p_.x + d.x, p_.y + d.y, here, 0.25); };
    if (norm(want) > 0) {
        const Vec3 d = unit(want) * 0.4;
        if (!free(d)) want = free({d.x, 0, 0}) ? Vec3{want.x, 0, 0} : free({0, d.y, 0}) ? Vec3{0, want.y, 0} : Vec3{};
    }
    const Vec3 soon = v_ * 0.25;
    const bool brakes = norm(v_) > 0.1 && !free(soon);
    if (brakes) {
        const bool x = free({soon.x, 0, 0}), y = free({0, soon.y, 0});
        if (!x && want.x * v_.x > 0) want.x = 0;
        if ((!y || x) && want.y * v_.y > 0) want.y = 0;
    }
    const Vec3 dv = want - v_;
    const double can = (brakes ? 14 : norm(want) > norm(v_) ? 3.4 : 5.0) * dt;   // m/s^2 [GUESS]
    const Vec3 v0 = v_;
    v_ = norm(dv) <= can ? want : v_ + dv * (can / norm(dv));
    Vec3 to = p_ + v_ * dt;
    if (blocked(to.x, to.y, here, 0.05) && !blocked(p_.x, p_.y, here, 0.05)) { to = p_; v_ = {}; }   // (braking should have seen to it)
    p_ = to;

    const double s = norm(v_);
    const auto ease = [&](double& a, double b, double rate) { a += (b - a) * (1 - std::exp(-dt * rate)); };
    ease(pace_, s, 9);
    ease(look_, std::clamp(0.45 * off, -0.6, 0.6), 7);
    ease(amp_, ramp(0.0, 1.1, s), still_ > 0 ? 18 : 8);
    ease(lean_, std::clamp(dot(v_ - v0, way(yaw_)) / std::max(dt, 1e-4), -4.0, 4.0), 5);
    ease(slant_, std::clamp(s * turn_, -3.5, 3.5), 6);
    // strides a second [walking: about 118 steps a minute at 1.4 m/s; jog and run from the tables; GUESS between them]
    const double beat = pace_ < 2.0 ? 0.70 + 0.21 * pace_ + 0.09 * std::min(std::abs(turn_), 4.0) * ramp(-2.0, -1.0, -pace_) : 1.17 + 0.25 * (pace_ - 2.0);
    const double duty = of(&Gait::duty), ahead = of(&Gait::ahead), wide = of(&Gait::wide);   // (duty: share of a stride a foot is down)
    const bool moves = s > 0.12 || wish > 0.12;
    const auto astray = [&](int k) {
        const Vec3 d = foot_[k].ball - p_ - home(k, yaw_);
        return std::hypot(d.x, d.y) > 0.045 || std::abs(around(foot_[k].yaw - yaw_)) > 9 * kDeg;
    };
    const bool rests = !moves && foot_[0].down && foot_[1].down && !astray(0) && !astray(1);
    still_ = rests ? still_ + dt : 0;
    if (rests) { if (amp_ < 0.02) phase_ = duty - 0.01; }     // the left foot is the next to go
    else phase_ = std::fmod(phase_ + dt * std::max(beat, moves ? 0.0 : 0.95), 1.0);
    // (sprung, not eased: neither hips nor feet may start with a jolt)
    const auto follow = [&](double& a, double& va, double b, double rate, double most) { va += std::clamp((b - a) * rate * rate - 2 * rate * va, -most, most) * dt; a += va * dt; };
    for (int k = 0; k < 2; ++k) {
        Foot& f = foot_[k];
        const double ph = std::fmod(phase_ + 0.5 * k, 1.0);
        if (f.down && (ph >= duty || (f.strain > 0.05 && ph > 0.25)) && (moves || astray(k))) { f.down = false; f.from = f.ball; f.fromYaw = f.yaw; f.u = 0; f.since = ph; }
        else if (!f.down && ph < f.since - 0.05 && (floor_ - f.next < 0.04 || ph > 0.3)) {   // (going down a step: when the hips are low enough)
             f.down = true; f.u = 1; f.next = f.ball.z; }
        if (f.down) {   // turning further than the leg does, he pivots on the ball of the foot
            f.yaw = yaw_ + std::clamp(f.yaw - yaw_, -0.75, 0.75);
            f.next = ground(f.ball.x, f.ball.y);
            follow(f.last, f.lastV, f.next, 35, 150);
            f.ball.z = f.last;
            continue;
        }
        f.u = std::max(f.u, (ph - f.since) / std::max(0.05, 1 - f.since));
        const double left = (1 - f.u) * (1 - f.since) / beat, stance = duty / beat;
        const double yawThen = yaw_ + turn_ * (left + 0.35 * stance);
        // comes down so far in front of the hips that they are over it in time, as recorded (the jog was slower: no further than in the run)
        const Vec3 walks = v_ * std::min(ahead * stance, mixed(0.60, 0.32, ramp(1.6, 2.6, pace_)) / std::max(0.1, s)) + yawed(yawThen) * Vec3{0, k ? -wide : wide, 0};
        Vec3 land = p_ + v_ * left + home(k, yawThen) * (1 - amp_) + walks * amp_;
        if (f.u > 0.9 && ground(land.x, land.y) != f.next) land = f.ball;     // too late to choose the other side of an edge
        land.z = 0;
        const double w = ramp(0.02, 0.98, f.u), gone = mixed(w, swing(1, f.u), amp_);
        f.yaw = yaw_ + std::clamp(f.fromYaw + (yawThen + (k ? -5 : 5) * kDeg - f.fromYaw) * w - yaw_, -0.75, 0.75);
        f.ball = f.from + (land - Vec3{f.from.x, f.from.y, 0}) * gone;
        // up a step early, down it late: never through its edge
        const double next = ground(land.x, land.y);
        double z = f.from.z + (next - f.from.z) * (next > f.from.z ? ramp(0.0, 0.22, f.u) : ramp(0.45, 1.0, f.u));
        const Vec3 on = (land - f.from) * (0.12 / std::max(0.12, std::hypot(land.x - f.from.x, land.y - f.from.y)));
        if (f.u < 0.95) z = std::max({z, ground(f.ball.x, f.ball.y), ground(f.ball.x + on.x, f.ball.y + on.y)});
        follow(f.last, f.lastV, z, 35, 150);                  // (where he comes down may change under way)
        f.ball.z = f.last;
        f.next = f.u > 0.15 ? next : f.from.z;
    }
    follow(floor_, floorV_, std::min(foot_[0].next, foot_[1].next), 14, 18);

    for (int k = 0; k < 2; ++k) foot_[k].pitch += std::clamp(roll(k) - foot_[k].pitch, -18 * dt, 18 * dt);
    // so low that both feet on the floor are in reach
    Sample r = pose();
    double low = 0;
    for (int k = 0; k < 2; ++k) {
        const int th = k ? ThighR : ThighL;
        const double reach = 0.982 * (norm(figure().segments()[th + 1].jointPos) + norm(figure().segments()[th + 2].jointPos));
        const Vec3 d = r.cp[size_t(k)] - (r.o[th] + Vec3{0, 0, sink_} + v_ * std::min(0.04, 0.05 / std::max(0.1, norm(v_))));   // (pose() leaves the ankles it wants there)
        const double flat = std::hypot(d.x, d.y), up = std::sqrt(std::max(0.0, reach * reach - flat * flat));
        foot_[k].strain = foot_[k].down ? std::max(0.0, -d.z - up) : 0;
        low = std::max(low, foot_[k].strain);
    }
    follow(sink_, sinkV_, std::clamp(low, 0.0, 0.25), 44, 22);
    r = pose();
    touchPoints(r);
    r.t = clock_ - 1000;                                      // (before 0, as in a run-up: his steps sound like steps)
    r.vcom = v_;
    r.fist = float(0.5 * ramp(1.7, 3.0, pace_));
    r.cpForce.assign(r.cp.size(), 0.f);
    for (size_t j = 0; j < r.cp.size(); ++j) {
        const int seg = figure().contacts()[j].seg;
        if (seg == FootL || seg == FootR) r.cpForce[j] = foot_[seg == FootR].down && r.cp[seg == FootR ? 6 : 2].z < foot_[seg == FootR].ball.z + 0.007 ? 200.f : 0.f;   // (the ball of the foot is there)
    }
    if (still_ > 0) r = secondaryMotion(r, still_, 0.0, false);
    if (wasOver_ > 0) {
        wasFor_ += dt;
        const double u = ramp(0, wasOver_, wasFor_);
        if (u >= 1) wasOver_ = 0;
        else { const Sample to2 = r; r = mix(was_, to2, u); r.t = to2.t; }
    }
    return r;
}

// How much of walk, jog and run is in it at this speed. [GUESS: where one goes over into the next]
Walker::Mix Walker::gait() const {
    const double a = ramp(1.5, 2.6, pace_), b = ramp(2.9, 4.5, pace_);
    return {{1 - a, a * (1 - b), a * b}};
}
double Walker::of(double Gait::*m) const {
    const Mix g = gait();
    return g[0] * kGaits[0].*m + g[1] * kGaits[1].*m + g[2] * kGaits[2].*m;
}
// column c of a gait table at u (0..1): the swing and stance tables end at 1, the body's goes round
template <size_t N, size_t M> static double read(const double (&t)[N][M], int c, double u) {
    const double x = std::clamp(u, 0.0, 1.0) * double(N - 1);
    const size_t i = std::min(size_t(x), N - 2);
    return mixed(t[i][c], t[i + 1][c], x - double(i));
}
double Walker::swing(int c, double u) const {
    const Mix g = gait();
    return g[0] * read(kGaits[0].swing, c, u) + g[1] * read(kGaits[1].swing, c, u) + g[2] * read(kGaits[2].swing, c, u);
}

// The foot rolls over the floor: heel first, flat, up on its ball; comes back for the next step.
double Walker::roll(int k) const {
    const Foot& q = foot_[k];
    if (!q.down) return amp_ * swing(0, q.u);
    const double duty = of(&Gait::duty), ph = std::fmod(phase_ + 0.5 * k, 1.0);
    const Mix g = gait();
    double pitch = 0;
    const double x = std::clamp(ph / duty, 0.0, 1.0) * 15;
    const int i = std::min(int(x), 14);
    for (int n = 0; n < 3; ++n) pitch += g[size_t(n)] * mixed(kGaits[n].stance[i], kGaits[n].stance[i + 1], x - i);
    const double over = ph > duty ? (ph - duty) / (1 - duty) : 0;   // stays down for once: back to where a step begins
    return amp_ * mixed(pitch, swing(0, 1), over);
}

// Body and legs from where hips, feet and the beat are.
Sample Walker::pose() const {
    // trunk and arms as recorded, a little more of it the faster he goes than the one recorded [GUESS]
    const Mix g = gait();
    double q[23];
    for (int c = 0; c < 23; ++c) {
        const bool arm = c >= 15;
        double v = 0;
        for (int n = 0; n < 3; ++n) {
            const auto& t = kGaits[n];
            const double x = phase_ * 32, more = n == 2 || c < 3 ? 1 : std::clamp(std::sqrt(pace_ / t.speed), 1.0, 1.35);
            const int i = int(x) % 32;
            double mean = 0;
            for (const auto& r : t.body) mean += r[c] / 32;
            v += g[size_t(n)] * (mean + more * (mixed(t.body[i][c], t.body[(i + 1) % 32][c], x - int(x)) - mean));
        }
        const double stands = arm ? (c == 15 ? 0.09 : c == 19 ? -0.09 : c == 18 || c == 22 ? 0.12 : 0) : 0;
        q[c] = mixed(stands, v, amp_);
    }
    const auto turn = [&](int c) { const Vec3 v{q[c], q[c + 1], q[c + 2]}; const double a = norm(v); return a > 1e-9 ? rotAbout(v * (1 / a), a) : Mat3::identity(); };
    Body::Frame f = figure().fk(standingPose());
    const auto& seg = figure().segments();
    const auto put = [&](int i, const Mat3& R) { const int p = seg[size_t(i)].parent; f.o[size_t(i)] = f.o[size_t(p)] + f.R[size_t(p)] * seg[size_t(i)].jointPos; f.R[size_t(i)] = f.R[size_t(p)] * R; };
    put(Abdomen, turn(6));
    put(Thorax, yawed(0.35 * look_) * turn(9));
    put(Head, yawed(0.65 * look_) * turn(12));               // he looks where he is about to go
    for (const int k : {0, 1}) {
        const int up = k ? UpperArmR : UpperArmL;
        put(up, turn(15 + 4 * k));
        put(up + 1, Body::jointRotation(up + 1, {q[18 + 4 * k], 0, kForearmNeutral}));
        put(up + 2, Mat3::identity());
    }
    const double slant = -std::atan(slant_ / 9.81) * 0.8;
    const Mat3 P = yawed(yaw_) * rotAbout({1, 0, 0}, slant) * pitched(1.6 * lean_ * kDeg) * turn(3);
    Sample s;
    const Vec3 side = yawed(yaw_) * Vec3{0, 1, 0};
    const Vec3 hips = Vec3{p_.x, p_.y, floor_ + stand_ + q[2] - sink_} + way(yaw_) * q[0] + side * (q[1] - 0.35 * slant);
    for (int i = 0; i < kNumSeg; ++i) { s.R[i] = P * f.R[i]; s.o[i] = hips + P * f.o[i]; }
    s.cp.resize(2);
    for (int k = 0; k < 2; ++k) {
        const Foot& foot = foot_[k];
        const int th = k ? ThighR : ThighL, sh = th + 1, ft = th + 2;
        const Vec3 heel = figure().contacts()[size_t(k ? 5 : 1)].local, ball = figure().contacts()[size_t(k ? 6 : 2)].local;
        double up = 0;
        if (!foot.down) {
            const double b = std::sin(kPi * std::pow(foot.u, 0.85));
            up = std::max(amp_ * swing(2, foot.u), 0.015 * b * b) + b * b * (0.02 * (1 - amp_) + 0.2 * std::max(0.0, foot.ball.z - foot.from.z));
        }
        const Mat3 level = yawed(foot.yaw), R = level * pitched(foot.pitch);
        const Vec3 on = foot.ball + Vec3{0, 0, up};
        const Vec3 ankle = foot.pitch >= 0 ? on - R * ball : on + level * (heel - ball) - R * heel;
        s.cp[size_t(k)] = ankle;
        const Vec3 hip = s.o[th];
        const double la = norm(figure().segments()[sh].jointPos), lb = norm(figure().segments()[ft].jointPos);
        const Vec3 d = ankle - hip;
        double far = std::max(norm(d) / (la + lb), 0.3);
        if (far > 0.96) far = 0.96 + 0.0385 * (1 - std::exp(-(far - 0.96) / 0.0385));   // (straightens softly, or the knee would snap)
        far *= la + lb;
        const Vec3 down = unit(d);
        // the knee points where foot and hips do
        const Vec3 fwd = way(yaw_ + 0.5 * (foot.yaw - yaw_));
        const Vec3 left{-fwd.y, fwd.x, 0}, across = unit(left - down * dot(left, down));   // (from his left, not from ahead: the heel may come up behind him)
        const Vec3 ahead = cross(across, down) * -1.0;
        const double open = std::acos(std::clamp((la * la + far * far - lb * lb) / (2 * la * far), -1.0, 1.0));
        const Vec3 thigh = down * std::cos(open) + ahead * std::sin(open);
        const Vec3 knee = hip + thigh * la, shin = unit(down * far - thigh * la);
        const auto frame = [&](const Vec3& along2) {          // z up the bone, y to his left
            const Vec3 z = along2 * -1.0, x = unit(cross(across, z));
            Mat3 m;
            for (int r = 0; r < 3; ++r) { const Vec3 c[3] = {x, across, z}; for (int n = 0; n < 3; ++n) m(r, n) = r == 0 ? c[n].x : r == 1 ? c[n].y : c[n].z; }
            return m;
        };
        s.R[th] = frame(thigh); s.R[sh] = frame(shin); s.R[ft] = R;
        s.o[sh] = knee; s.o[ft] = knee + shin * lb;
    }
    return s;
}

// ---------------------------------------------------------------- the camera
Camera Cam::update(const Sample& s, double heading, double speed, double dt) {
    const Vec3 want{s.o[Pelvis].x, s.o[Pelvis].y, s.o[Pelvis].z + 0.28};
    if (!init) { at = want; init = true; }
    const double a = 1 - std::exp(-dt * 9), az = 1 - std::exp(-dt * 4);
    at.x += (want.x - at.x) * a; at.y += (want.y - at.y) * a; at.z += (want.z - at.z) * az;
    byHand = std::max(0.0, byHand - dt);
    // it comes round behind him as he walks; not when he walks towards it
    const double off = around(heading - yaw);
    if (byHand <= 0) yaw = around(yaw + std::sin(off) * std::min(1.0, speed / 1.4) * mixed(0.9, 1.5, ramp(1.5, 3, speed)) * dt);
    const Vec3 back = way(yaw) * (-far * std::cos(tall)) + Vec3{0, 0, far * std::sin(tall)};
    Vec3 eye = at + back;
    // stays in the hall: nearer when there is a wall behind
    double u = 1;
    const auto wall = [&](double from, double by, double lo, double hi) { if (from + by < lo) u = std::min(u, (lo - from) / by); if (from + by > hi) u = std::min(u, (hi - from) / by); };
    wall(at.x, back.x, -46.3, 16.0); wall(at.y, back.y, -12.0, 9.0);
    eye = at + back * std::clamp(u, 0.25, 1.0);
    Camera c;
    c.eye = {float(eye.x), float(eye.y), float(std::max(eye.z, 0.15))};
    c.at = {float(at.x), float(at.y), float(at.z)};
    c.fovy = 0.80f;
    c.znear = 0.3f;
    return c;
}

}  // namespace roam
