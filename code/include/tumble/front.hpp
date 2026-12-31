// The front salto off a mini-tramp: the last step of the run and the hurdle, the feet on the
// bed, the flight with what the player holds in the air, and down to the pose the next
// element (or the landing) begins in. Played, as the clips are: the body follows it exactly.
//
// Frame as everywhere in the engine: x along the pass, z = 0 the top of the competition
// track. He runs and lands facing +x; a half twist turns him to face back down the pass.
// How it goes follows film (24 pictures a second) of trampet passes: 0.14 to 0.19 s on the
// bed, two somersaults in 1.05 to 1.2 s up onto a plateau, three in 1.4 s down onto a mat.
#pragma once
#include "tumble/body.hpp"
#include "tumble/motion.hpp"

namespace tumble {

// The shape the player holds in a salto that is decided in the air. Open: he
// lays out and kills the rotation (a single). Tucked, piked or tight (straight,
// arms in, slightly arched) he turns faster for as long as it is held; letting
// go is the kick-out: he opens and stays open until his feet come down, and how
// far round he is by then depends on when he let go.
enum class Shape { Open, Tuck, Pike, Tight };

// The bed he jumps off: where the balls of his feet go, how high it is there and how steep.
struct Bed {
    double x = 0, z = 0.185;     // m
    double slope = 0.40;         // rad, rising along the pass
};

class FrontSalto {
public:
    static constexpr double kOnBed = 0.17;      // s his feet are on the bed (film: 0.14 to 0.19)
    static constexpr double kHurdle = 0.38;     // s in the air before it (film: 0.35 to 0.4)
    static constexpr double kLatePress = 0.07;  // s after the touchdown up to which Space still counts

    // Where he is to come down: facing along the pass, or back down it (after an odd
    // number of half twists).
    struct Goal {
        Pose pose, rate;
        Quat q;
        double comZ = 0.9;       // height of his centre of mass
    };
    struct Goals { Goal ahead, back; };
    struct Setting {
        Bed bed;
        double vx = 5.8;         // speed along the pass as his feet touch the bed (m/s)
        double x0 = 3, x1 = 6;   // between these he should come down (his centre of mass, m)
        double vz = 5.7;         // how fast he leaves the bed upwards without a press in time ...
        double press = 1.0;      // ... and how much more he gets for a perfect one (m/s)
        double spin = 1;         // how fast he turns in a shape next to the best
        double clean = 0.7;      // so much too far round or too short (rad) he still lands clean
        bool saves = true;       // he opens by himself when it is high time
    };
    // As the feet touch the bed, at t = 0.
    void begin(const Body& body, const Setting& s, const Goals& goals);
    // The pose and speed he touches the bed with (what the hurdle leads into).
    static MotionState touchdown(const Body& body, const Setting& s);

    void press(double quality);          // Space: 0 to 1; on the bed for kLatePress at the latest
    void hold(Shape s);                  // the shape held, from any moment on
    void twist(bool down);               // Shift: a tap is one half twist, held he twists on up to a half (1/2, 1 1/2, ...)
    void step(double dt);
    // What he comes down for has changed (another element was picked): until settled().
    void aim(const Goals& goals) { if (!locked_) { goals_ = goals; setGoal(); } }
    // The last moment to change anything has come: he opens and ends his twist now, and
    // halves(), came() and falls() are final. True once; the next step goes to the landing.
    bool settles(double dt);
    void lead(const Goals& goals, double off = 0) { goals_ = goals; off_ = off; }    // ... and, right then, where that takes him
    MotionState state() const;

    double t() const { return t_; }
    bool onBed() const { return t_ < kOnBed; }
    double lands() const { return kOnBed + T_; }                 // when he is down (s from the touchdown on the bed)
    double left() const { return lands() - t_; }
    bool settled() const { return !onBed() && (locked_ || decided_); }         // how he comes down can't change any more
    bool done() const { return !onBed() && left() <= 1e-9; }
    int halves() const { return halves_; }                       // half twists he comes down with
    bool backward() const { return halves_ % 2 != 0; }
    int somersaults() const { return n_; }
    int came() const { return came_; }                           // -1 short, 0 clean, +1 over-rotated
    bool falls() const { return fall_; }
    double leaves() const;                                       // how far over he leaves the bed (rad): the line from his toes to his centre of mass, he is folded
    double turned() const;                                       // somersaults since the bed
    double twisted() const { return tw_ / (2 * 3.14159265358979323846); }
    double spin() const { return thd_ / (2 * 3.14159265358979323846); }
    bool twisting() const { return !onBed() && (shift_ || baraniAt_ || twEnd_ > t_); }
    Shape shape() const { return held_; }
    Shape used() const { return used_; }                         // the shape he was in longest
    // Seconds to the best moment to let go (negative: past it); 9: nothing to time.
    double toBest() const { return best_; }
    // What he would do let go now: somersaults, and how he would come down.
    void letGo(int& n, int& came, bool& fall) const;
    Vec3 com() const { return c_; }
    Vec3 vcom() const { return v_; }
    double speed() const { return onBed() ? v1_.x : v_.x; }      // along the pass, as he leaves the bed

private:
    struct Joints { Pose a, ad; };
    Joints onBedAt(double t) const;
    void planBed(double t0);
    Pose shapePose(Shape s, double since) const;
    double shapeRate(Shape s, double since) const;
    double wrap() const;
    Pose baraniArms(Pose p) const;
    double folded() const;
    void makeBarani();
    void startBarani();
    double opening(double l, double wrap) const;
    Pose aimed(double since, double air, double wrap, double* L) const;   // (since: in the shape, air: off the bed, s)
    double inertia(const Pose& a) const;
    double landing(int n) const { return 2 * 3.14159265358979323846 * n + goalSom_; }
    bool highForThree() const;
    double comes(double th, double L, double l, double since, double wrap) const;
    double fromHere() const;             // how far round he comes down by himself, let go now (rad)
    void judge(double at, int& n, int& came, bool& fall) const;
    void setGoal();
    void lookAhead();
    void planTwist(double to, double D);
    void startTwist();
    void endTwist(bool tap);
    void makeWaiting();
    int nextHalf() const;
    double twistPace() const;
    Shape now() const;
    void lock(double dt);

    const Body* body_ = nullptr;
    Setting s_;
    Goals goals_;
    double t_ = 0;
    // on the bed
    Pose a0_;
    double th0_ = 0, th1_ = 0, thd0_ = 0, thd1_ = 0;
    Vec3 c0_, v0_, c1_, v1_;
    double tb_ = 0;                      // since when the way of his centre of mass goes as planned
    double quality_ = 0;
    // the state
    Vec3 c_, v_;
    double th_ = 0, thd_ = 0, tw_ = 0, twd_ = 0, twdd_ = 0, lean_ = 0, leand_ = 0;
    Pose a_, ad_;
    // in the air
    double T_ = 1.2;
    double L_ = 0;                       // momentum about the cross axis
    Shape held_ = Shape::Open, used_ = Shape::Open;
    double since_ = 0, heldFor_[4] = {};
    double heldFrom_ = 0;                // when he went into it (s since he left the bed)
    double off_ = 0;                                    // how much further round than that he is as he comes down (rad)
    int n_ = 1, came_ = 0;
    bool fall_ = false, locked_ = false;
    bool three_ = false;                 // straight he goes for three
    double floats_ = 0;   // how slowly he turns once he has let go: laid out wide (0 to 1)
    double best_ = 9, nextLook_ = 0, most_ = 0;
    std::vector<double> open_[5];        // turns (rad per unit of momentum) made so long after letting go of each shape, and of the tuck he twists in
    // the twist
    bool shift_ = false;
    double shiftAt_ = 0;
    int halves_ = 0, waiting_ = 0;       // ... and taps that wait until he opens
    bool holdTwist_ = false, decided_ = false;
    bool barani_ = false;                // the single half twist, made with the arms at his sides ...
    int baraniAt_ = 0;                   // ... and the somersault he waits for to make it (0: he doesn't)
    double tw0_ = 0, twC_[6] = {}, twStart_ = 0, twEnd_ = -1;
    // the last moments before he is down
    Goal goal_;
    double goalSom_ = 0, goalLean_ = 0, goalTwist_ = 0;
    double tl_ = 0, lth_ = 0, lthd_ = 0, lthTo_ = 0, lthdTo_ = 0, llean_ = 0, lleand_ = 0;
    Pose la_, lad_;
};

// The run up to the bed: `run` until his left foot leaves the floor at `leave`, the last push
// a little higher, and the hurdle onto both feet. It ends at t = 0 with the state of
// FrontSalto::touchdown. floor: height of what he runs on. pace: the same steps, slower.
RefMotion runOntoBed(const Body& body, const RefMotion& run, double leave, const FrontSalto::Setting& s, double floor = 0, double pace = 1);
// The speed he has when he gets there (m/s).
double hurdleSpeed(const Body& body, const RefMotion& run, double leave, double pace = 1);

// Moves the body's root by `by` and keeps this foot where it was: hip, knee and ankle give way.
Pose footStays(const Body& body, const Pose& a, const Quat& q, const Vec3& by, int side);

}  // namespace tumble
