// Walking freely about the gym (a test, on its own branch): the tumbler walks and runs where the player steers him,
// and goes up to one of the places there to run at. How trunk, arms and feet move is recorded (gait_motion.inc); where the
// feet come down is worked out as he goes: a foot on the floor stays there, the legs follow from where hips and feet are. The pass itself is a LiveRun as always.
//
// Everything here is in the hall frame (env.hpp): x along the tracks, y across, z = 0 the top of the track.
#pragma once
#include <array>
#include <memory>
#include <vector>
#include "game.hpp"
#include "scene.hpp"

struct Gait;
namespace roam {

// The places to run at, side by side in the gym, all in the direction of x.
const std::vector<Layout::Lane>& lanes();
// Height of what is under (x, y): floor, carpet, equipment.
double ground(double x, double y);
// Which lane he is nearest to.
int nearest(double x, double y);

class Walker {
public:
    Walker();
    // Stands there at once. feet: a sample (of a lane's run-up) whose stance he takes when he stands.
    void place(double x, double y, double yaw);
    // Goes on from how he is in s (the end of a pass), easing into standing.
    void from(const Sample& s);
    // Where the player wants him to go (m/s, in the hall).
    void steer(double vx, double vy) { wx_ = vx; wy_ = vy; auto_ = false; }
    // Goes to this spot by himself and turns to where the lanes go; there() once he stands on it.
    void goTo(const Sample& stand);
    bool going() const { return auto_; }
    bool there() const;
    Sample step(double dt);
    double x() const { return p_.x; }
    double y() const { return p_.y; }
    double yaw() const { return yaw_; }
    double speed() const { return tumble::norm(v_); }
    static constexpr double kWalk = 1.4, kRun = 4.6;    // m/s [GUESS: an easy walk, a run with something left]

private:
    struct Foot {
        tumble::Vec3 ball;           // on the floor below the ball of the foot
        double yaw = 0;
        tumble::Vec3 from;           // where it left the floor, and how it was turned
        double pitch = 0;            // up on its ball, or (below 0) on its heel
        double fromYaw = 0, last = 0, lastV = 0;    // (last: the height it was drawn at)
        bool down = true;
        double next = 0, strain = 0; // the height it is on or will be; how far it is out of the leg's reach
        double u = 0, since = 0;     // how far through its swing; the beat it left the floor at
    };
    tumble::Vec3 home(int side, double yaw) const;       // from below the hips to the ball of the foot, standing
    Sample pose() const;
    double roll(int k) const;
    using Mix = std::array<double, 3>;                   // walk, jog, run
    Mix gait() const;
    double of(double Gait::*m) const;
    double swing(int c, double u) const;
    tumble::Body body_;
    tumble::Vec3 p_, v_;             // on the floor below the hips; speed
    double yaw_ = 0, turn_ = 0;      // where he faces; how fast he turns
    double wx_ = 0, wy_ = 0;
    bool auto_ = false;
    tumble::Vec3 goal_, round_;      // his mark; first round the trampoline
    bool rounds_ = false;
    double goalYaw_ = 0;
    double phase_ = 0;               // of the left foot: 0 = it comes down
    double pace_ = 0, amp_ = 0;      // speed the steps go by (m/s); 0 standing .. 1 full steps
    double look_ = 0;                // head and shoulders turned ahead of the rest
    double floor_ = 0, floorV_ = 0, sink_ = 0, sinkV_ = 0;    // height he goes by, eased; how far the hips are down for the legs to reach
    double lean_ = 0, slant_ = 0;    // forward as he speeds up; into a turn
    double stand_ = 0, wide_ = 0.09, ahead_ = 0.11;   // height of the hips, stance
    double clock_ = 0, still_ = 0;
    Foot foot_[2];
    Sample was_;                     // eased out of this
    double wasFor_ = 0, wasOver_ = 0;
};

// From a (u = 0) to b (1), every joint by its own turn.
Sample mix(const Sample& a, const Sample& b, double u);

// Looks at him from behind and swings round after him.
struct Cam {
    double yaw = 0, tall = 0.28;     // where it looks, how far down
    double far = 4.6;
    tumble::Vec3 at;
    bool init = false;
    double byHand = 0;               // s for which it leaves the player's own turn alone
    void turn(double by, double down) { yaw += by; tall = std::clamp(tall + down, 0.05, 0.9); byHand = 1.5; }
    Camera update(const Sample& s, double heading, double speed, double dt);
};

}  // namespace roam
