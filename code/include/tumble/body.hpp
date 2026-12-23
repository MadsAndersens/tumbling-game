// 16-segment articulated human body with de Leva (1996) inertia parameters.
#pragma once
#include <array>
#include <string>
#include <vector>
#include "tumble/math.hpp"

namespace tumble {

enum Seg : int {
    Pelvis = 0, Abdomen, Thorax, Head,
    UpperArmL, ForearmL, HandL,
    UpperArmR, ForearmR, HandR,
    ThighL, ShankL, FootL,
    ThighR, ShankR, FootR,
    kNumSeg
};

// Joint index == child segment index (joint connecting segment to its parent).
// Pelvis (root) has no joint.
enum Joint : int {
    Lumbar = Abdomen, Thoracic = Thorax, Neck = Head,
    ShoulderL = UpperArmL, ElbowL = ForearmL, WristL = HandL,
    ShoulderR = UpperArmR, ElbowR = ForearmR, WristR = HandR,
    HipL = ThighL, KneeL = ShankL, AnkleL = FootL,
    HipR = ThighR, KneeR = ShankR, AnkleR = FootR,
};

const char* segName(int s);

// Anatomical joint angles in radians: {flexion, abduction, rotation}.
// Sign conventions (see body.cpp, jointRotation):
//  spine/neck: + flexion = bend forward, - = arch back; + abd = lean left; + rot = twist left
//  shoulder:   + flexion = arm forward/up (pi = overhead); + abd = arm out sideways
//  elbow:      + flexion = bend; rot = forearm turn: 0 = palm up / forward when
//              the arm hangs, kForearmNeutral = thumb up, about -170 deg = palm down
//  knee:       + flexion = bend; hip: + flexion = thigh forward
//  ankle:      + flexion = plantarflex (point toes)
struct Pose {
    std::array<Vec3, kNumSeg> q{};  // q[joint] = {flex, abd, rot}; q[Pelvis] unused
    Vec3& operator[](int j) { return q[j]; }
    const Vec3& operator[](int j) const { return q[j]; }
    static Pose lerp(const Pose& a, const Pose& b, double t) {
        Pose r;
        for (int i = 0; i < kNumSeg; ++i) r.q[i] = a.q[i] + (b.q[i] - a.q[i]) * t;
        return r;
    }
};

struct Segment {
    std::string name;
    int parent = -1;
    Vec3 jointPos;     // joint location in parent's frame (neutral standing)
    double mass = 0;
    Vec3 com;          // COM in own frame
    Mat3 inertia;      // about COM, own frame
    Vec3 distal;       // distal end point in own frame (for drawing)
};

struct ContactPoint {
    int seg;
    Vec3 local;        // in segment frame
    std::string name;
};

struct BodyParams {
    double mass = 62.0;     // kg   (GUESS: typical elite male tumbler; adjust per athlete)
    double height = 1.68;   // m
};

class Body {
public:
    explicit Body(const BodyParams& p = {});
    const std::array<Segment, kNumSeg>& segments() const { return seg_; }
    const std::vector<ContactPoint>& contacts() const { return contacts_; }
    double totalMass() const { return totalMass_; }
    const BodyParams& params() const { return params_; }

    // Rotation of child relative to parent for joint j given anatomical angles.
    static Mat3 jointRotation(int j, const Vec3& a);
    // ... and back: the anatomical angles that give R (abduction within +-90 deg).
    static Vec3 jointAngles(int j, const Mat3& R);
    // Angular velocity of child relative to parent, expressed in PARENT frame,
    // for anatomical angles a and their rates ad.
    static Vec3 jointAngVel(int j, const Vec3& a, const Vec3& ad);
    static void jointTurn(int j, const Vec3& a, const Vec3& ad, Mat3& R, Vec3& w);   // the two in one go

    // Forward kinematics in the ROOT (pelvis) frame.
    struct Frame {
        std::array<Mat3, kNumSeg> R;   // segment orientation in root frame
        std::array<Vec3, kNumSeg> o;   // segment origin (joint) in root frame
    };
    Frame fk(const Pose& p) const;

    // Aggregate whole-body quantities in the root frame.
    struct Aggregate {
        Vec3 com;            // whole-body COM (root frame)
        Mat3 inertia;        // whole-body inertia about COM (root frame)
    };
    Aggregate aggregate(const Frame& f) const;

private:
    BodyParams params_;
    std::array<Segment, kNumSeg> seg_;
    std::vector<ContactPoint> contacts_;
    double totalMass_ = 0;
};

constexpr double kForearmNeutral = -80 * 3.14159265358979323846 / 180;   // elbow rot, thumb up

// Some reference poses
Pose standingPose();             // arms down by sides
Pose armsUpPose();               // straight body, arms overhead
Pose tuckPose();                 // tight tuck
Pose pikePose();                 // closed pike, arms to shins

}  // namespace tumble
