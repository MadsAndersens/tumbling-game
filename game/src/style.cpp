#include "style.hpp"
#include "tumble_figure/bone_pose.hpp"
#include <algorithm>
#include <cmath>

using namespace tumble;

namespace style {
namespace {

constexpr double kDeg = kPi / 180, kG = 9.81;

double ramp(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
const Body& body() { static const Body b; return b; }

Vec3 comOf(const std::array<Mat3, kNumSeg>& R, const std::array<Vec3, kNumSeg>& o) {
    Vec3 c;
    double m = 0;
    for (int i = 0; i < kNumSeg; ++i) {
        const Segment& g = body().segments()[size_t(i)];
        c = c + (o[size_t(i)] + R[size_t(i)] * g.com) * g.mass;
        m += g.mass;
    }
    return c * (1 / m);
}
Vec3 unit(const Vec3& v) { const double n = norm(v); return n > 1e-9 ? v * (1 / n) : Vec3{0, 0, 1}; }
Mat3 about(const Vec3& axis, double a) {
    const double c = std::cos(a), s = std::sin(a), k = 1 - c;
    Mat3 r;
    r(0, 0) = c + axis.x * axis.x * k;          r(0, 1) = axis.x * axis.y * k - axis.z * s; r(0, 2) = axis.x * axis.z * k + axis.y * s;
    r(1, 0) = axis.y * axis.x * k + axis.z * s; r(1, 1) = c + axis.y * axis.y * k;          r(1, 2) = axis.y * axis.z * k - axis.x * s;
    r(2, 0) = axis.z * axis.x * k - axis.y * s; r(2, 1) = axis.z * axis.y * k + axis.x * s; r(2, 2) = c + axis.z * axis.z * k;
    return r;
}
// The smallest turn that brings direction a to b.
Mat3 swing(const Vec3& a, const Vec3& b) {
    const Vec3 u = unit(a), v = unit(b), x = cross(u, v);
    const double s = norm(x), c = std::clamp(dot(u, v), -1.0, 1.0);
    return s < 1e-9 ? Mat3::identity() : about(x * (1 / s), std::atan2(s, c));
}

// Turns the elbow and then the whole arm so that the hand joint is at `to` (or as near as it reaches).
void reach(std::array<Mat3, kNumSeg>& R, std::array<Vec3, kNumSeg>& o, int upper, const Vec3& to) {
    const size_t u = size_t(upper), f = u + 1, h = u + 2;
    const Vec3 s = o[u];
    const double a = norm(o[f] - s), b = norm(o[h] - o[f]);
    // stretched further it comes to a straight arm gently, and one that is straight already stays so:
    // near straight, a millimetre at the hand is several degrees at the elbow and would be a twitch
    const double is = norm(o[h] - s), room = std::max(0.0, a + b - 0.002 - is), soft = 0.4 * room;
    double want = std::max(norm(to - s), std::fabs(a - b) + 0.02);
    if (want > is + room - soft) want = room < 1e-6 ? is : is + room - soft * std::exp(-(want - is - room + soft) / soft);
    const Vec3 ue = o[f] - s, eh = o[h] - o[f];
    const Vec3 axis = R[u].col(1) * -1.0;                            // the elbow is a hinge
    const double now = std::acos(std::clamp(dot(unit(ue), unit(eh)), -1.0, 1.0));
    double then = std::acos(std::clamp((want * want - a * a - b * b) / (2 * a * b), -1.0, 1.0));
    // out of a straight arm the bend starts gently too (the hand comes to its place as the arm folds)
    const double ease = 24 * kDeg * (1 - ramp(20 * kDeg, 60 * kDeg, now));
    if (then > now && ease > 1e-6) then -= ease * (1 - std::exp(-(then - now) / ease));
    const Mat3 bend = about(axis, then - now);
    R[f] = bend * R[f];
    R[h] = bend * R[h];
    o[h] = o[f] + bend * eh;
    const Mat3 turn = swing(o[h] - s, to - s);
    for (size_t i : {u, f, h}) R[i] = turn * R[i];
    o[f] = s + turn * ue;
    o[h] = o[f] + turn * (bend * eh);
}

}  // namespace

double whipHeight(const Style& st) { return 1 + (st.whipHeight < 0 ? 0.15 : 0.20) * std::clamp(double(st.whipHeight), -1.0, 1.0); }

// How far each thigh is out to the side in a tuck (degrees; 7 in the clips, 29 in the engine's triple).
double kneesOut(const Style& st) {
    const double k = std::clamp(double(st.knees), -1.0, 1.0);
    return k < 0 ? 16 - 16 * k : 16 - 5 * k;
}

Shape shapeOf(const Sample& s) {
    Shape q;
    // seconds since the feet left the floor and until they are down, from the flight of the centre of mass
    const double z = s.com.z, vz = s.vcom.z;
    auto root = [&](double from) { return std::sqrt(std::max(0.0, vz * vz + 2 * kG * (z - from))); };
    const double since = z > 0.90 || vz < 0 ? (root(0.90) - vz) / kG : 0;
    q.left = (vz + root(0.80)) / kG;
    q.air = z < 0.80 && vz <= 0 ? 0 : ramp(0.02, 0.17, since) * ramp(0.06, 0.18, q.left);
    // and only well off the floor: ankles and hands
    q.air *= ramp(0.17, 0.42, std::min(s.o[FootL].z, s.o[FootR].z)) * ramp(0.06, 0.26, std::min(s.o[HandL].z, s.o[HandR].z));
    if (q.air <= 0) return q;
    const Vec3 hl = Body::jointAngles(HipL, s.R[Pelvis].transpose() * s.R[ThighL]), hr = Body::jointAngles(HipR, s.R[Pelvis].transpose() * s.R[ThighR]);
    const Vec3 kl = Body::jointAngles(KneeL, s.R[ThighL].transpose() * s.R[ShankL]), kr = Body::jointAngles(KneeR, s.R[ThighR].transpose() * s.R[ShankR]);
    const double hip = 0.5 * (hl.x + hr.x) / kDeg, knee = 0.5 * (kl.x + kr.x) / kDeg;
    q.open = 1 - ramp(15, 75, hip);
    q.tuck = ramp(50, 105, hip) * ramp(40, 95, knee);
    q.pike = ramp(45, 100, hip) * (1 - ramp(15, 55, knee));
    const double top = z + vz * vz / (2 * kG);                   // the top of this flight
    q.whip = 1 - ramp(1.62, 1.85, top);                          // whips stay low
    // a tuck after a full twist, and so high that a triple is within reach
    q.behind = ramp(25, 110, knee) * ramp(0.6, 0.95, s.twist) * ramp(3.05, 3.2, top);
    return q;
}

namespace {
// The full-in triffis: with two more somersaults to go after the full twist he does not get round his shins any more.
// The hands go down the outside of the thighs and in behind the knees, and the tuck is looser and rounder [Mads,
// 2026-12-29]. Set by eye after one seen from the side in the broadcast of the Face Off League final 2025; the way
// there and off again, clear of the legs, is our own [GUESS].
struct Hold { double tuck = 0, down = 0, knees = 0; };   // 0..1: this tuck, arms down beside the thighs, hands behind the knees
Hold behindKnees(std::array<Vec3, kNumSeg>& a, const Shape& q) {
    Hold h;
    h.tuck = q.air * q.behind;
    if (h.tuck <= 0) return h;
    const double hips = 0.5 * (a[HipL].x + a[HipR].x) / kDeg, elbows = 0.5 * (a[ElbowL].x + a[ElbowR].x) / kDeg;
    const double wrapped = ramp(80, 134, elbows), open = 1 - ramp(58, 96, hips);   // the arms still in for the twist; letting go
    h.down = h.tuck * (1 - wrapped);
    h.knees = h.down * ramp(50, 99, hips) * (1 - ramp(60, 126, elbows));
    // joint angles in degrees: bend, out to the side, turn
    auto to = [&](int j, const Vec3& deg, double w) { a[size_t(j)] = a[size_t(j)] + (deg * kDeg - a[size_t(j)]) * w; };
    auto atMost = [&](int j, double deg) {
        const double over = a[size_t(j)].x - deg * kDeg, soft = 5 * kDeg;
        a[size_t(j)].x -= h.tuck * 0.5 * (over + std::sqrt(over * over + soft * soft));
    };
    const double round = h.tuck * ramp(52, 97, hips);
    to(Lumbar, {51, 0, 0}, round);
    to(Thoracic, {29, 0, 0}, round);
    to(Neck, {-6, 0, 0}, round);
    // on the way the arms go out to the side a little, 10 degrees down and 16 off, so that the hands pass outside the legs
    const double aside = h.tuck * 4 * (10 * wrapped * (1 - wrapped) + 16 * open * (1 - open) * (1 - ramp(60, 90, elbows)));
    for (int side = 0; side < 2; ++side) {
        const int shoulder = side ? ShoulderR : ShoulderL, elbow = side ? ElbowR : ElbowL, wrist = side ? WristR : WristL;
        atMost(side ? HipR : HipL, 80);
        atMost(side ? KneeR : KneeL, 85);
        to(shoulder, {40, 29, -64}, h.down);
        to(elbow, {std::min(38.0, elbows), 0, -8}, h.down);
        to(wrist, {12, 0, 0}, h.down);
        to(shoulder, {61, 38, -76}, h.knees);
        to(elbow, {65, 0, 4}, h.knees);
        to(wrist, {43, 0, 0}, h.knees);
        a[size_t(shoulder)].y += aside * kDeg;
    }
    return h;
}

Sample shape(const Sample& s, const Style& st) {
    const double loose = 1 - std::clamp(double(s.form), 0.0, 1.0);
    const Shape q = shapeOf(s);
    const double turned = ramp(0, 0.4, s.twist);
    if (q.air <= 0.001 || (st.plain() && loose < 0.005 && q.tuck <= 0.001 && turned <= 0)) return s;
    std::array<Vec3, kNumSeg> a{};
    const auto& seg = body().segments();
    for (int i = 1; i < kNumSeg; ++i) a[size_t(i)] = Body::jointAngles(i, s.R[size_t(seg[size_t(i)].parent)].transpose() * s.R[size_t(i)]);

    // back: positive = arched. Not in a salto with a twist: that goes as he begins to turn
    const double arch = q.air * q.open * (1 - turned) * (q.whip * st.whipArch + (1 - q.whip) * st.layoutArch);
    const double back = arch > 0 ? arch * 1.0 : arch * 0.75;
    a[Lumbar].x -= back * 13 * kDeg;
    a[Thoracic].x -= back * 11 * kDeg;
    a[Neck].x -= back * 8 * kDeg;
    // straight he twists without an arch, whatever the style: first the back goes flat, until just before he lands,
    // then with the arms in the shoulders come forward and the chin goes down [Mads, 2026-12-25; how far: GUESS]
    if (const double flat = q.air * q.open * turned * ramp(0.06, 0.35, q.left); flat > 0) {
        const double in = ramp(0.1, 0.7, s.twist) * ramp(40 * kDeg, 110 * kDeg, 0.5 * (a[ElbowL].x + a[ElbowR].x));
        const std::pair<int, double> forward[] = {{Lumbar, 4.5}, {Thoracic, 13}, {Neck, 11}};
        for (const auto& [j, most] : forward) {
            const double more = in * most * kDeg - a[size_t(j)].x;
            a[size_t(j)].x += flat * 0.5 * (more + std::sqrt(more * more + 0.0025));   // (bent forward further already he stays)
        }
    }
    // ... and his legs stay closed as in a layout: with his arms in the engine holds them as far apart as his hips
    const double shut = q.air * q.open * ramp(0, 0.1, s.twist) * ramp(0.06, 0.35, q.left);
    for (int j : {int(HipL), int(HipR)}) a[size_t(j)].y -= shut * std::max(0.0, a[size_t(j)].y + 2.3 * kDeg);
    const Hold behind = behindKnees(a, q);
    const double tight = st.tuck * (1 - 0.5 * behind.tuck);     // (loose there anyway: his style shows half as much)
    // legs: the thighs go behind in an arch, a little in front when hollow
    const double fold = q.air * (q.pike * st.pike * (st.pike > 0 ? 7 : 14) + q.tuck * tight * (tight > 0 ? 9 : 17));
    const double round = q.air * (q.pike * st.pike * (st.pike > 0 ? 3 : 5) + q.tuck * tight * (tight > 0 ? 6 : 8));
    a[Lumbar].x += round * kDeg;
    a[Thoracic].x += 0.6 * round * kDeg;
    for (int j : {int(HipL), int(HipR)}) {
        a[size_t(j)].x += (fold - back * 11) * kDeg;
        // knees a little apart in every tuck, as Mads finds it most real; wide is the cowboy
        Vec3& hip = a[size_t(j)];
        const double more = kneesOut(st) * kDeg - hip.y;
        // the engine opens them itself when he goes for three: up to the angle, not on top of it
        const double out = q.air * q.tuck * (more > 0 ? more : more * 0.5 * std::max(0.0, double(st.knees)));
        hip.y += out;
        hip.z += 0.28 * out;    // the shins come along, so the feet stay closer than the knees (as kneesApart in the engine)
    }
    for (int j : {int(KneeL), int(KneeR)}) {
        double& knee = a[size_t(j)].x;
        knee = std::clamp(knee + (q.air * q.tuck * tight * (tight > 0 ? 12 : 18) + std::max(0.0, back) * 6) * kDeg, 0.0, std::max(knee, 148 * kDeg));
    }

    // a beginner's form: knees soft, legs a little apart [GUESS]
    if (loose > 0) {
        const double k = q.air * loose, line = k * std::max(q.open, q.pike);
        for (int j : {int(HipL), int(HipR)}) a[size_t(j)].y += line * 4.5 * kDeg;
        a[KneeL].x += line * 17 * kDeg;
        a[KneeR].x += line * 12 * kDeg;
        a[HipL].x += line * 5 * kDeg;
    }

    Sample r = s;
    for (int i = 1; i < kNumSeg; ++i) {
        const size_t n = size_t(i), p = size_t(seg[n].parent);
        r.R[n] = r.R[p] * Body::jointRotation(i, a[n]);
        r.o[n] = r.o[p] + r.R[p] * seg[n].jointPos;
    }
    // arms beside the body in a stretched salto: wider or closer. Not when they are up, in front, or wrapped for a twist
    for (int side = 0; side < 2; ++side) {
        const double wide = st.arms - loose * (side ? 0.75 : 0.25);   // (loose: one arm out more than the other)
        if (wide == 0) continue;
        const size_t u = side ? size_t(UpperArmR) : size_t(UpperArmL);
        const Vec3 d = r.R[Thorax].transpose() * (r.o[u + 2] - r.o[u]) * (1 / 0.52);
        const double out = std::atan2(side ? -d.y : d.y, std::max(0.05, -d.z));
        const double w = q.air * q.open * ramp(0.35, 0.85, -d.z) * (1 - ramp(0.35, 0.65, std::fabs(d.x))) * wide;
        const double by = w < 0 ? -w * 20 * kDeg : -w * 0.9 * std::max(0.0, out - 7 * kDeg);
        const Mat3 turn = about(r.R[Thorax].col(0), side ? -by : by);
        const Vec3 at = r.o[u];
        for (size_t i = u; i < u + 3; ++i) { r.R[i] = turn * r.R[i]; r.o[i] = at + turn * (r.o[i] - at); }
    }
    // hands that hold the legs go with them, from the first moment of the fold on (later they would be inside the shins on their way)
    for (int side = 0; side < 2; ++side) {
        const int upper = side ? int(UpperArmR) : int(UpperArmL);
        const size_t shank = side ? size_t(ShankR) : size_t(ShankL), hand = size_t(upper) + 2;
        const Vec3 local = s.R[shank].transpose() * (s.o[hand] - s.o[shank]);
        const double off = std::hypot(local.x, local.y);
        const double hold = ramp(0, 0.4, std::max(q.pike, q.tuck)) * (1 - ramp(0.15, 0.45, off)) * (1 - ramp(0.02, 0.30, local.z)) * (1 - ramp(0.42, 0.65, -local.z)) * (1 - behind.down);
        if (hold > 0.001) {
            const Vec3 want = r.o[shank] + r.R[shank] * local;
            reach(r.R, r.o, upper, r.o[hand] + (want - r.o[hand]) * hold);
        }
        if (behind.knees > 0) {   // the palm in the hollow of the knee: the wrist behind the thigh, 11 cm above the joint
            const size_t thigh = shank - 1;
            const Vec3 want = r.o[thigh] + r.R[thigh] * Vec3{-0.056, side ? -0.068 : 0.068, -0.298};
            reach(r.R, r.o, upper, r.o[hand] + (want - r.o[hand]) * behind.knees);
        }
    }
    // same flight, same way round: the line from ankles to shoulders keeps its direction, the centre of mass its place
    auto line = [](const Sample& q_) { return (q_.o[UpperArmL] + q_.o[UpperArmR]) * 0.5 - (q_.o[FootL] + q_.o[FootR]) * 0.5; };
    const Mat3 full = swing(line(r), line(s));
    const double c = std::clamp((full(0, 0) + full(1, 1) + full(2, 2) - 1) / 2, -1.0, 1.0), ang = std::acos(c);
    Mat3 turn = Mat3::identity();
    if (ang > 1e-6 && ang < 3) {
        const Vec3 ax = unit({full(2, 1) - full(1, 2), full(0, 2) - full(2, 0), full(1, 0) - full(0, 1)});
        turn = about(ax, ang * q.open);
    }
    const Vec3 now = comOf(r.R, r.o), was = comOf(s.R, s.o);
    // folded so differently from the engine's tuck it is the masses that keep their direction: he turns over as evenly
    if (behind.tuck > 0) {
        const Vec3 across = s.R[Pelvis].col(1);
        double side = 0, along = 0;
        for (size_t i = 0; i < size_t(kNumSeg); ++i) {
            const Segment& g = body().segments()[i];
            const Vec3 d = turn * (r.o[i] + r.R[i] * g.com - now), e = s.o[i] + s.R[i] * g.com - was;
            side += g.mass * dot(cross(d, e), across);
            along += g.mass * (dot(d, e) - dot(d, across) * dot(e, across));
        }
        turn = about(across, ramp(0, 0.4, behind.tuck) * std::atan2(side, along)) * turn;
    }
    for (size_t i = 0; i < size_t(kNumSeg); ++i) {
        r.o[i] = was + turn * (r.o[i] - now);
        r.R[i] = turn * r.R[i];
    }
    return r;
}

// Pointed feet: how far this foot is clear of the floor, 0..1. High enough that a runner's heels stay out of it.
double clear(const Sample& s, int foot) { return ramp(0.55, 0.95, s.o[size_t(foot)].z); }
}  // namespace

// The cleaner his form, the longer the line of the foot: the engine points it 48 degrees past a right angle in a
// salto; that becomes 33 for a beginner and 58 for a world-class tumbler, whose toes curl along too [GUESS].
// Lower than that a beginner's feet read as bent up towards the shins.
Sample apply(const Sample& s, const Style& st) {
    Sample r = shape(s, st);
    const double form = std::clamp(double(s.form), 0.0, 1.0);
    for (int j : {int(FootL), int(FootR)}) {
        const size_t f = size_t(j);
        const double w = clear(r, j);
        if (w <= 0) continue;
        Vec3 a = Body::jointAngles(j, r.R[f - 1].transpose() * r.R[f]);
        if (a.x <= 0) continue;
        double to = a.x * (0.68 + 0.57 * form);
        const double most = 54 * kDeg, give = 9 * kDeg;             // no ankle goes further than about 63 [GUESS]
        if (to > most) to = std::max(a.x * 0.68, most + give * (1 - std::exp(-(to - most) / give)));
        a.x += (to - a.x) * w;
        r.R[f] = r.R[f - 1] * Body::jointRotation(j, a);
    }
    return r;
}

// The whole arm is made smaller about the shoulder, so its shape in the air is the engine's. Where the hand holds
// something (the floor, the shins) it has to stay there: the shoulder goes towards it by what the arm lacks, up to
// 3.7 cm, as the shoulder blade does when one pushes tall in a handstand or reaches for the legs.
Sample womanArms(const Sample& s) {
    constexpr double k = tumble_figure::kWomanArm;
    Sample r = s;
    for (int side = 0; side < 2; ++side) {
        const size_t u = side ? size_t(UpperArmR) : size_t(UpperArmL), f = u + 1, h = u + 2, shank = side ? size_t(ShankR) : size_t(ShankL);
        const Vec3 at = s.o[u], local = s.R[shank].transpose() * (s.o[h] - s.o[shank]);
        const double floor = 1 - ramp(0.12, 0.45, s.o[h].z);
        const double legs = (1 - ramp(0.12, 0.30, std::hypot(local.x, local.y))) * (1 - ramp(0.02, 0.25, local.z)) * (1 - ramp(0.42, 0.65, -local.z));
        const double hold = std::max(floor, legs);
        Vec3 upper = s.o[f] - at, fore = s.o[h] - s.o[f];

        // Hanging arms while she stands: the engine carries them as a broad man does, bent, elbows out and the palms to the
        // front. Beside her slimmer trunk that is a bow from shoulder to hand, so they hang straighter and closer,
        // elbows behind and palms to the thighs [GUESS, judged by eye].
        const double calm = 1 - ramp(0.4, 2.0, norm(s.vcom));
        const Mat3& chest = s.R[Thorax];
        const Vec3 d = chest.transpose() * unit(upper + fore);
        const double hang = calm * ramp(0.50, 0.90, -d.z) * (1 - hold);
        if (hang > 0) {
            const double away = side ? -1 : 1;                                   // y of her outer side
            auto turnArm = [&](const Mat3& t, bool all) {
                if (all) { upper = t * upper; r.R[u] = t * r.R[u]; }
                fore = t * fore;
                for (size_t i : {f, h}) r.R[i] = t * r.R[i];
            };
            const double bend = std::acos(std::clamp(dot(unit(upper), unit(fore)), -1.0, 1.0));
            turnArm(about(r.R[u].col(1), 0.5 * hang * bend), false);             // the elbow is a hinge about -y
            const Vec3 line = unit(upper + fore), off = chest.transpose() * (upper - line * dot(upper, line));
            const double sideways = std::atan2(away * off.y, -off.x) * ramp(0.005, 0.04, norm(off));
            turnArm(about(line, away * hang * sideways), true);
            const double out = std::atan2(away * d.y, -d.z);
            turnArm(about(chest.col(0), -away * 0.75 * hang * std::max(0.0, out - 3 * kDeg)), true);
            // the palm (x of the hand) towards the thigh and a little back
            const Vec3 bone = unit(fore), want = chest * Vec3{-0.3, -away, 0}, palm = r.R[h].col(0);
            const double turn = std::atan2(dot(cross(palm, want), bone), dot(palm, want) - dot(palm, bone) * dot(want, bone));
            turnArm(about(bone, 0.85 * hang * turn * (1 - ramp(130 * kDeg, 175 * kDeg, std::fabs(turn)))), false);
        }
        r.o[u] = at + (upper + fore) * ((1 - k) * hold);
        r.o[f] = r.o[u] + upper * k;
        r.o[h] = r.o[f] + fore * k;
    }
    return r;
}

double toeCurl(const Sample& s, int foot) { return clear(s, foot) * std::clamp(double(s.form), 0.0, 1.0) * 25 * kDeg; }

}  // namespace style
