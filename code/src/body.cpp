#include <algorithm>
#include <cstdlib>
#include "tumble/body.hpp"

namespace tumble {


namespace {
const char* kNames[kNumSeg] = {"pelvis", "abdomen", "thorax", "head",
                               "upperarm_l", "forearm_l", "hand_l",
                               "upperarm_r", "forearm_r", "hand_r",
                               "thigh_l", "shank_l", "foot_l",
                               "thigh_r", "shank_r", "foot_r"};

// Sign multipliers {flex->Ry, abd->Rx, rot->Rz} for each joint (index = child seg).
const double kSign[kNumSeg][3] = {
    {0, 0, 0},     // pelvis (root)
    {1, -1, 1},    // lumbar
    {1, -1, 1},    // thoracic
    {1, -1, 1},    // neck
    {-1, 1, 1},    // shoulder L
    {-1, 0, 1},    // elbow L: flexion, and rot = forearm turn (as the shoulder's rot: palm down is negative)
    {-1, 0, 0},    // wrist L
    {-1, -1, -1},  // shoulder R
    {-1, 0, -1},   // elbow R
    {-1, 0, 0},    // wrist R
    {-1, 1, 1},    // hip L
    {1, 0, 0},     // knee L
    {1, 0, 0},     // ankle L
    {-1, -1, -1},  // hip R
    {1, 0, 0},     // knee R
    {1, 0, 0},     // ankle R
};

// de Leva (1996) male parameters (adjusted Zatsiorsky-Seluyanov).
// Mass fraction, CM fraction from PROXIMAL landmark of de Leva's definition,
// radii of gyration (sagittal=about AP axis x, transverse=about ML axis y,
// longitudinal=about long axis) as fraction of segment length.
// Values from BMClab/BMC data file BSPmale_ZdeLeva.txt (de Leva 1996 Table 4).
// Segment LENGTHS (mm, reference stature 1741 mm) are from de Leva 1996 Table 4
// as recalled; they are scaled by stature. [VERIFY lengths against the paper]
struct DeLeva { double mass, cm, rs, rt, rl, len_mm; };
constexpr DeLeva kHead   {0.0694, 0.5976, 0.362, 0.376, 0.312, 203.3};  // VERT-MIDG
constexpr DeLeva kUTrunk {0.1596, 0.2999, 0.716, 0.454, 0.659, 170.7};  // SUPR-XYPH
constexpr DeLeva kMTrunk {0.1633, 0.4502, 0.482, 0.383, 0.468, 215.5};  // XYPH-OMPH
constexpr DeLeva kLTrunk {0.1117, 0.6115, 0.615, 0.551, 0.587, 145.7};  // OMPH-MIDH
constexpr DeLeva kUArm   {0.0271, 0.5772, 0.285, 0.269, 0.158, 281.7};  // SJC-EJC
constexpr DeLeva kFArm   {0.0162, 0.4574, 0.276, 0.265, 0.121, 268.9};  // EJC-WJC
constexpr DeLeva kHand   {0.0061, 0.7900, 0.628, 0.513, 0.401, 86.2};   // WJC-MET3
constexpr DeLeva kThigh  {0.1416, 0.4095, 0.329, 0.329, 0.149, 422.2};  // HJC-KJC
constexpr DeLeva kShank  {0.0433, 0.4395, 0.251, 0.246, 0.102, 434.0};  // KJC-AJC
constexpr DeLeva kFoot   {0.0137, 0.4415, 0.257, 0.245, 0.124, 258.1};  // HEEL-TTIP

// Geometric guesses not given by de Leva (all at 1741 mm stature, scaled):
constexpr double kAnkleHeight = 0.070;   // ankle joint above sole [GUESS ~4% stature]
constexpr double kHeelBehindAnkle = 0.060;  // [GUESS]
constexpr double kShoulderHalfWidth = 0.175; // SJC lateral offset [GUESS]
constexpr double kShoulderBelowSupr = 0.030; // SJC below suprasternale [GUESS]
constexpr double kHipHalfWidth = 0.085;      // HJC lateral offset [GUESS]
constexpr double kRefStature = 1.741;

Mat3 inertiaFromRg(double m, double L, double rs, double rt, double rl) {
    return Mat3::diag(m * (rs * L) * (rs * L), m * (rt * L) * (rt * L), m * (rl * L) * (rl * L));
}
}  // namespace

const char* segName(int s) { return kNames[s]; }

Mat3 Body::jointRotation(int j, const Vec3& a) {
    const double* s = kSign[j];
    return rotY(s[0] * a.x) * rotX(s[1] * a.y) * rotZ(s[2] * a.z);
}

Vec3 Body::jointAngles(int j, const Mat3& R) {
    const double* s = kSign[j];
    return {s[0] * std::atan2(R(0, 2), R(2, 2)), s[1] * -std::asin(std::clamp(R(1, 2), -1.0, 1.0)), s[2] * std::atan2(R(1, 0), R(1, 1))};
}

Vec3 Body::jointAngVel(int j, const Vec3& a, const Vec3& ad) {
    const double* s = kSign[j];
    Mat3 Ry = rotY(s[0] * a.x);
    Mat3 RyRx = Ry * rotX(s[1] * a.y);
    return Vec3{0, s[0] * ad.x, 0} + Ry * Vec3{s[1] * ad.y, 0, 0} + RyRx * Vec3{0, 0, s[2] * ad.z};
}

void Body::jointTurn(int j, const Vec3& a, const Vec3& ad, Mat3& R, Vec3& w) {
    const double* s = kSign[j];
    const Mat3 Ry = rotY(s[0] * a.x), RyRx = Ry * rotX(s[1] * a.y);
    R = RyRx * rotZ(s[2] * a.z);
    w = Vec3{0, s[0] * ad.x, 0} + Ry * Vec3{s[1] * ad.y, 0, 0} + RyRx * Vec3{0, 0, s[2] * ad.z};
}

Body::Body(const BodyParams& p) : params_(p) {
    const double M = p.mass;
    const double s = p.height / kRefStature;
    auto L = [&](const DeLeva& d) { return d.len_mm / 1000.0 * s; };

    for (int i = 0; i < kNumSeg; ++i) seg_[i].name = kNames[i];

    const double Lp = L(kLTrunk), La = L(kMTrunk), Lt = L(kUTrunk);
    const double Lth = L(kThigh), Lsh = L(kShank), Lfo = L(kFoot);
    const double ha = kAnkleHeight * s;
    // Head+neck segment spans from suprasternale to vertex; length chosen so the
    // standing model's vertex is exactly at stature.
    const double LheadTotal = p.height - (Lp + La + Lt) - Lth - Lsh - ha;
    const double Lhead = L(kHead);

    // Pelvis (root), origin at mid-hip
    {
        auto& g = seg_[Pelvis];
        g.parent = -1; g.mass = M * kLTrunk.mass;
        g.com = {0, 0, Lp * (1 - kLTrunk.cm)};
        g.inertia = inertiaFromRg(g.mass, Lp, kLTrunk.rs, kLTrunk.rt, kLTrunk.rl);
        g.distal = {0, 0, Lp};
    }
    {
        auto& g = seg_[Abdomen];
        g.parent = Pelvis; g.jointPos = {0, 0, Lp}; g.mass = M * kMTrunk.mass;
        g.com = {0, 0, La * (1 - kMTrunk.cm)};
        g.inertia = inertiaFromRg(g.mass, La, kMTrunk.rs, kMTrunk.rt, kMTrunk.rl);
        g.distal = {0, 0, La};
    }
    {
        auto& g = seg_[Thorax];
        g.parent = Abdomen; g.jointPos = {0, 0, La}; g.mass = M * kUTrunk.mass;
        g.com = {0, 0, Lt * (1 - kUTrunk.cm)};
        g.inertia = inertiaFromRg(g.mass, Lt, kUTrunk.rs, kUTrunk.rt, kUTrunk.rl);
        g.distal = {0, 0, Lt};
    }
    {
        auto& g = seg_[Head];
        g.parent = Thorax; g.jointPos = {0, 0, Lt}; g.mass = M * kHead.mass;
        g.com = {0, 0, LheadTotal - kHead.cm * Lhead};
        g.inertia = inertiaFromRg(g.mass, Lhead, kHead.rs, kHead.rt, kHead.rl);
        g.distal = {0, 0, LheadTotal};
    }
    for (int side = 0; side < 2; ++side) {
        const double ys = side == 0 ? 1.0 : -1.0;
        const int ua = side == 0 ? UpperArmL : UpperArmR;
        const int fa = ua + 1, ha_ = ua + 2;
        const double Lu = L(kUArm), Lf = L(kFArm), Lh = L(kHand);
        auto& u = seg_[ua];
        u.parent = Thorax; u.jointPos = {0, ys * kShoulderHalfWidth * s, Lt - kShoulderBelowSupr * s};
        u.mass = M * kUArm.mass; u.com = {0, 0, -kUArm.cm * Lu};
        u.inertia = inertiaFromRg(u.mass, Lu, kUArm.rs, kUArm.rt, kUArm.rl); u.distal = {0, 0, -Lu};
        auto& f = seg_[fa];
        f.parent = ua; f.jointPos = {0, 0, -Lu};
        f.mass = M * kFArm.mass; f.com = {0, 0, -kFArm.cm * Lf};
        f.inertia = inertiaFromRg(f.mass, Lf, kFArm.rs, kFArm.rt, kFArm.rl); f.distal = {0, 0, -Lf};
        auto& h = seg_[ha_];
        h.parent = fa; h.jointPos = {0, 0, -Lf};
        h.mass = M * kHand.mass; h.com = {0, 0, -kHand.cm * Lh};
        h.inertia = inertiaFromRg(h.mass, Lh, kHand.rs, kHand.rt, kHand.rl);
        h.distal = {0, 0, -0.19 * s};  // fingertip [GUESS]
        contacts_.push_back({ha_, {0, 0, -0.075 * s}, side == 0 ? "palm_l" : "palm_r"});

        const int th = side == 0 ? ThighL : ThighR;
        const int sh = th + 1, ft = th + 2;
        auto& t = seg_[th];
        t.parent = Pelvis; t.jointPos = {0, ys * kHipHalfWidth * s, 0};
        t.mass = M * kThigh.mass; t.com = {0, 0, -kThigh.cm * Lth};
        t.inertia = inertiaFromRg(t.mass, Lth, kThigh.rs, kThigh.rt, kThigh.rl); t.distal = {0, 0, -Lth};
        auto& k = seg_[sh];
        k.parent = th; k.jointPos = {0, 0, -Lth};
        k.mass = M * kShank.mass; k.com = {0, 0, -kShank.cm * Lsh};
        k.inertia = inertiaFromRg(k.mass, Lsh, kShank.rs, kShank.rt, kShank.rl); k.distal = {0, 0, -Lsh};
        auto& fo = seg_[ft];
        fo.parent = sh; fo.jointPos = {0, 0, -Lsh};
        fo.mass = M * kFoot.mass;
        const double heelX = -kHeelBehindAnkle * s;
        fo.com = {heelX + kFoot.cm * Lfo, 0, -0.5 * ha};
        // Foot long axis is x: longitudinal rg about x, transverse about y, "sagittal" about z.
        fo.inertia = Mat3::diag(fo.mass * std::pow(kFoot.rl * Lfo, 2), fo.mass * std::pow(kFoot.rt * Lfo, 2),
                                fo.mass * std::pow(kFoot.rs * Lfo, 2));
        fo.distal = {heelX + Lfo, 0, -ha};
        const char* sfx = side == 0 ? "_l" : "_r";
        contacts_.push_back({ft, {heelX, 0, -ha}, std::string("heel") + sfx});
        contacts_.push_back({ft, {heelX + 0.73 * Lfo, 0, -ha}, std::string("ball") + sfx});
        contacts_.push_back({ft, {heelX + Lfo, 0, -ha}, std::string("toe") + sfx});
    }
    totalMass_ = 0;
    for (auto& g : seg_) totalMass_ += g.mass;
}

Body::Frame Body::fk(const Pose& p) const {
    Frame f;
    f.R[Pelvis] = Mat3::identity();
    f.o[Pelvis] = {0, 0, 0};
    for (int i = 1; i < kNumSeg; ++i) {  // parents always precede children
        const int par = seg_[i].parent;
        f.o[i] = f.o[par] + f.R[par] * seg_[i].jointPos;
        f.R[i] = f.R[par] * jointRotation(i, p[i]);
    }
    return f;
}

Body::Aggregate Body::aggregate(const Frame& f) const {
    Aggregate a;
    Vec3 c{0, 0, 0};
    std::array<Vec3, kNumSeg> ci;
    for (int i = 0; i < kNumSeg; ++i) {
        ci[i] = f.o[i] + f.R[i] * seg_[i].com;
        c += ci[i] * seg_[i].mass;
    }
    a.com = c / totalMass_;
    Mat3 I;
    for (int i = 0; i < kNumSeg; ++i) {
        I += f.R[i] * seg_[i].inertia * f.R[i].transpose();
        I += pointInertia(seg_[i].mass, ci[i] - a.com);
    }
    a.inertia = I;
    return a;
}

Pose standingPose() {
    Pose p;
    p[ElbowL] = p[ElbowR] = {0, 0, kForearmNeutral};
    return p;
}

Pose armsUpPose() {
    Pose p;
    p[ShoulderL] = {kPi, 0, 0};
    p[ShoulderR] = {kPi, 0, 0};
    for (int e : {ElbowL, ElbowR}) p[e] = {0, 0, kForearmNeutral};
    return p;
}

Pose tuckPose() {
    // Tight tuck: hips ~ 130 deg, knees ~ 140 deg flexion, hands grabbing the
    // shins (upper arms along the trunk, elbows bent; arm angles chosen by a
    // grid search: hand centre ~9 cm from the shin axis, i.e. on the
    // shin surface). [GUESS joint angles, typical of video of tucked saltos]
    Pose p;
    p[Lumbar] = {rad(20), 0, 0};
    p[Thoracic] = {rad(25), 0, 0};
    p[Neck] = {rad(18), 0, 0};   // chin in (head motion, QA: stiff head)
    for (int s : {ShoulderL, ShoulderR}) p[s] = {rad(0), rad(0), 0};
    for (int e : {ElbowL, ElbowR}) p[e] = {rad(116), 0, kForearmNeutral};
    for (int h : {HipL, HipR}) p[h] = {rad(130), 0, 0};
    for (int k : {KneeL, KneeR}) p[k] = {rad(140), 0, 0};
    for (int a : {AnkleL, AnkleR}) p[a] = {rad(40), 0, 0};
    return p;
}

Pose pikePose() {
    Pose p;
    p[Lumbar] = {rad(15), 0, 0};
    p[Thoracic] = {rad(10), 0, 0};
    for (int s : {ShoulderL, ShoulderR}) p[s] = {rad(60), rad(5), 0};
    for (int e : {ElbowL, ElbowR}) p[e] = {0, 0, kForearmNeutral};
    for (int h : {HipL, HipR}) p[h] = {rad(130), 0, 0};
    for (int a : {AnkleL, AnkleR}) p[a] = {rad(45), 0, 0};
    return p;
}

}  // namespace tumble
