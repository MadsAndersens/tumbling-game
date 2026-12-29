// Bone matrices for drawing the skinned gymnast mesh (gymnast.glb) from the
// physics state. The mesh's skeleton has exactly one bone per physics segment,
// in the same order (tumble::Seg), with the same joint centres and segment
// axes, so there is no retargeting: each bone's world transform IS the
// segment's world frame from Simulator::kinematics().
//
//   skinMatrix[i] = World_i(t) * inverse(Bind_i)
//
// Bones 24-25 (toe_l, toe_r) are visual-only toe bones at the ball of each foot
// (the physics has one foot segment); see toeBend() below. Bones 26-27 (clav_l,
// clav_r) are visual-only collarbones that shrug with the arm; see clavRot().
// Bones 0-15 are the physics segments. Bones 16-23 are helper bones that the
// physics does not know about: at the shoulders, elbows, hips and knees a bone
// sits at the joint centre and swings half as far as the limb away from the
// bind pose, so the skin round a big joint bends half-way
// instead of pinching (linear blend skinning otherwise loses ~8% volume in a
// tuck; with helpers it is ~2.5%).
//
// Bind_i is the segment frame in bindPose(), an A-pose (arms 60 deg out, legs
// slightly apart) so the arms and legs are separate in the sculpted mesh. The
// glb stores the same matrices as inverseBindMatrices (in a Y-up copy).
// World frame is the physics frame: x = direction of travel, y = left,
// z = up, metres. Upload the 16 matrices as a uniform array and skin with the
// 4 weights per vertex in the glb (JOINTS_0 / WEIGHTS_0). A Y-up renderer
// applies its own Z-up -> Y-up rotation once, in the view matrix.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include "tumble/body.hpp"
#include "tumble/sim.hpp"

namespace tumble_figure {

using Mat4 = std::array<float, 16>;  // column-major, ready for glUniformMatrix4fv

// A-pose used to sculpt the mesh. Changing it means regenerating the glb.
inline tumble::Pose bindPose() {
    tumble::Pose p;                                            // all joints 0; the mesh was made with the forearms not turned
    p[tumble::ShoulderL].y = p[tumble::ShoulderR].y = 1.0472;  // 60 deg abduction
    p[tumble::HipL].y = p[tumble::HipR].y = 0.12;              // ~7 deg abduction
    return p;
}

struct BindFrames {
    std::array<tumble::Mat3, tumble::kNumSeg> R;
    std::array<tumble::Vec3, tumble::kNumSeg> o;
};

// Segment frames in bindPose(), placed with the soles at z = 0 and the mid-hip
// at x = y = 0 (this is how tools/make_figure.py builds the glb).
inline BindFrames bindFrames(const tumble::Body& body) {
    const auto f = body.fk(bindPose());
    double soleZ = 1e9;
    for (auto& c : body.contacts())
        if (c.name.rfind("heel", 0) == 0) soleZ = std::min(soleZ, (f.o[c.seg] + f.R[c.seg] * c.local).z);
    BindFrames b;
    for (int i = 0; i < tumble::kNumSeg; ++i) { b.R[i] = f.R[i]; b.o[i] = f.o[i] - tumble::Vec3{0, 0, soleZ}; }
    return b;
}

// ---- the woman's arms ------------------------------------------------------
// The physics has one skeleton, with a man's arms. On her that is a reach of 1.06 body heights; women's is 1.026
// (Gordon et al. 1989, ANSUR: span 167.2 cm, stature 162.9 cm), and at that length hers still looked long.
// Her upper arm and forearm are this share of the engine's [GUESS, by eye, between the avatar's own 0.90 and 1].
// tools/woman_skeleton.py builds her figure with the same number.
constexpr double kWomanArm = 0.93;

inline BindFrames womanBind(BindFrames b) {
    for (int u : {int(tumble::UpperArmL), int(tumble::UpperArmR)})
        for (int i : {u + 1, u + 2}) b.o[i] = b.o[u] + (b.o[i] - b.o[u]) * kWomanArm;
    return b;
}

// ---- helper bones -------------------------------------------------------
// A helper is the child segment with half of its swing (the turn of its long
// axis since the bind pose) taken away; it keeps the child's full axial twist.
// Halving the twist as well looks slightly better but is ambiguous at 180 deg
// of twist, which the sim's arms-overhead poses reach (the helper then flips).
// Halving the swing is only ambiguous when a limb points opposite to its bind
// direction (an arm reaching up across the head, a knee bent 180 deg).
struct Helper { int parent, child; };
constexpr int kNumHelpers = 8;
constexpr int kNumToes = 2;
constexpr int kNumClavs = 2;
constexpr int kNumBones = tumble::kNumSeg + kNumHelpers + kNumToes + kNumClavs;   // order matches the glb skin

// ---- toe bones (visual only) ---------------------------------------------
// Each toe bone hangs off its foot at the ball of the foot (MTP joint) and starts
// with the foot's orientation. Positions in the foot segment's frame, metres, the same
// for every figure: over the ball and the toe point the physics foot stands on
// (code/src/body.cpp). tools/level_feet.py gives each figure these joints and checks
// that they match this table.
struct Toe { int foot; double mtp[3]; double tip[3]; };
constexpr Toe kToes[kNumToes] = {
    {tumble::FootL, {0.1239, 0.0139, -0.0655}, {0.1872, 0.0257, -0.0675}},
    {tumble::FootR, {0.1239, -0.0139, -0.0655}, {0.1872, -0.0257, -0.0675}}};
constexpr double kToeMaxBend = 1.0472;   // 60 deg of dorsiflexion at most

// ---- collarbones (visual only) --------------------------------------------
// The physics shoulder joint sits fixed on the thorax. On a real person the
// collarbone (and shoulder blade) rise and come forward as the arm goes up
// (scapulohumeral rhythm, ~1 deg of shoulder girdle per 2-3 deg of arm), which
// carries the top of the shoulder and the trapezius up beside the neck instead
// of leaving the deltoid as a lump next to the head. These bones turn the skin
// between the neck and the shoulder about the sternoclavicular joint (in the
// thorax frame below); the arm itself stays where the physics puts it.
struct Clav { int arm; int side; double sc[3]; };   // side +1 left, -1 right
constexpr Clav kClavs[kNumClavs] = {
    {tumble::UpperArmL, +1, {-0.0246, 0.0379, 0.1641}},
    {tumble::UpperArmR, -1, {-0.0246, -0.0379, 0.1641}}};
constexpr double kClavElevPerArm = 0.33, kClavElevStart = 0.5, kClavElevMax = 0.55;   // rad
constexpr double kClavProtPerFwd = 0.25, kClavProtMax = 0.30;                         // rad
constexpr Helper kHelpers[kNumHelpers] = {
    {tumble::Thorax, tumble::UpperArmL}, {tumble::Thorax, tumble::UpperArmR},
    {tumble::UpperArmL, tumble::ForearmL}, {tumble::UpperArmR, tumble::ForearmR},
    {tumble::Pelvis, tumble::ThighL}, {tumble::Pelvis, tumble::ThighR},
    {tumble::ThighL, tumble::ShankL}, {tumble::ThighR, tumble::ShankR}};

namespace detail {
struct Q { double x, y, z, w; };
inline Q quatOf(const tumble::Mat3& R) {
    Q q; const double tr = R(0, 0) + R(1, 1) + R(2, 2);
    if (tr > 0) { double s = std::sqrt(tr + 1) * 2; q = {(R(2, 1) - R(1, 2)) / s, (R(0, 2) - R(2, 0)) / s, (R(1, 0) - R(0, 1)) / s, s / 4}; }
    else if (R(0, 0) > R(1, 1) && R(0, 0) > R(2, 2)) { double s = std::sqrt(1 + R(0, 0) - R(1, 1) - R(2, 2)) * 2; q = {s / 4, (R(0, 1) + R(1, 0)) / s, (R(0, 2) + R(2, 0)) / s, (R(2, 1) - R(1, 2)) / s}; }
    else if (R(1, 1) > R(2, 2)) { double s = std::sqrt(1 + R(1, 1) - R(0, 0) - R(2, 2)) * 2; q = {(R(0, 1) + R(1, 0)) / s, s / 4, (R(1, 2) + R(2, 1)) / s, (R(0, 2) - R(2, 0)) / s}; }
    else { double s = std::sqrt(1 + R(2, 2) - R(0, 0) - R(1, 1)) * 2; q = {(R(0, 2) + R(2, 0)) / s, (R(1, 2) + R(2, 1)) / s, s / 4, (R(1, 0) - R(0, 1)) / s}; }
    return q;
}
inline Q mul(const Q& a, const Q& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Q norm(Q q) { const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w); return {q.x / n, q.y / n, q.z / n, q.w / n}; }
inline Q half(Q q) { if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w}; q.w += 1; return norm(q); }
// D (rotation since bind, in the child's bind frame) = swing * twist about z
// -> half(swing) * twist.
inline tumble::Mat3 halfSwing(const tumble::Mat3& D) {
    const Q d = quatOf(D);
    const double tn = std::sqrt(d.z * d.z + d.w * d.w);
    const Q tw = tn > 1e-12 ? Q{0, 0, d.z / tn, d.w / tn} : Q{0, 0, 0, 1};
    const Q sw = mul(d, Q{-tw.x, -tw.y, -tw.z, tw.w});
    const Q h = mul(half(sw), tw);
    return tumble::Quat{h.w, h.x, h.y, h.z}.toMat();
}
inline void store(Mat4& m, const tumble::Mat3& R, const tumble::Vec3& t) {
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) m[c * 4 + r] = float(R(r, c));
    m[3] = m[7] = m[11] = 0.f;
    m[12] = float(t.x); m[13] = float(t.y); m[14] = float(t.z); m[15] = 1.f;
}
}  // namespace detail

// World frame of helper h: H = R_parent * Lb * halfSwing(Lb^T L), with
// L = R_parent^T R_child and Lb its bind value. In the bind pose H = child.
inline tumble::Mat3 helperRot(const Helper& h, const tumble::Mat3& Rp, const tumble::Mat3& Rc, const BindFrames& b) {
    const tumble::Mat3 Lb = b.R[h.parent].transpose() * b.R[h.child];
    const tumble::Mat3 L = Rp.transpose() * Rc;
    return Rp * Lb * detail::halfSwing(Lb.transpose() * L);
}

// ---- the upper arm's turn about its own axis -----------------------------
// With the arms overhead the humerus is turned up to ~160 deg about its long axis
// compared with the A-pose. Left to the shoulder alone, that wrings the skin there
// into a thin neck. A renderer that can turn vertices about the arm asks skinMatrices()
// for ArmTurn: the upper arm bone then comes without kArmTurnSpread of the turn, to be
// given back in the vertex shader from the shoulder (none) to kArmTurnReach of the way
// to the elbow (all of it), and the shoulder helper takes half of what is left.
struct ArmTurn { double l = 0, r = 0; };             // rad about the upper arm's z axis, to be given back
constexpr double kArmTurnSpread = 0.55, kArmTurnReach = 0.9;

// Turn of the upper arm about its long axis since the bind pose. The shoulder goes through more
// than 180 deg of it, so which way round is judged from an arm held forward (flexion 1.5,
// abduction 0.3, rotation -0.6 rad). Over all the game's clips no arm comes near the opposite
// of that, where the count would jump (smallest quaternion dot product 0.53, 2026-12-23).
inline double upperArmTurn(int side, const tumble::Mat3& Rth, const tumble::Mat3& Rua, const BindFrames& b) {
    const int ua = side ? tumble::UpperArmR : tumble::UpperArmL;
    const tumble::Mat3 Lb = b.R[tumble::Thorax].transpose() * b.R[ua];
    const auto q = detail::quatOf(Lb.transpose() * (Rth.transpose() * Rua));
    const double m = side ? -1.0 : 1.0;
    const double along = -0.09767681 * m * q.x + -0.58787811 * q.y + 0.20490419 * m * q.z + 0.77644886 * q.w;
    return along < 0 ? 2 * std::atan2(-q.z, -q.w) : 2 * std::atan2(q.z, q.w);
}

// Rotation by angle t (rad) about unit axis a.
inline tumble::Mat3 axisAngle(const tumble::Vec3& a, double t) {
    const double c = std::cos(t), s = std::sin(t), C = 1 - c;
    tumble::Mat3 R;
    R(0, 0) = c + a.x * a.x * C;       R(0, 1) = a.x * a.y * C - a.z * s; R(0, 2) = a.x * a.z * C + a.y * s;
    R(1, 0) = a.y * a.x * C + a.z * s; R(1, 1) = c + a.y * a.y * C;       R(1, 2) = a.y * a.z * C - a.x * s;
    R(2, 0) = a.z * a.x * C - a.y * s; R(2, 1) = a.z * a.y * C + a.x * s; R(2, 2) = c + a.z * a.z * C;
    return R;
}

// Toe bend (rad, an axisAngle() angle about the foot's y axis, signed so the toes lift) that keeps
// the toe tip from going below the floor: when the heel lifts with the ball of the foot
// down (run, takeoff, round-off push), the toes stay flat on the floor. If the ball itself
// is below the floor (feet sinking into the mat), the toes only come up level with it.
// Toes in the air stay straight.
inline double toeBend(const Toe& t, const tumble::Mat3& R, const tumble::Vec3& o, double floorZ) {
    const tumble::Vec3 m = o + R * tumble::Vec3{t.mtp[0], t.mtp[1], t.mtp[2]};
    const tumble::Vec3 d = R * tumble::Vec3{t.tip[0] - t.mtp[0], t.tip[1] - t.mtp[1], t.tip[2] - t.mtp[2]};
    const double target = std::min(floorZ, m.z);
    if (m.z + d.z >= target - 1e-4) return 0.0;
    const tumble::Vec3 a = R * tumble::Vec3{0, 1, 0};
    // which way round lifts the tip: z of (a x d)
    const double up = a.x * d.y - a.y * d.x;
    const double sgn = up >= 0 ? 1.0 : -1.0;
    auto tipZ = [&](double th) { return m.z + (axisAngle(a, sgn * th) * d).z; };
    if (tipZ(kToeMaxBend) <= target) return sgn * kToeMaxBend;
    double lo = 0, hi = kToeMaxBend;
    for (int i = 0; i < 30; ++i) {
        const double mid = 0.5 * (lo + hi);
        (tipZ(mid) < target ? lo : hi) = mid;
    }
    return sgn * hi;
}

// Collarbone rotation in the thorax frame for an upper arm frame (both world):
// elevation about the thorax x axis grows with how far the arm is raised from
// hanging, protraction about the thorax z axis with how far it reaches forward.
inline tumble::Mat3 clavRot(const Clav& c, const tumble::Mat3& Rth, const tumble::Mat3& Rua) {
    const tumble::Vec3 u = Rth.transpose() * (Rua * tumble::Vec3{0, 0, -1});   // arm direction, thorax frame
    const double e = std::acos(std::max(-1.0, std::min(1.0, -u.z)));            // 0 hanging .. pi overhead
    const double phi = std::min(kClavElevMax, kClavElevPerArm * std::max(0.0, e - kClavElevStart));
    const double psi = std::max(-kClavProtMax, std::min(kClavProtMax, kClavProtPerFwd * u.x));
    return axisAngle({0, 0, 1}, -c.side * psi) * axisAngle({1, 0, 0}, c.side * phi);
}

// All 28 skinning matrices (16 physics bones, the 8 helpers, the 2 toes, the 2 collarbones).
// floorZ: height of the surface under the feet (track/mat top), physics frame.
// toeOverride: optional 2 angles (rad, about the foot's y axis, the axisAngle sign
// convention) for toe_l, toe_r; NaN (or a null pointer) = the automatic floor rule.
// armTurn: optional; see ArmTurn above. Without it every bone carries its whole rotation.
inline std::array<Mat4, kNumBones> skinMatrices(const tumble::Kinematics& k, const BindFrames& bind,
                                                double floorZ = 0.0, const double* toeOverride = nullptr,
                                                ArmTurn* armTurn = nullptr) {
    std::array<Mat4, kNumBones> out;
    const tumble::Vec3 z{0, 0, 1};
    double turn[2] = {0, 0};                         // whole turn, left and right
    if (armTurn) {
        turn[0] = upperArmTurn(0, k.R[tumble::Thorax], k.R[tumble::UpperArmL], bind);
        turn[1] = upperArmTurn(1, k.R[tumble::Thorax], k.R[tumble::UpperArmR], bind);
        *armTurn = {kArmTurnSpread * turn[0], kArmTurnSpread * turn[1]};
    }
    for (int i = 0; i < tumble::kNumSeg; ++i) {
        tumble::Mat3 Rs = k.R[i];
        if (armTurn && (i == tumble::UpperArmL || i == tumble::UpperArmR))
            Rs = Rs * axisAngle(z, -kArmTurnSpread * turn[i == tumble::UpperArmR]);
        const tumble::Mat3 R = Rs * bind.R[i].transpose();
        detail::store(out[i], R, k.origin[i] - R * bind.o[i]);
    }
    for (int j = 0; j < kNumHelpers; ++j) {
        const Helper& h = kHelpers[j];
        const tumble::Mat3 Hb = helperRot(h, bind.R[h.parent], bind.R[h.child], bind);
        tumble::Mat3 H = helperRot(h, k.R[h.parent], k.R[h.child], bind);
        if (armTurn && h.parent == tumble::Thorax)
            H = H * axisAngle(z, -(1 - 0.5 * (1 - kArmTurnSpread)) * turn[h.child == tumble::UpperArmR]);
        const tumble::Mat3 R = H * Hb.transpose();
        detail::store(out[tumble::kNumSeg + j], R, k.origin[h.child] - R * bind.o[h.child]);
    }
    for (int j = 0; j < kNumToes; ++j) {
        const Toe& t = kToes[j];
        const tumble::Mat3& Rf = k.R[t.foot];
        double th = toeOverride ? toeOverride[j] : NAN;
        if (std::isnan(th)) th = toeBend(t, Rf, k.origin[t.foot], floorZ);
        const tumble::Vec3 mL{t.mtp[0], t.mtp[1], t.mtp[2]};
        const tumble::Vec3 m = k.origin[t.foot] + Rf * mL;                       // ball of the foot now
        const tumble::Vec3 mb = bind.o[t.foot] + bind.R[t.foot] * mL;           // and in the bind pose
        const tumble::Mat3 Rt = axisAngle(Rf * tumble::Vec3{0, 1, 0}, th) * Rf;   // toe bone world frame
        const tumble::Mat3 R = Rt * bind.R[t.foot].transpose();
        detail::store(out[tumble::kNumSeg + kNumHelpers + j], R, m - R * mb);
    }
    for (int j = 0; j < kNumClavs; ++j) {
        const Clav& c = kClavs[j];
        const tumble::Vec3 scL{c.sc[0], c.sc[1], c.sc[2]};
        const tumble::Mat3 Lb = clavRot(c, bind.R[tumble::Thorax], bind.R[c.arm]);   // zero rotation in the bind pose
        const tumble::Mat3 Rc = k.R[tumble::Thorax] * clavRot(c, k.R[tumble::Thorax], k.R[c.arm]) * Lb.transpose();
        const tumble::Mat3 R = Rc * bind.R[tumble::Thorax].transpose();
        const tumble::Vec3 p = k.origin[tumble::Thorax] + k.R[tumble::Thorax] * scL;
        const tumble::Vec3 pb = bind.o[tumble::Thorax] + bind.R[tumble::Thorax] * scL;
        detail::store(out[tumble::kNumSeg + kNumHelpers + kNumToes + j], R, p - R * pb);
    }
    return out;
}

}  // namespace tumble_figure
