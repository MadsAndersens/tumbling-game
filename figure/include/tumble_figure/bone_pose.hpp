// Bone matrices for drawing the skinned gymnast mesh (gymnast.glb) from the
// physics state. The mesh's skeleton has exactly one bone per physics segment,
// in the same order (tumble::Seg), with the same joint centres and segment
// axes, so there is no retargeting: each bone's world transform IS the
// segment's world frame from Simulator::kinematics().
//
//   skinMatrix[i] = World_i(t) * inverse(Bind_i)
//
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
#include <array>
#include <cmath>
#include "tumble/body.hpp"
#include "tumble/sim.hpp"

namespace tumble_figure {

using Mat4 = std::array<float, 16>;  // column-major, ready for glUniformMatrix4fv

// A-pose used to sculpt the mesh. Changing it means regenerating the glb.
inline tumble::Pose bindPose() {
    tumble::Pose p = tumble::standingPose();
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

// ---- helper bones -------------------------------------------------------
// A helper is the child segment with half of its swing (the turn of its long
// axis since the bind pose) taken away; it keeps the child's full axial twist.
// Halving the twist as well looks slightly better but is ambiguous at 180 deg
// of twist, which the sim's arms-overhead poses reach (the helper then flips).
// Halving the swing is only ambiguous when a limb points opposite to its bind
// direction (an arm reaching up across the head, a knee bent 180 deg).
struct Helper { int parent, child; };
constexpr int kNumHelpers = 8;
constexpr int kNumBones = tumble::kNumSeg + kNumHelpers;   // order matches the glb skin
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

// All 24 skinning matrices (16 physics bones, then the 8 helpers).
inline std::array<Mat4, kNumBones> skinMatrices(const tumble::Kinematics& k, const BindFrames& bind) {
    std::array<Mat4, kNumBones> out;
    for (int i = 0; i < tumble::kNumSeg; ++i) {
        const tumble::Mat3 R = k.R[i] * bind.R[i].transpose();
        detail::store(out[i], R, k.origin[i] - R * bind.o[i]);
    }
    for (int j = 0; j < kNumHelpers; ++j) {
        const Helper& h = kHelpers[j];
        const tumble::Mat3 Hb = helperRot(h, bind.R[h.parent], bind.R[h.child], bind);
        const tumble::Mat3 H = helperRot(h, k.R[h.parent], k.R[h.child], bind);
        const tumble::Mat3 R = H * Hb.transpose();
        detail::store(out[tumble::kNumSeg + j], R, k.origin[h.child] - R * bind.o[h.child]);
    }
    return out;
}

}  // namespace tumble_figure
