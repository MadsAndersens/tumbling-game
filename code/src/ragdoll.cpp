#include "tumble/ragdoll.hpp"
#include <algorithm>
#include <cmath>

namespace tumble {
namespace {
constexpr double kStep = 2.5e-4;      // s
constexpr double kG = 9.81;
constexpr double kFastest = 28;       // rad/s, a joint: 1600 degrees a second [GUESS: no arm is flung about faster]

Quat conj(const Quat& q) { return {q.w, -q.x, -q.y, -q.z}; }
Vec3 turn(const Quat& q, const Vec3& v) {
    const Vec3 u{q.x, q.y, q.z}, t = cross(u, v) * 2.0;
    return v + t * q.w + cross(u, t);
}
Quat quatOf(const Mat3& R) {
    const double tr = R(0, 0) + R(1, 1) + R(2, 2);
    Quat q;
    if (tr > 0) { const double s = std::sqrt(tr + 1) * 2; q = {s / 4, (R(2, 1) - R(1, 2)) / s, (R(0, 2) - R(2, 0)) / s, (R(1, 0) - R(0, 1)) / s}; }
    else if (R(0, 0) > R(1, 1) && R(0, 0) > R(2, 2)) { const double s = std::sqrt(1 + R(0, 0) - R(1, 1) - R(2, 2)) * 2; q = {(R(2, 1) - R(1, 2)) / s, s / 4, (R(0, 1) + R(1, 0)) / s, (R(0, 2) + R(2, 0)) / s}; }
    else if (R(1, 1) > R(2, 2)) { const double s = std::sqrt(1 + R(1, 1) - R(0, 0) - R(2, 2)) * 2; q = {(R(0, 2) - R(2, 0)) / s, (R(0, 1) + R(1, 0)) / s, s / 4, (R(1, 2) + R(2, 1)) / s}; }
    else { const double s = std::sqrt(1 + R(2, 2) - R(0, 0) - R(1, 1)) * 2; q = {(R(1, 0) - R(0, 1)) / s, (R(0, 2) + R(2, 0)) / s, (R(1, 2) + R(2, 1)) / s, s / 4}; }
    return q.normalized();
}
Vec3 vecOf(Quat q) {   // the turn as axis times angle
    if (q.w < 0) q = q * -1.0;
    const Vec3 v{q.x, q.y, q.z};
    const double s = norm(v);
    return s < 1e-9 ? v * 2.0 : v * (2 * std::atan2(s, q.w) / s);
}
Quat quatOfVec(const Vec3& v) {
    const double a = norm(v);
    return a < 1e-9 ? Quat{1, v.x / 2, v.y / 2, v.z / 2}.normalized() : Quat::fromAxisAngle(v, a);
}
double wrap(double a) { while (a > kPi) a -= 2 * kPi; while (a < -kPi) a += 2 * kPi; return a; }
double soft(double u) { u = std::clamp(u, 0.0, 1.0); return u * u * (3 - 2 * u); }
Vec3 mul(const Vec3& a, const Vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

// How far each joint goes. Active ranges of motion, a gymnast's rather than an office
// worker's [GUESS, all of them; between the usual clinical tables and what the clips use].
// Degrees: middle of the range (flexion, abduction), how far from it sideways and forward or
// back, the middle of the turn about the limb and how far from that.
struct Range { int j; double flex, abd, side, fore, turn0, turn; double k, most; };   // k, most: the muscles (N m/rad, N m)
constexpr Range kRange[] = {
    {Lumbar, 14, 0, 18, 32, 0, 18, 260, 220},    {Thoracic, 8, 0, 15, 24, 0, 24, 220, 180},   {Neck, 2, 0, 34, 46, 0, 50, 26, 22},
    {ShoulderL, 86, 17, 85, 112, -34, 70, 60, 60}, {ShoulderR, 86, 17, 85, 112, -34, 70, 60, 60},
    {ElbowL, 70, 0, 1.5, 71, -85, 80, 32, 40},   {ElbowR, 70, 0, 1.5, 71, -85, 80, 32, 40},
    {WristL, 0, 0, 12, 65, 0, 4, 5, 6},          {WristR, 0, 0, 12, 65, 0, 4, 5, 6},
    {HipL, 52, 14, 42, 74, 0, 34, 120, 140},     {HipR, 52, 14, 42, 74, 0, 34, 120, 140},
    {KneeL, 71, 0, 1.5, 71, 0, 4, 80, 110},      {KneeR, 71, 0, 1.5, 71, 0, 4, 80, 110},
    {AnkleL, 12, 0, 10, 40, 0, 8, 18, 25},       {AnkleR, 12, 0, 10, 40, 0, 8, 18, 25},
};

// How far a swing is on the way to the end of the range (1 = there): an ellipse, for a knee or an elbow each way by itself.
bool hinge(double side) { return side < 0.1; }
double outside(const Vec3& s, double sx, double sy) { return hinge(sx) ? std::max(std::fabs(s.x) / sx, std::fabs(s.y) / sy) : std::hypot(s.x / sx, s.y / sy); }

unsigned mix(unsigned x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
double part(unsigned seed, unsigned n) { return mix(seed * 2654435761u + n * 40503u + 17u) / 4294967296.0; }
}  // namespace

Ragdoll::Floor Ragdoll::hall(double e, bool air) {
    Floor f;
    const double b = air ? -2.0 : e - 26;                               // where the track begins
    f.blocks = {
        {b, e, -1, 1, 0, air ? 8000.0 : 11000.0, air ? 4.5 : 4.0},   // the track
        {b - 14, b, -0.75, 0.75, 0, 14000, 1.2},                    // the run-up
        {e, e + 6, -1.5, 1.5, 0, 9000, 2.0},                             // the landing mat
        {e - 36, e, 1, 3, -0.25, 14000, 0.6}, {e - 36, e, -3, -1, -0.25, 14000, 0.6},
        {e - 2, e + 7.2, 1.5, 2.5, -0.09, 12000, 0.8}, {e - 2, e + 7.2, -2.5, -1.5, -0.09, 12000, 0.8},
        {e + 6, e + 7.2, -1.5, 1.5, -0.09, 12000, 0.8},
    };
    return f;
}

Ragdoll::Ragdoll(const Body& body, const Kinematics& from, Floor floor, unsigned seed) : body_(body), floor_(std::move(floor)), seed_(seed) {
    const auto& seg = body_.segments();
    for (int i = 0; i < kNumSeg; ++i) {
        Part& p = p_[i];
        p.x = from.origin[i] + from.R[i] * seg[i].com;
        p.q = quatOf(from.R[i]);
        p.v = from.segVel[i];
        p.w = from.segOmega[i];
        p.m = seg[i].mass; p.im = 1 / p.m;
        // (hands, feet and the thin way round a forearm are too light to be solved in steps like these)
        const Mat3& I = seg[i].inertia;
        p.I = {std::max(I(0, 0), 0.004), std::max(I(1, 1), 0.004), std::max(I(2, 2), 0.004)};
        p.iI = {1 / p.I.x, 1 / p.I.y, 1 / p.I.z};
    }
    for (const Range& g : kRange) {
        Joint j;
        j.b = g.j; j.a = seg[g.j].parent;
        j.ra = seg[g.j].jointPos - seg[j.a].com; j.rb = -seg[g.j].com;
        j.mid = quatOf(Body::jointRotation(g.j, {rad(g.flex), rad(g.abd), 0}));
        j.sx = rad(g.side); j.sy = rad(g.fore); j.tw = rad(g.turn);
        const Mat3 z = Body::jointRotation(g.j, {0, 0, rad(g.turn0)});
        j.tw0 = std::atan2(z(1, 0), z(0, 0));
        j.k = g.k; j.most = g.most;
        const Quat d = conj(j.mid) * (conj(p_[j.a].q) * p_[j.b].q), tw = Quat{d.w, 0, 0, d.z}.normalized();
        const Vec3 s = vecOf(d * conj(tw));
        j.slack = std::max({0.0, outside(s, j.sx, j.sy) - 1, (std::fabs(wrap(2 * std::atan2(tw.z, tw.w) - j.tw0)) - j.tw) / j.tw});
        j_.push_back(j);
        first_[g.j] = Body::jointAngles(g.j, from.R[j.a].transpose() * from.R[j.b]);
    }
    want_ = first_;

    // Where he touches the floor: the engine's own points first (palm, heel, ball and toe of each side)
    auto ball = [&](int s, Vec3 at, double r) { balls_.push_back({s, at - seg[s].com, r, {}}); };
    for (const auto& c : body_.contacts()) ball(c.seg, c.local, 0.0);
    for (double y : {0.08, -0.08}) ball(Pelvis, {-0.035, y, -0.02}, 0.095);
    ball(Abdomen, {0.0, 0, 0.09}, 0.105);
    for (double y : {0.10, -0.10}) ball(Thorax, {-0.01, y, 0.07}, 0.105);
    ball(Head, {0.015, 0, 0.19}, 0.10);
    for (int k : {ShankL, ShankR}) ball(k, {0.005, 0, 0}, 0.055);
    for (int k : {ShankL, ShankR}) ball(k, seg[k].distal * 0.5, 0.045);
    for (int k : {ForearmL, ForearmR}) ball(k, {0, 0, 0}, 0.042);
    for (int k : {UpperArmL, UpperArmR}) ball(k, {0, 0, -0.01}, 0.055);
    for (int k : {ThighL, ThighR}) ball(k, seg[k].distal * 0.45, 0.075);
    for (int k : {HandL, HandR}) ball(k, seg[k].distal * 0.85, 0.012);

    // ... and himself: arms and legs against the trunk, the head and each other
    auto limb = [&](int s, Vec3 a, Vec3 b, double r) { limbs_.push_back({s, a - seg[s].com, b - seg[s].com, r}); return (int)limbs_.size() - 1; };
    const int hips = limb(Pelvis, {-0.01, 0.07, 0.03}, {-0.01, -0.07, 0.03}, 0.095), waist = limb(Abdomen, {0, 0.045, 0.1}, {0, -0.045, 0.1}, 0.095),
              chest = limb(Thorax, {0, 0.08, 0.06}, {0, -0.08, 0.06}, 0.105), head = limb(Head, {0.015, 0, 0.13}, {0.015, 0, 0.20}, 0.092);
    int thigh[2], shank[2], foot[2], fore[2], hand[2];
    for (int k : {0, 1}) {
        const int d = 3 * k;
        thigh[k] = limb(ThighL + d, seg[ThighL + d].distal * 0.3, seg[ThighL + d].distal, 0.062);
        shank[k] = limb(ShankL + d, {0, 0, -0.03}, seg[ShankL + d].distal, 0.045);
        foot[k] = limb(FootL + d, {-0.02, 0, -0.04}, {0.13, 0, -0.05}, 0.035);
        fore[k] = limb(ForearmL + d, {}, seg[ForearmL + d].distal, 0.036);
        hand[k] = limb(HandL + d, {0, 0, -0.03}, seg[HandL + d].distal * 0.8, 0.025);
    }
    auto pair = [&](int a, int b) { pairs_.push_back({a, b, 1e9}); };
    pair(thigh[0], thigh[1]); pair(shank[0], shank[1]); pair(foot[0], foot[1]); pair(thigh[0], shank[1]); pair(thigh[1], shank[0]);
    pair(shank[0], foot[1]); pair(shank[1], foot[0]); pair(fore[0], fore[1]); pair(hand[0], hand[1]); pair(fore[0], hand[1]); pair(fore[1], hand[0]);
    for (int k : {0, 1}) {
        for (int part : {fore[k], hand[k]}) for (int o : {hips, waist, chest, head, thigh[0], thigh[1], shank[0], shank[1]}) pair(part, o);
        for (int o : {waist, chest, head}) { pair(shank[k], o); pair(foot[k], o); }
        pair(thigh[k], chest); pair(thigh[k], head); pair(foot[k], hips); pair(foot[k], thigh[k]);
    }
    bodyForces();   // (notes how deep they are in each other already)
    double m = 0;
    for (const Part& p : p_) { com_ += p.x * p.m; vcom_ += p.v * p.m; m += p.m; }
    com_ *= 1 / m; vcom_ *= 1 / m;
}

// Springs that keep one part out of another.
void Ragdoll::bodyForces() {
    for (Pair& c : pairs_) {
        const Limb &A = limbs_[c.a], &B = limbs_[c.b];
        Part &p = p_[A.seg], &q = p_[B.seg];
        const Vec3 a0 = p.x + turn(p.q, A.a), a1 = p.x + turn(p.q, A.b), b0 = q.x + turn(q.q, B.a), b1 = q.x + turn(q.q, B.b);
        const Vec3 u = a1 - a0, v = b1 - b0, w = a0 - b0;
        const double a = dot(u, u), b = dot(u, v), e = dot(v, v), d = dot(u, w), f = dot(v, w), den = a * e - b * b;
        double s = den > 1e-9 ? std::clamp((b * f - e * d) / den, 0.0, 1.0) : 0.5;
        double r = std::clamp((b * s + f) / e, 0.0, 1.0);
        s = std::clamp((b * r - d) / a, 0.0, 1.0);
        const Vec3 pa = a0 + u * s, pb = b0 + v * r, n = pa - pb;
        const double far = norm(n);
        double deep = A.r + B.r - far;
        if (c.slack > 1e8) c.slack = std::max(0.0, deep);
        deep -= c.slack;
        if (deep <= 0 || far < 1e-6) continue;
        const Vec3 dir = n / far;
        const double closing = -dot(p.v + cross(p.w, pa - p.x) - q.v - cross(q.w, pb - q.x), dir), m = 1 / (p.im + q.im);
        const double F = std::clamp(std::min(16000.0, 7000 * m) * deep + 80 * m * closing, 0.0, 250 * m);   // (a hand he lies on is not shot out from under him)
        push(p, pa, dir * F);
        push(q, pb, dir * -F);
    }
}

void Ragdoll::floorForces() {
    bool down = false;
    double spring = 0;
    for (Ball& b : balls_) {
        Part& p = p_[b.seg];
        const Vec3 at = p.x + turn(p.q, b.at);
        // the block he is deepest in, the way out of it
        double deep = at.z - b.r < floor_.ground ? floor_.ground - (at.z - b.r) : 0, k = 80000, bounce = 0;
        Vec3 n{0, 0, 1};
        bool top = false, gives = false;
        for (const Block& B : floor_.blocks) {
            if (at.z - b.r >= B.z || at.x < B.x0 - b.r || at.x > B.x1 + b.r || at.y < B.y0 - b.r || at.y > B.y1 + b.r) continue;
            const Vec3 to{std::clamp(at.x, B.x0, B.x1), std::clamp(at.y, B.y0, B.y1), std::min(at.z, B.z)};
            const Vec3 out = at - to;
            const double far = norm(out);
            double d; Vec3 way{0, 0, 1};
            if (far > 1e-6) { d = b.r - far; way = out / far; }
            else {   // his middle is inside: up, or out at a side that no other block goes on from
                d = B.z - at.z + b.r;
                const double side = std::min(at.y - B.y0, B.y1 - at.y);
                if (B.z - at.z > 0.14 && side < 0.1) { d = side + b.r; way = {0, at.y - B.y0 < B.y1 - at.y ? -1.0 : 1.0, 0}; }
            }
            if (d > deep) { deep = d; n = way; k = B.k; bounce = B.bounce; top = way.z > 0.7 && B.z == 0; gives = B.z == 0; }
        }
        b.f = 0; b.top = top; b.deep = deep;
        if (deep <= 0) { b.on = false; continue; }
        down = true;
        const Vec3 foot = at - n * b.r, v = p.v + cross(p.w, foot - p.x);
        const double vn = dot(v, n);
        if (!b.on) { b.on = true; b.anchor = foot; }
        // light parts on softer springs: a hand is not thrown about like the trunk
        const double stiff = k * std::min(1.0, 0.12 + p.m / 6);
        const double gain = vn > 0 ? (bounces_ < 2 ? 0.5 : 0.12) : 1;   // (coming up again it pushes less: he is not a ball)
        if (top && bounce > spring) spring = bounce;
        double F = stiff * deep * (1 + deep / (gives ? 0.08 : 0.03)) * gain + (vn < 0 ? -vn * stiff * 0.004 : 0);
        F = std::min(F, 9000.0);
        b.f = F * n.z;
        if (n.z < 0.7 && at.z - b.r < floor_.ground) push(p, at - Vec3{0, 0, b.r}, Vec3{0, 0, stiff * (floor_.ground - at.z + b.r)});   // (against the side of a block, but on the floor as well)
        // friction: a spring to where he touched it, that slips
        const double mu = b.seg == Head ? 0.35 : 0.55;
        Vec3 d = foot - b.anchor, vt = v - n * vn;
        d -= n * dot(d, n);
        const double kt = 0.6 * stiff;
        Vec3 T = d * -kt - vt * std::min(0.04 * p.m / kStep, 0.02 * stiff);
        const double most = mu * F, size = norm(T);
        if (size > most) { T *= most / size; b.anchor = foot + T * (1 / kt); }
        push(p, foot, n * F + T);
    }
    // Pressed in as far as he goes, it throws him up again, all of him at once: the first time
    // with the block's full speed, then with less and less.
    if (vcom_.z < -0.8) loaded_ = true;
    if (loaded_ && spring > 0 && vcom_.z > -0.4 && t_ > 0.08) {
        const double goal = bounces_ > 2 || t_ > 2 ? 0 : launch_ * spring * (bounces_ == 0 ? 1 : bounces_ == 1 ? 0.6 : 0.35);
        if (vcom_.z >= 0.95 * goal) { loaded_ = false; ++bounces_; }
        else for (Part& p : p_) p.F += Vec3{0, 0, p.m * (kG + std::min(75.0, 60 * (goal - vcom_.z)))};
    }
    wasDown_ = down;
    air_ = down ? 0 : air_ + kStep;
}

// What he does with himself. For a moment he still holds the shape he came down in. On the
// floor he is limp, only his chin stays in. Thrown up again he windmills with his arms and
// kicks. And when he lies still: a wave, or his head comes up and drops again.
void Ragdoll::muscles() {
    const double w0 = 1 - soft((t_ - 0.03) / 0.14);
    Pose q;
    q[Lumbar] = {0.25, 0, 0}; q[Thoracic] = {0.2, 0, 0}; q[Neck] = {0.35, 0, 0};
    for (int s : {ShoulderL, ShoulderR}) q[s] = {0.9, 0.7, -0.5};
    for (int e : {ElbowL, ElbowR}) q[e] = {0.7, 0, kForearmNeutral};
    for (int h : {HipL, HipR}) q[h] = {0.5, 0.25, 0};
    for (int k : {KneeL, KneeR}) q[k] = {0.7, 0, 0};
    for (int a : {AnkleL, AnkleR}) q[a] = {0.4, 0, 0};
    double tone = 0.10;
    const double up = rest_ < 0 ? soft((air_ - 0.04) / 0.10) * soft((com_.z - 0.45) / 0.2) : 0;
    if (up > 0) {
        const double speed = 13 + 5 * part(seed_, 1), ph = 2 * kPi * part(seed_, 2), odd = 2.2 + 1.6 * part(seed_, 3);
        for (int s : {0, 1}) {
            const double a = speed * t_ + ph + s * odd;
            q[s ? ShoulderR : ShoulderL] = {1.5 + 1.25 * std::sin(a), 0.75 + 0.55 * std::cos(a), -0.5};
            q[s ? ElbowR : ElbowL] = {0.45 + 0.35 * std::sin(a + 1), 0, kForearmNeutral};
            const double l = 0.75 * speed * t_ + ph + s * kPi;
            q[s ? HipR : HipL] = {0.65 + 0.75 * std::sin(l), 0.35, 0};
            q[s ? KneeR : KneeL] = {0.9 + 0.65 * std::sin(l - 1.2), 0, 0};
        }
        q[Neck] = {-0.15, 0, 0};
        tone += up * 0.75;
    }
    if (rest_ >= 0) {
        // (limp but for what he shows; each part comes on and goes again)
        const double s = t_ - rest_, how = part(seed_, 5);
        const int arm = part(seed_, 6) < 0.5 ? 0 : 1;
        const double on = soft((s - 0.15) / 0.35) * (1 - soft((s - 1.3) / 0.2));
        tone = 0.06;
        if (onBack_) {
            // an arm straight up in the air, waving: he is all right
            q[arm ? ShoulderR : ShoulderL] = {1.45, 0.25 + 0.3 * std::sin(11 * s), -0.6};
            q[arm ? ElbowR : ElbowL] = {0.15, 0, kForearmNeutral};
            show_ = {{arm ? ShoulderR : ShoulderL, on}, {arm ? ElbowR : ElbowL, on}, {Neck, 0.7 * on}};
            q[Neck] = {0.6, 0, 0};
            if (how < 0.35) { const int leg = arm ? KneeL : KneeR, hip = arm ? HipL : HipR; q[hip] = {1.1, 0.1, 0}; q[leg] = {0.25, 0, 0}; show_.push_back({hip, 0.8 * on}); show_.push_back({leg, 0.8 * on}); }
        } else {
            // on his front: the head comes up, looks about, and drops; a foot goes up behind him
            q[Neck] = {-0.75, 0, 0.5 * std::sin(5 * s)};
            q[Thoracic] = {-0.15, 0, 0};
            const int knee = arm ? KneeR : KneeL;
            q[knee] = {1.7 + 0.25 * std::sin(9 * s), 0, 0};
            show_ = {{Neck, on}, {Thoracic, 0.6 * on}, {knee, 0.7 * on}};
        }
    }
    want_ = Pose::lerp(q, first_, w0);
    tone_ = tone + (0.55 - tone) * w0;
}

void Ragdoll::turnPair(Part& a, Part& b, const Vec3& r, double h, double compliance, double most) {
    const double c = norm(r);
    if (c < 1e-9) return;
    const Vec3 n = r / c, na = turn(conj(a.q), n), nb = turn(conj(b.q), n);
    const double w = dot(mul(na, na), a.iI) + dot(mul(nb, nb), b.iI);
    double l = c / (w + compliance / (h * h));
    l = std::min(l, most * h * h);
    const Vec3 da = turn(a.q, mul(na, a.iI)) * -l, db = turn(b.q, mul(nb, b.iI)) * l;
    a.q = (a.q + (Quat{0, da.x, da.y, da.z} * a.q) * 0.5).normalized();
    b.q = (b.q + (Quat{0, db.x, db.y, db.z} * b.q) * 0.5).normalized();
}

void Ragdoll::solveJoint(Joint& j, double h) {
    Part &a = p_[j.a], &b = p_[j.b];
    // muscles
    double tone = tone_;
    for (const auto& s : show_) if (s.first == j.b) tone = std::max(tone, s.second);
    if (tone > 0) {
        const Quat to = a.q * goal_[j.b];
        turnPair(a, b, vecOf(to * conj(b.q)), h, 1 / (j.k * tone), j.most * tone);
    }
    // how far it goes: the limb is swung back square to its length, and turned back about the line
    // half way between it and the middle of its range (any other way round would add speed)
    const Quat base = a.q * j.mid, d = conj(base) * b.q;
    const double n = std::hypot(d.w, d.z), room = 1 + j.slack;
    if (n > 0.05) {
        const Quat tw{d.w / n, 0, 0, d.z / n};
        const double off = wrap(2 * std::atan2(tw.z, tw.w) - j.tw0), most = j.tw * room, back = std::clamp(off, -most, most) - off;
        if (back != 0) {
            const Vec3 half = turn(base, {0, 0, 1}) + turn(b.q, {0, 0, 1});
            turnPair(a, b, normalized(half) * (back * std::min(1.0, 0.5 * norm(half))), h, 1e-5, 1e9);
        }
        Vec3 s = vecOf(d * conj(tw));
        const double over = outside(s, j.sx, j.sy) / room;
        if (over > 1) {
            if (hinge(j.sx)) s = {std::clamp(s.x, -j.sx * room, j.sx * room), std::clamp(s.y, -j.sy * room, j.sy * room), 0};
            else s *= 1 / over;
            const Vec3 is = turn(b.q, {0, 0, 1}), to = turn(a.q * j.mid, turn(quatOfVec(s), {0, 0, 1})), x = cross(is, to);
            const double sn = norm(x);
            if (sn > 1e-9) turnPair(a, b, x * (std::atan2(sn, dot(is, to)) / sn), h, 1e-5, 1e9);
        }
    }
    // together
    const Vec3 ra = turn(a.q, j.ra), rb = turn(b.q, j.rb), gap = b.x + rb - a.x - ra;
    const double c = norm(gap);
    if (c < 1e-12) return;
    const Vec3 dir = gap / c, na = turn(conj(a.q), cross(ra, dir)), nb = turn(conj(b.q), cross(rb, dir));
    const double w = a.im + b.im + dot(mul(na, na), a.iI) + dot(mul(nb, nb), b.iI);
    const Vec3 P = dir * (c / w);
    a.x += P * a.im; b.x -= P * b.im;
    const Vec3 da = turn(a.q, mul(turn(conj(a.q), cross(ra, P)), a.iI)), db = turn(b.q, mul(turn(conj(b.q), cross(rb, P)), b.iI)) * -1.0;
    a.q = (a.q + (Quat{0, da.x, da.y, da.z} * a.q) * 0.5).normalized();
    b.q = (b.q + (Quat{0, db.x, db.y, db.z} * b.q) * 0.5).normalized();
}

void Ragdoll::substep(double h) {
    for (Part& p : p_) p.F = p.T = {};
    floorForces();
    bodyForces();
    std::array<Vec3, kNumSeg> x0; std::array<Quat, kNumSeg> q0;
    for (int i = 0; i < kNumSeg; ++i) {
        Part& p = p_[i];
        x0[i] = p.x; q0[i] = p.q;
        p.v += (p.F * p.im + Vec3{0, 0, -kG}) * h;
        p.x += p.v * h;
        const Vec3 w = turn(conj(p.q), p.w), T = turn(conj(p.q), p.T);
        p.w = turn(p.q, w + mul(T - cross(w, mul(p.I, w)), p.iI) * h);
        p.q = (p.q + p.q.derivWorld(p.w) * h).normalized();
    }
    for (Joint& j : j_) solveJoint(j, h);
    for (int i = kNumSeg - 2; i >= 0; --i) solveJoint(j_[i], h);
    for (int i = 0; i < kNumSeg; ++i) {
        Part& p = p_[i];
        p.v = (p.x - x0[i]) / h;
        p.w = vecOf(p.q * conj(q0[i])) / h;
    }
    // the joints rub, more so when he is to lie still
    const double calm = rest_ < 0 ? (wasDown_ ? 9 + 5 * std::max(std::min(bounces_, 3), t_ > 1.5 ? 3 : 0) : 3) : t_ - rest_ < 1.45 ? 20 : 60;
    const auto& seg = body_.segments();
    for (Joint& j : j_) {
        Part &a = p_[j.a], &b = p_[j.b];
        const Vec3 d = b.w - a.w;
        const double c = norm(d);
        if (c < 1e-9) continue;
        const Vec3 n = d / c, na = turn(conj(a.q), n), nb = turn(conj(b.q), n);
        const double w = dot(mul(na, na), a.iI) + dot(mul(nb, nb), b.iI), rub = seg[j.b].distal.z > -0.2 && j.b > Head ? calm + 60 : calm;   // (hands and feet are stiffer: they are light)
        const double l = std::max(c * std::min(1.0, rub * h), c - kFastest) / w;
        a.w += turn(a.q, mul(na, a.iI)) * l;
        b.w -= turn(b.q, mul(nb, b.iI)) * l;
        j.slack *= 1 - 7 * h;
    }
    for (Pair& c : pairs_) c.slack *= 1 - 5 * h;
    if (wasDown_ && (bounces_ > 1 || t_ > 1.5))   // (what is left of the turning rubs off on the floor)
        for (Part& p : p_) p.w *= 1 - 3 * h;
    if (rest_ >= 0) {   // (and the show over, he comes to lie quite still)
        const double keep = 1 - 25 * h * soft((t_ - rest_ - 1.45) / 0.3);
        for (Part& p : p_) { p.v *= keep; p.w *= keep; }
    }
    Vec3 c, v; double m = 0;
    for (const Part& p : p_) { c += p.x * p.m; v += p.v * p.m; m += p.m; }
    com_ = c / m; vcom_ = v / m;
    t_ += h;
}

void Ragdoll::step(double dt) {
    if (done_) return;
    const int n = std::max(1, (int)std::lround(dt / kStep));
    launch_ = 0.8 + 0.4 * part(seed_, 4);
    show_.clear();
    muscles();
    for (int j = 1; j < kNumSeg; ++j) goal_[j] = quatOf(Body::jointRotation(j, want_[j]));
    for (int i = 0; i < n; ++i) substep(dt / n);
    const double fast = fastest();
    still_ = wasDown_ && norm(vcom_) < 0.35 && fast < 1.6 ? still_ + dt : 0;
    if (rest_ < 0 && (still_ > 0.12 || t_ > 2.9)) {
        rest_ = t_;
        onBack_ = p_[Thorax].q.toMat()(2, 0) > -0.1;
    }
    if (rest_ >= 0 && t_ - rest_ > 1.8 && (fast < 0.12 || t_ - rest_ > 2.5)) done_ = true;
}

double Ragdoll::fastest() const {
    double v = 0;
    for (const Part& p : p_) v = std::max(v, norm(p.v));
    return v;
}
double Ragdoll::jointGap() const {
    double g = 0;
    for (const Joint& j : j_) g = std::max(g, norm(p_[j.b].x + turn(p_[j.b].q, j.rb) - p_[j.a].x - turn(p_[j.a].q, j.ra)));
    return g;
}

Ragdoll::View Ragdoll::view() const {
    View v;
    const auto& seg = body_.segments();
    for (int i = 0; i < kNumSeg; ++i) {
        v.R[i] = p_[i].q.toMat();
        v.origin[i] = i ? v.origin[seg[i].parent] + v.R[seg[i].parent] * seg[i].jointPos : p_[i].x - v.R[i] * seg[i].com;
    }
    v.com = com_; v.vcom = vcom_;
    for (const Ball& b : balls_) {
        Vec3 at = p_[b.seg].x + turn(p_[b.seg].q, b.at);
        // (beside the track he is lower than its top without pressing it in)
        at.z = b.on && b.top ? -b.deep : std::max(0.03, at.z - b.r);
        v.cp.push_back(at);
        v.force.push_back(b.f);
    }
    return v;
}

}  // namespace tumble
