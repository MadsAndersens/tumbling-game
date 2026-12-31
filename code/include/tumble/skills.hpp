// Skills, techniques and the pass controller.
//
// A skill is a technique: a schedule of joint targets for the MotorProgram that
// reacts to contact events (feet/hands touchdown, takeoff) and to flight
// progress (somersault/twist angles). The physics decides what actually
// happens: the same technique executed at the wrong time gives a different
// (possibly failed) result.
#pragma once

#define TUMBLE_TAKEOFF_BEAT 1   // a salto takes off as well as its press was timed (`beat`)
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "tumble/clip.hpp"
#include "tumble/front.hpp"
#include "tumble/loads.hpp"
#include "tumble/setup.hpp"
#include "tumble/sim.hpp"

namespace tumble {

enum class SkillId { RoundOff, BackHandspring, Whip, BackTuck, BackLayout, FullTwist, DoubleFull, DoubleBackTuck, Landing,
                     // big saltos played from clips; the engine runs them on
                     // the double back's technique (baseSkill) with their own
                     // clip, somersault count and twist
                     DoubleLayout, FullFullLayout, FullFullTuck, TripleBackTuck, Miller,
                     // half and 1 1/2 twists (single layouts on the full's technique):
                     // they land facing forward, so they end the pass
                     HalfTwist, OneHalfTwist,
                     // tucked doubles with one full twist in the 1st / 2nd salto
                     FullInTuck, FullOutTuck,
                     // piked single salto (on the back tuck's technique)
                     BackPike,
                     // clip keys only: a big skill's missed exit (exit_short, exit_over)
                     ExitShort, ExitOver,
                     // straight doubles with one full twist in the 1st / 2nd salto
                     FullInLayout, FullOutLayout,
                     // a salto with nothing decided but the takeoff: what it
                     // becomes is up to the shape held in the air (setElement
                     // only; pass() and the reports have what it is by then)
                     Salto,
                     // off a mini-tramp, forwards; what it becomes is decided in the
                     // air too (front.hpp). The first element of a pass over a setup
                     FrontSalto,
                     // decided in the air only: three somersaults straight, and four
                     // (they play the clips of the double layout and of the triple tuck)
                     TripleLayout, QuadBackTuck };
SkillId baseSkill(SkillId id);        // technique the element runs on (itself for the 8)
double skillSomersaults(SkillId id);  // 1 to 4 (0 for links)
double skillTwists(SkillId id);
std::vector<SkillId> bigSkills();     // the clip-played big saltos
const char* skillName(SkillId id);
SkillId skillFromName(const std::string& n);
std::vector<SkillId> allSkills();  // the 8 skills (not Landing)

using Params = std::map<std::string, double>;
Params defaultParams(SkillId id);

// Player inputs that can be issued during a skill. The autopilot issues the
// same inputs at good times; a human player issues them via the game front end.
// TwistHold: twist starts and the arms stay wrapped while held (Coach only
// auto-unwraps when the landing is close). TwistRelease: Coach picks the
// nearest half turn >= the twist done that can still be reached and unwraps
// for it; Elite (twistSnap off) unwraps now. Unwrap: open the wrap now.
enum class Input { Tuck, Open, Twist, Push, TwistHold, TwistRelease, Unwrap };

struct SkillReport {
    SkillId id;
    double tStart = 0;           // touchdown that started the skill (feet, or lunge foot)
    double xStart = 0;           // where the COM was then, along the track (m)
    double tTakeoff = 0;         // last foot/hand leaving the floor before final flight
    double contactTime = 0;      // final takeoff contact duration
    double preHandFlight = 0;    // handsprings: flight from feet takeoff to hand contact
    double tFeetOff = 0;
    double legFeetOff = 0;       // hip->ankle line from vertical when the feet leave (deg, + = feet ahead in +x)
    double hipFeetOff = 0;       // hip flexion when the feet leave (deg, 0 = straight, - = arched)
    double hipLand = 0;          // hip flexion at landing (deg)
    double leanFeetOff = 0;      // pelvis lean when the feet leave (rad, as leanLand)
    Vec3 vFeetOff;               // COM velocity when the feet leave
    double leanHands = 0;        // handsprings: pelvis lean at hand contact
    double comHands = 0;         // handsprings: COM height at hand contact
    double peakGrf = 0;          // peak vertical ground reaction during takeoff contact (N)
    Vec3 vTakeoff;               // COM velocity at takeoff
    double pace = 1;             // a whip: vTakeoff.x / pace is the speed that counts for the next skill (see speedCarried)
    Vec3 LTakeoff;               // angular momentum about COM at takeoff
    double comTakeoff = 0;       // COM height at takeoff
    double flightTime = 0;       // final flight duration
    double peakCom = 0;          // highest COM during final flight
    double somersault = 0;       // somersault rotation from takeoff to landing (rev)
    double twist = 0;            // twist rotation during flight (rev)
    double maxTilt = 0;          // max tilt of the trunk long axis away from the plane normal to L (deg)
    double beat = 0;             // how far off the right moment he took off (s, - too early, + too late; see `beat` in PassController)
    double vLandVert = 0;        // vertical COM speed at landing
    double vLandHoriz = 0;       // horizontal COM speed at landing (+ = direction of travel)
    double leanLand = 0;         // pelvis lean at landing (rad, same convention as startLean)
    double omegaLand = 0;        // pelvis somersault angular velocity at landing (rad/s, as startOmega)
    double yawLand = 0;          // heading error at landing: pelvis lateral axis vs facing back down the track (deg)
    double twistRateLand = 0;    // angular velocity about the long axis at landing (rad/s)
    double rollLand = 0;
    double comLand = 0;          // COM height at landing (m)
    double legLand = 0;          // feet relative to the hips at landing: angle of hip->ankle line from vertical, + = feet ahead in +x (deg)         // long axis tipped sideways out of the x-z plane at landing (deg)
    double trunkAngleLand = 0;   // trunk angle from vertical at landing (deg, + = leaning back relative to travel)
    bool landedOnFeet = true;
    double facingLand = 0;       // heading of the pelvis front at landing (deg; 0 = +x, 180 = -x)
    double strengthRatio = 0;    // worst peak joint moment / strength limit during the skill
    int worstJoint = 0;
    // Landing (last element): balance at the end of the landing phase
    double comOverFeet = 0;      // horizontal COM offset from the middle of the feet along x (m)
    bool stuck = false;          // COM over the feet and almost stopped
    double step = 0;             // ... or how far he had to step to save it (m, along the track and to the side)
    bool hands = false;          // ... or that he went down onto his hands and got up again
    double standAt = -1;         // landing: time from touchdown to the start of the stand-up
    // A salto decided in the air (SkillId::Salto; id is what it became)
    bool free = false;
    Shape shape = Shape::Open;   // the shape he let go of last (a piked double is a DoubleBackTuck by its id)
    double held[4] = {};         // s in each shape (Open: without one, with Shift alone or nothing held)
    double twistFirst = 0;       // the twists he had made after the first somersault
    double kickOut = 0;          // s he let go too late (+) or too early (-)
    int came = 0;                // how he came down: -1 short, 0 clean, +1 over-rotated
    double style = 1;            // how clean his lines were, 0 to 1: Athlete::style, a little more or less from skill to skill (for judges and pictures: it changes nothing else)
    std::array<double, kNumSeg> peakMoment{};
};

// What a tumbler calls a salto decided in the air, by its somersaults, twists and
// shapes: "Quad full", "Double full-in", "Miller", "Killer", "Double back pike" ...
std::string saltoName(const SkillReport& r);
std::string frontName(int somersaults, int halves, Shape s);   // ... and one forwards

// Where he jumps off a trampoline of a setup, forwards (x from the setup's front edge, height in the engine's frame).
Bed bedOf(const Setup& s, int piece);

// What a tumbler can do, each from 0 (one from a club who has just begun with this) to 1
// (world class: the one everything in here is tuned for). The difficulty (`level`) comes on
// top. No skill is ever refused: with less he tries, and comes up short. [GUESS: how much
// each one takes away at 0]
#define TUMBLE_HAS_ATHLETE 1
struct Athlete {
    double speed = 1;       // how fast he comes in, and how fast his whips get
    double strength = 1;    // how high he gets with the speed he has
    double rotation = 1;    // how fast he turns in a shape, and twists
    double technique = 1;   // how exactly Space and the kick-out have to be timed, and the speed he keeps in whips and out of saltos
    double style = 1;       // how clean his lines are
};

// What he tumbles on. The competition track gives 15 cm under him for a tenth of a second.
// An air track pumped hard: it gives 12 cm, his whips have the time they have on film, his
// saltos go higher and turn slower than on the track, and he has more time for every key.
// [GUESS: how much for the saltos and the keys. Measured on an air floor, thinner than an air
// track: 0.157 s on it instead of 0.138 in the takeoff for a back salto, at the same force;
// Sands and others 2013]
#define TUMBLE_HAS_AIR_TRACK 1
enum class Surface { Track, AirTrack };

struct Frame {
    double t;
    std::array<Vec3, kNumSeg> origin, distal;
    Vec3 com;
    std::vector<Vec3> grf;  // per contact point
    int skill;
};

class PassController {
public:
    PassController(Simulator& sim, std::vector<SkillId> pass, std::vector<Params> params = {});

    // Initialize at t = 0: the first hand touching in the round-off or, if the
    // pass does not start with one, just above the floor with an initial speed.
    // The round-off is played from its reference motion (motion.hpp) until the
    // feet land, where the physics takes over; approachSpeed (m/s, the run)
    // sets how fast it is played.
    void reset(double approachSpeed = 6.5);

    // Run until the pass ends (landed and settled, crashed, or tMax).
    void run(double tMax = 12.0, double dt = 4e-4, std::vector<Frame>* frames = nullptr, double frameDt = 1.0 / 120);
    // Advance by one step (for interactive use).
    void step(double dt) { advance(dt); if (!inRollout_) { liftStep(dt); feetDown(dt); } }
    void input(Input in);           // player input (Tuck/Twist before takeoff are held until the flight starts)
    // Free play: replace the element that starts at the next touchdown (any
    // skill or SkillId::Landing to end the pass); the pass is cut after it.
    // Returns false once the pass is over. Call before that touchdown; with
    // adaptive=false the element uses its tuned "<prev>__<skill>" technique.
    bool chooseNext(SkillId next, const Params& overrides = {});
    // Same for any later element (idx > currentSkill(), at most one past the
    // last chosen one). The adaptive autopilot plans each contact for the
    // element after it, so with adaptive=true choose two ahead.
    bool setElement(int idx, SkillId next, const Params& overrides = {});
    // True while setElement(idx) is accepted. Element currentSkill() + 1 can be
    // chosen until its touchdown: the rest of the flight is aimed at its first
    // pose. For kLateChoice s after that touchdown it is currentSkill(), and can
    // still be replaced: the contact goes on into the new element from the pose
    // he is in. A landing gives him longer (kLateLanding): a pass that seemed to
    // end there goes on.
    bool canChoose(int idx) const;
    // The shape held, for a salto that is decided in the air (SkillId::Salto).
    // To be called whenever the keys held change, on the floor or in the air:
    // he changes his shape as often as he is told to, up to 0.3 s before the
    // landing. Shift goes to input(TwistHold / TwistRelease) just as directly.
    // The last key let go is the kick-out.
    void hold(Shape s);
    // Where he is in such a salto, for the screen.
    struct Air {
        bool salto = false;        // he is in the air in one
        Shape shape = Shape::Open; // the shape he is in (Open with Shift held: straight, the arms in)
        bool out = false;          // he has kicked out: he stays open until he lands, unless a key goes down again ...
        bool again = false;        // ... for which there is time left
        bool twisting = false;     // the arms are in for a twist
        double som = 0, twist = 0; // somersaults and twists so far
        double twistTo = 0;        // twists he ends up with if Shift is let go now ...
        double twistMost = 0;      // ... and if it is held on (or pressed now and held)
        double spin = 0;           // somersaults a second
        SkillId landsAs = SkillId::BackLayout;   // what he lands if he lets go now
        double off = 0;            // ... and how far over (+) or short (-) of a clean landing he would come by himself (somersaults)
        int came = 0;              // ... so he lands: 0 clean, -1 short (into a high whip), +1 over (into a handspring)
        bool falls = false;        // ... or that is too much: he falls, short or over
        double kickOut = 0;        // s to the best moment to let go of everything (negative: past it); 9: nothing to time
        double left = 0;           // s until his feet are down
        std::string name;          // what it is if he lets go now (saltoName)
    };
    Air air() const;
    // A freestyle setup: the pieces he goes over, its front edge at x0. Set it before reset().
    // A pass that begins with SkillId::FrontSalto starts as his feet touch the bed of its first
    // trampoline (at t = 0), with FrontSalto::touchdown(frontSetting()). In the air hold() and
    // input(TwistHold / TwistRelease) as in any salto; a tap on Shift is a half twist.
    // Down facing backward the next element goes on from it, as from a double back. Facing
    // forward on a track he goes straight into a round-off: that becomes the next element,
    // in front of what was picked.
#define TUMBLE_HAS_COURSE 1
    void setCourse(const Setup& s, double x0);
    int trampolineAt(double x) const;               // the piece, if a bed he can take off from is there; -1 if not
    bool trampolineAhead(double x) const;          // is there one still to come, past x?
    bool ontoBed() const;                          // does he come down on one out of this flight?
    static FrontSalto::Setting frontSetting(const Setup& s, double x0, int piece, const Athlete& a, double level);
    bool punch(double quality);      // Space for that takeoff, 0 to 1; false: his feet are not on the bed any more, or it is no such one
    double toBed() const;            // s until they touch it (negative: since)
    bool fronting() const { return fronting_; }
    // How high (m) the ground is that z = 0 stands for now: to be added to all heights that are drawn.
    double lift() const { return lift_ + bedHold_ - matSunk_; }
    // How deep (m) he and the soft mat at the end of a setup are down in it, beyond what the engine's own mat gives.
    double matSunk() const { return matSunk_; }
    // Element idx is a back handspring he can't get out of: he came over-rotated
    // out of the double before it (Mads: that forces one, and it costs speed).
    // Nothing else is taken there but the landing on the mat; a pick is for the
    // element after it. Known from the takeoff of the double.
    bool forcedHandspring(int idx) const { return exitKind_ > 0 && idx == exitIdx_ + 1 && idx >= cur_; }
    static constexpr double kLateChoice = 0.08, kLateLanding = 0.08;
    // s after the touchdown until which the tight straight shape and the tuck still change the takeoff
    static constexpr double kLateUp = 0.025, kLateTuck = 0.05;
    // He stands on his feet (the contact of an element, or the landing).
    bool onFeet() const { return phase_ == Phase::FeetContact; }
    // Where the pass is to end: element n (counted from 0, the round-off) is to
    // take off from between x0 and x1 (his centre of mass at the touchdown, m along
    // the track; his feet come down 0.45 m further on). When the whips up to there
    // would bring him short of that or past it, every one of them flies a little
    // longer or shorter: as much as it takes, at most `most` metres each. Planned
    // anew at every whip, so whatever he does on the way counts. n < 0: no aim.
    void aimAt(int n, double x0, double x1, double most = 0.4) { aim_ = {n, x0, x1, most}; aimMiss_ = 0; }
    // How far off that he will take off all the same (m, - short of x0, + past x1),
    // as it looked at his last touchdown for a whip.
    double aimMiss() const { return aimMiss_; }
    // The speed along the track that counts for the next skill (m/s): what he has
    // gathered over the whips. In a whip he goes along a little more slowly than that.
    double speedCarried() const;
    // How far a whip goes by itself, from its touchdown to the next one (m), leaving
    // the floor at vx along the track and vz up; into a salto it comes down lower.
    // (An override "reach" of a whip sets how far it is to go: at most 0.45 m off that.)
    static double whipReach(double vx, double vz = 1.82, bool intoSalto = false);
    // Seconds until his feet come down, where the next element starts: what a
    // press is timed against. 0 on the feet; over the hands and down from them
    // in a round-off or a back handspring.
    double timeToLanding() const;
    SkillId nextSkill() const { return cur_ + 1 < (int)variant_.size() ? variant_[cur_ + 1] : SkillId::Landing; }
    const std::vector<SkillId>& pass() const { return variant_; }
    // Who is tumbling: set it before reset(), for the whole pass. runPace() is how fast he
    // runs in next to the best (1): the run-up is to be shown that much slower. reset() takes
    // the speed of the best, as ever.
    Athlete athlete;
    double runPace() const { return runPace(athlete); }
    static double runPace(const Athlete& a) { return able(a.speed, 0.86); }
    // How far from the hands of his round-off he comes down for element n when there is nothing
    // but whips before it (m, his centre of mass): where the mat has to be. It plays the pass
    // to find out (0.1 s) and keeps nothing: any thread may ask for any tumbler.
    static double wayTo(int n, const Athlete& a, double level, Surface on = Surface::Track);
    // What the track is made of, up to the mat at its end: set it before reset(), too.
    Surface surface = Surface::Track;
    bool autopilot = true;          // issue inputs automatically
    // Adaptive technique: at each touchdown (feet or hands) the autopilot tries
    // variations of the contact technique in short look-ahead simulations and
    // keeps the one that best delivers what comes next (see adaptContact()).
    // Not used in guided round-off passes: the guidance already holds every
    // contact to its tuned nominal, which the look-ahead would only detune.
    bool adaptive = true;
    // Contact guidance [APPROXIMATION, Mads 2026-12-22: natural-looking,
    // dependable links matter more than strict physical purity]. In each feet
    // or hand contact of a linking element or salto takeoff, a small capped
    // force at the pelvis and a pitch torque make the COM velocity and the
    // angular momentum follow the nominal contact (recorded once per
    // transition from the tuned technique), so each element hands the next one
    // the entry its technique was tuned for. Flight stays ballistic.
    bool guided = true;
    // Twist assist ("Coach"): after the player starts a twist, the arms
    // unwrap automatically so the twist ends on the nearest half turn it can
    // still reach (only the timing is helped; flight obeys physics).
    // twistTarget(): the half turns it is aiming for (0 until a twist starts).
    bool twistSnap = false;
    double twistTarget() const { return twistTarget_; }
    // Compute the nominal contacts of every transition up front (they are
    // otherwise computed on first use, ~0.5-1 s each). Thread-safe.
    static void warmGuides();
    // Reference clip for a skill (nullptr clears): its joint-angle curves are
    // followed in every element of that skill (feet contact, air, hands, air),
    // contact in real time, air stretched to the predicted flight time.
    // built-in clips (whip, double back, first whip after the round-off) are
    // used where no clip was set; false = the fully simulated mode
    static bool useDefaultClips;
    static void setClip(SkillId s, std::shared_ptr<Clip> c);
    static void setClip(SkillId prev, SkillId s, std::shared_ptr<Clip> c);   // for this transition only
    // any clip key: "skill", "prev__skill", "skill__to__next", "prev__skill__to__next"
    static void setClip(const std::string& key, std::shared_ptr<Clip> clip);
    // Tuning: override tuned techniques ("<prev>__<skill>" -> keys) for
    // passes run on this thread; guide references are re-recorded with them.
    static void setTechniqueOverrides(const std::map<std::string, Params>& o);
    struct GuideRec;                   // recorded nominal contact (skills.cpp)

    const std::vector<SkillReport>& reports() const { return reports_; }
    const std::vector<Params>& params() const { return params_; }
    bool finished() const { return finished_; }
    // after a fall: keep calling step() while this is true, he goes limp and
    // falls (about 1.5 s); finished() is already true then
    bool settling() const;
    bool crashed() const { return crashed_; }
    bool falling() const { return falling_; }   // from the touch on in a fall that plays its clip; crashed() comes at the end of it
    std::string crashReason() const { return crashReason_; }
    int currentSkill() const { return cur_; }

    // His body as it is to be drawn: kinematics() of the simulator with the feet as a
    // tumbler puts them down. They hang until the toes touch and roll down onto the
    // heels, and in a deep squat the heels come up: an ankle bends only so far. Nothing
    // but the feet is turned, about the ankles, and only here: heights, times and when
    // he is down go by the flat feet of kinematics(), as ever.
    Kinematics shown() const;

    // Somersault angle (rad, unwrapped, + = rotation in the direction of travel)
    double somersaultAngle() const { return theta_; }
    double twistAngle() const { return psi_; }

private:
    void advance(double dt);
    enum class Phase { PreContact, FeetContact, Flight1, HandContact, Flight, Done };
    void onFeetTouchdown();
    void onTakeoff();
    void onHandTouchdown();
    Vec3 steerTorque(const Kinematics& k, const std::vector<Vec3>& F, bool twisting, double contactTwist) const;
    void onHandTakeoff();
    void onFlightLanded();
    void flightUpdate();
    void beginSkill(int idx);
    void closeSkillLoads();
    void setupLanding();
    void landingBalance();
    void footFlatten();
    // The feet of shown(), left and right (see feetDown)
    struct Feet {
        bool seen = false, air = false;   // there is something in here; he flies to his feet
        double off = 0, down = -1e9; // since when, and when they come down; or did, the last time
        double point = 0;            // how far he has come to pointing them after a takeoff (0 to 1)
        double hang[2] = {0, 0};     // the furthest his toes have pointed down in that flight (rad, toes up +)
        double ankle[2] = {0, 0}, turn[2] = {0, 0};   // the ankles in shown(); how much further down the toes point there than in the simulator
    } feet_;
    void feetDown(double dt);
    void applyOpen(MotorProgram& m, double t, double arms = -1) const;
    // round-off played from its reference motion (up to the feet landing)
    bool playing_ = false;
    double playRate_ = 1;
    void playStart(double approachSpeed);
    void playStep(double dt);
    double playT0_ = 0, playX_ = 0;       // when its hands go down, and where (later in a pass: out of a front salto)
    double playIn_ = 0, playFall_ = 0, playSide_ = 0, roRate_ = 1;
    void playInStep(double dt);
    Vec3 sampleOf(double t) const;
    // a freestyle setup (course.cpp)
    Setup course_;
    double courseX_ = 0;
    int bed_ = -1;                                   // the trampoline he takes off from, backwards, out of tumbling
    Pose bedOff_, bedOffRate_;                       // how he left it, and when
    double bedOffT_ = -1e9;
    Pose offBedYet(Pose q, double t) const;
    bool onCourse_ = false, fronting_ = false, frontBack_ = false, frontMat_ = false;
    double landZ_ = 0;
    FrontSalto front_;
    double groundAt(double x) const;
    int pieceAt(double x) const;
    void frontStart();
    void frontStep(double dt);
    FrontSalto::Goals frontGoals();
    Air frontAir() const;
    void drive(const MotionState& m, double t, double dt);
    double lift_ = 0, liftFrom_ = 0, liftTo_ = 0, liftT0_ = 0, liftT_ = 1, liftDown_ = -1, liftV_ = 0, liftOff_ = 0;
    double footDown_ = -0.744;                       // where in the round-off's motion he comes in
    double edgeAt_ = 0, driftV_ = 0;                 // where his feet are to come down beside an edge, and how fast he goes there
    int toBed_ = -1;                                 // the trampoline this salto goes for
    static constexpr double kNowhere = -1e9;
    double feetTo_ = kNowhere;                       // where they come down as he is flying now (nowhere: onto his hands, or not known yet)
    bool liftAir_ = false;
    void liftStep(double dt);
    int holdBed_ = -1;                               // the trampoline he is down on, and how much it holds him up
    double holdFrom_ = 0;                            // ... and how deep in it his feet were as he came down (m)
    double bedHold_ = 0;
    void bedHolds(bool air);
    double matSunk_ = 0, matDeep_ = 0, matT0_ = -1, fallV_ = 0;   // ... in the soft mat now, at the deepest, since when, and how fast he came down
    void matGives(bool air);
    void onTrampoline();                            // this contact: which bed is under his feet, and how it gives
    void bedGives(Params& q) const;
    double offEdge(double x) const;
    static constexpr double kFeetAhead = 0.45;       // m, his feet in front of his centre of mass as he comes down from a whip
    void aimOnCourse();
    struct Rollout { bool ok = false; Vec3 v; double Ly = 0, lean = 0, omega = 0;  double yaw = 0, roll = 0; };
    enum class Until { Takeoff, NextTouchdown };
    Rollout rollout(const Params& trial, bool hands, Until until) const;
    void adaptContact(bool hands);
    bool inRollout_ = false;
    double predictLandingH(bool openNow, double arms = -1) const;
    double p(const char* key) const;
    double pd(const char* key, double def) const;   // optional param
    static double able(double v, double least) { return least + (1 - least) * (v < 0 ? 0 : v > 1 ? 1 : v); }   // (`least` for a beginner)
    double on(const char* key, double track, double airTrack) const { return pd(key, surface == Surface::AirTrack ? airTrack : track); }
    int thisTime() const { return cur_ + 64 * (int)pd("pass", 0); }   // which flight it is: this element, of this pass
    double whipTop() const;
    double whipLoss(bool outOfSalto) const;
    double styleNow() const;
    double handsGive(double u) const;
    double window(const char* key, double hard, double medium, double easy) const { return byLevel(key, hard, medium, easy) * able(athlete.technique, pd("abTime", 0.75)) * on("airTime", 1.0, 1.5); }
    double byLevel(const char* key, double hard, double medium, double easy) const;   // ... with a default for each level ("level" 2, 1, 0; 2 if the game says nothing)
    Params buildParams(int i, const Params& overrides) const;
    static double wristSupport();
    void applyPendingInputs();
    void unwrapArms(double t);
    void twistSnapUpdate();
    void twistReach(double& reach, double& lead, double& done, double& tl) const;
    bool tooLateToChoose() const;
    double twistTarget_ = 0;
    bool twistHeld_ = false, twistReleased_ = false, twistSettle_ = false;
    void installTwistSettle();
    // hold-to-twist (see holdTwist)
    enum class Hold { None, On, Off };             // Shift not used in this salto, held, let go
    enum class TwistBy { Clip, Start, Finish };    // he twists along with the clip, goes into the twist, lets it run out
    Hold hold_ = Hold::None;
    TwistBy twistBy_ = TwistBy::Clip;
    double twistPicked_ = 0;                       // the twists decided in the air (0: as planned at the takeoff)
    double holdLeast_ = 0, holdMost_ = 2;          // twists if it is let go at once, and if it is held to the end
    double holdT0_ = 0, holdIn_ = 0;               // since when the arms go in for the twist, and how long that takes them
    bool holdLate_ = false;                        // ... too late for a twist in the first of two somersaults
    double facing0_ = 0;                           // how far he had turned already as he left the track (rad)
    std::vector<std::pair<double, double>> armWay_;   // the arms go their own way through the clip: when the body is at .first they are at .second (empty: together)
    double armBlend_ = 0.1;                        // time they take to get onto it (s)
    double armAt(double s) const;
    double twistNow() const;
    double planSpin() const;
    void flyAs(SkillId v);
    void holdTwist(Input in);
    void pickTwist(double n, TwistBy by, double armBlend);
    std::vector<Input> pendingInputs_;
    std::vector<Params> overrides_;   // caller's param overrides per element
    double approachSpeed_ = 5.0;
    int recordIdx_ = -1;               // reference run: record this element's contacts
    std::shared_ptr<GuideRec> recFeet_, recHands_;
    void installGuide(bool hands);
    void clearGuide();
    std::string guideKey(int idx) const;
    friend struct GuideBuilder;
    SkillId id() const;
    void updateAngles();
    void updateTwist(double dt);
    Frame captureFrame() const;

    Simulator* sim_;
    JointLoadMonitor loads_;
    StrengthLimits strength_;
    std::vector<SkillId> pass_;      // technique of each element (baseSkill)
    std::vector<SkillId> variant_;   // the element itself (clip, name, somersaults, twists)
    int exitIdx_ = -1, exitKind_ = 0;   // element whose landing was a missed exit (-1 short, +1 over)
    int asWhip_ = -1;                   // element that he goes into as out of a whip, whatever was before it (see setElement)
    int clipPrev(int i) const {
        if (i <= 0) return -1;
        if (exitIdx_ == i - 1 && exitKind_ != 0) return (int)(exitKind_ < 0 ? SkillId::ExitShort : SkillId::ExitOver);
        if (i == asWhip_) return (int)SkillId::Whip;
        if (i == 1 && frontBack_) return (int)SkillId::DoubleBackTuck;   // (out of a front salto with a half he comes down as out of a double back)
        // (into a whip out of a salto decided in the air: as out of the double
        // back, a little further round than square, whatever salto it became)
        if (isFree(i - 1) && real(i) == SkillId::Whip && real(i - 1) != SkillId::DoubleLayout) return (int)SkillId::DoubleBackTuck;
        return (int)real(i - 1);
    }
    SkillId real(int i) const { return i >= 0 && i < (int)variant_.size() ? variant_[i] : SkillId::Landing; }
    std::vector<char> free_;             // elements that are decided in the air (SkillId::Salto)
    bool isFree(int i) const { return i >= 0 && i < (int)free_.size() && free_[i]; }
    Shape held_ = Shape::Open;           // the shape the player holds
    struct LandTarget { Pose pose, rate; Quat q; double comZ = 0; };   // joints and their speed, direction of the pelvis, height of the COM
    // The flight of such a salto from when a shape is held in it (nothing held:
    // he flies as any layout does)
    struct Fly {
        bool on = false, out = false;    // a key was held in it; and he is (again) in no shape: open, or straight with the arms in while Shift is held
        bool last = false;               // he left the floor as for the last one
        Shape shape = Shape::Open;       // the shape he is in, or was in last
        double t0 = 0, s0 = 0;           // since when it goes as planned here, and from where in the shape's clip
        double opened = 0;               // since when he is out of the shape
        bool waits = false;              // ... only until the twist is done, the key for one is still down (he can't twist in a pike)
        double L0 = 0, L1 = 0, in = 0.25;   // his momentum about the cross axis then, what it goes to, and how long that takes (s)
        double Lopen = 1e9;              // ... and what it goes to at most once he is open
        double Lheld = 0;                // ... and what he had in the shape
        double pitch = 0, pitch0 = 0;    // how far round he is, running on from the takeoff, and there (rad)
        double best[5] = {};             // when to let go to land after 1 to 4 somersaults
        static constexpr int kTries = 10;
        double at[kTries] = {}, lands[5][kTries] = {};   // how far round (somersaults) he comes down by himself, let go at these moments: out of a single (he kills the rotation), a double, a triple, a quadruple
        double late = 0;                 // how much too late he let go (s)
        double ahead = 0;                // how much further round than he should he comes down for that (rad)
        double further = 0;              // ... and how much, or less, because the next element was picked too late to come down for it (rad)
        double from = 0;                 // over-rotated in the middle of a pass: how far into the handspring's contact (0 to 1) he is as he comes down
        int fall = 0;                    // it is too much to land: -1 he comes down short, +1 over-rotated
        bool falls = false;              // ... and flyShort_ is how much shorter than that fall begins
        double extra = 0;                // the spin (rad/s) that is added to land as planned, after letting go
        double helped = 0;               // the share of the momentum he had in the shape that was help (helpAt): it is not his own when he goes into one again
        int goes = 0;                    // how often he has gone into one
        bool fromBed = false;            // he left a trampoline in it: all his momentum is there from the start
        double folded = 0, before = 0;   // when he first went into a tuck or a pike; and how much of the time he has been in one counts for what he needs now
        double makesUp = 0;              // the momentum he has got on top for what he has lost in between
        double spares = 0;               // what a plain tuck pulls in to turn as quickly as one with a twist, when he is up long enough for three
        double blend = 0;                // ... and what is missing to the momentum he had just before he went into it (it fades in 0.1 s)
        double straight = 9;             // Up held from the floor on and let go with Shift still down: how much further round (rad) than to land a double straight would have come at best (short of it: negative)
        LandTarget goal;                 // where he comes down as long as nothing is decided, and when
        double due = 0;
    } fly_;
    Fly lastShape_;                      // ... as it was in the shape he was in just before this one
    // What letting go of a shape has changed in the pass, to take it back when he
    // goes into a shape again.
    struct Decided {
        std::vector<SkillId> pass, variant;
        std::vector<char> free;
        std::vector<Params> params, overrides;
        int exitIdx = -1, exitKind = 0;
    };
    bool decided_ = false;
    Decided before_, after_;
    Decided plans() const { return {pass_, variant_, free_, params_, overrides_, exitIdx_, exitKind_}; }
    void takeBack();
    // The takeoff of such a salto is as good as its timing. `beat` (an override of
    // the element): when it was picked, s from the touchdown he takes off from,
    // negative before it.
    struct Takeoff {
        double late = 0, early = 0;      // 0 to 1: so much flatter, or steeper, than he should he goes ...
        double keep = 1;                 // ... with so much of his speed
        double spin = 1;                 // and of his momentum about the cross axis
        double snap = 0;                 // 1: right on the beat, 0: a little beside it already
        double over = 0;                 // how much further he is over his feet by then (m)
    };
    double beatOff(int n) const;         // off the right moment (s, - early, + late)
    void offTrampoline(const Takeoff& o, double& vx, double& vz) const;
    void ontoTrampoline(double& vx, double vz);
    Takeoff takeoffAt(double off) const;
    // The twist in such a salto. While Shift is down he twists as fast as the
    // shape lets him, for as many whole turns as there is time for; let go, he
    // finishes the turn he is in.
    struct AirTwist {
        bool on = false, held = false;   // he twists or has twisted; Shift is down
        bool key = false;                // ... to be planned anew: Shift has gone down or been let go, or he has another shape
        bool half = false;               // just tapped before the mat: a half twist will do
        bool off = false;                // he has set it going on the floor (then from and r0 are set)
        double t0 = 0, from = 0, r0 = 0; // since when it goes as planned here, from which angle (rad since the takeoff), how fast then
        double in = 0.15, run = 0, out = 0.15, rate = 0, to = 0;   // speeds up to `rate`, keeps it, lets it run out at `to`
        double since = 0, inBy = 0;      // when the arms started to come in for it, and how far in they were then (0 to 1)
        double with = 0, last = -1;      // the turns (rad) he was going to do as long as Shift and a shape were held together, and when the first of the two was let go ...
        bool even = false;               // Up let go first in a double straight: the turns he still does are spread over the time that is left
        bool all = false;                // ... the other one just after it: that is one kick-out, he does them all
        double ease = 0;                 // ... Shift let go: how much slower he twists for the rest of it (0 to 1), his arms open as far
        double end() const { return t0 + in + run + out; }
        bool ends(double t) const { return on && t > end() - out; }   // the last turn runs out
    } twist_;
    bool shift_ = false;                 // Shift is down, whatever element it is for
    static double twistAt(const AirTwist& w, double t, double* rate = nullptr);
    AirTwist planTwist(AirTwist w, double t, double T, double fast) const;
    double twistFast(bool out) const;
    void airTwist(bool down);
    bool tapped(double t) const;
    double wrapAt(const AirTwist& w, double t) const;   // how far the arms are in for the twist, 0 to 1
    SkillId twisted(SkillId id, double first) const;
    double offBy(int k, double t) const;
    // What he gets for letting go at a moment: so many somersaults, let go so
    // much too late (s), and he lands clean, short (-1) or over (+1), or falls
    struct Outcome { int k = 1; double late = 0, off = 0; int came = 0; bool fall = false; };
    Outcome outcome(double t, bool forced = false) const;
    static Outcome landsAs(int all, double left, double spur, double brake, const std::function<double(int)>& off, const std::function<double(int)>& late, const std::function<bool(int)>& open);
    bool highTime(double t) const;
    int mostRounds(double over) const;
    Shape wanted() const;
    void keysChanged();
    void keysOnFloor(double until);
    void goInto(Shape s);
    void kickOut(bool forced = false);
    void flyShape();
    struct Law { double L1, in, lacks = 0; };   // his momentum goes to L1 within `in` s. (lacks: how far he is short of twice round all the same, rad)
    Outcome outcomeOpen(const AirTwist& w, double L, const Law& law) const;
    Law evenLaw(const AirTwist& w, double L, const Law& other) const;
    struct Lands { double by[4]; };      // how far round he comes down (rad) with each of four such
    Lands comesRound(Simulator& s2, const LandTarget& goal, double t1, double T1, double pitch, double opened, const AirTwist& w, double L, const Law (&to)[4]) const;
    void findKickOut(const LandTarget& goal, double T, const std::vector<double>& turned);
    double momentumIn(Shape s, double before = 0, bool twists = false) const;
    double momentumAt(double since) const;
    double helpAt(double since) const;
    double momentumOut(double L, int k, double since) const;
    double killTo(double L) const;
    double highUp() const, longer() const, tighter(double since) const, pulled(double since) const;
    Pose heldPose(double since, double wrap) const;
    Pose openPose(double since, double T, double wrap) const;
    double fallTime(const LandTarget& goal, const Quat& q) const;
    std::shared_ptr<Clip> clipOf(int i) const;   // the clip element i is played from (between its neighbours), if any
    bool likeOutOfWhip(int idx, bool late) const;
    std::vector<Params> params_;
    std::vector<SkillReport> reports_;
    int cur_ = 0;
    Phase phase_ = Phase::PreContact;
    double tPhase_ = 0;          // time phase started
    double tLastContact_ = -1;
    double theta_ = 0, psi_ = 0;
    double turn_ = 0; bool psiOk_ = false;     // the twist angle at the last step, and whether there was one
    double thetaTakeoff_ = 0, psiTakeoff_ = 0;
    Vec3 prevAxis_;
    bool tucked_ = false, opened_ = false, twisting_ = false, unwrapped_ = false;
    bool finished_ = false, crashed_ = false;
    std::string crashReason_;
    double peakGrf_ = 0;
    double tContactStart_ = 0;
    double vxArrive_ = 0;            // speed down the track at the last touchdown of the feet
    struct Aim { int n = -1; double x0 = 0, x1 = 0, most = 0.4; };
    Aim aim_;                        // where the pass is to end (see aimAt)
    double aimMiss_ = 0;
    double whipUp(double vx, double vz);   // how fast a whip leaves the floor upwards to come down where it should ...
    void whipStyle(double& vx, double& vz);   // ... and at the rhythm of the film, or in a personal style ("whipHeight")
    double snap_ = 0;     // how much of the extra height of a takeoff on the beat at full speed he has (see highUp)
    double pace_ = 1;                      // how fast along he goes in it against the speed that counts
    double whipQuick_ = 1;                 // ... and how much quicker than usual he turns over in it, when it is a short one
    double handsKeep_ = 0;           // what he kept of it over the hands in the last back handspring (0: no clip)
    int clipPhase_ = -1;
    bool legsPrescribed_ = false;            // phase of the skill's clip being followed (-1: none)
    double tClipPhase_ = 0, clipDur_ = 1, tNextClip_ = 0;
    void clipEnter(const char* kind, double duration);
    // Kinematic contact (clip with root, clipKin > 0): the clip drives the
    // whole body through the feet contact; at its end the takeoff state is set
    // from the speed/timing rule and the somersault speed from flight rollouts.
    bool kin_ = false, kinAir_ = false, kinDry_ = false;
    bool clipAirPlaying_ = false;   // the clip's air phase is on the motor: flight code leaves it alone
    bool guideEndOk_ = false;
    Vec3 guideEndV_, guideEndL_;   // takeoff state the guided contact aims at
    double kinT0_ = 0, kinTc_ = 0;   // the clip's contact: its start and length
    double kinTs_ = 0;               // since when he is on it (later than kinT0_ after a late choice)
    double kinTr_ = 0;               // how long the body takes from there onto the clip's path
    double kinTrZ_ = 1;              // ... and its height, when he lands to stand
    double kinLate_ = 0;             // how long he stays on the floor from here, where that is not as long as in the clip (0: it is)
    double kinLate0_ = 0;            // where in the clip he begins (picked just after the touchdown)
    double offSpin_ = 0, offIn_ = 0; // twisting off the floor: how fast as the feet leave it (rad/s), and in what time he gets there (s)
    void setOff();
    double offTurn(double t) const;
    bool downLate_ = false;          // the next element was picked too late to come down for it (setElement)
    double kinSlow_ = 1;             // the clip's speed there against its own (back to 1 by the takeoff)
    double kinFade_ = 0.06, kinFootFade_ = 0.04;   // how long the joints and the feet take onto the clip
    double landStep_ = 0;            // landing on the mat: the step he takes to save it (m, + = backward along the track)
    double landSave_ = 0;            // ... how badly it needs that (0 to 1)
    double landWide_ = 0;            // ... how far it goes out to the side (m along y)
    int landFoot_ = 0;               // ... and with which foot (0 left, 1 right)
    bool landHands_ = false;         // ... so short that he goes down onto his hands and gets up from there
    Vec3 landPalm_[2], landArm_[2][3];   // ... where he puts them, and his arms (shoulder, elbow, wrist) as they push off there
    struct Saving {
        double foot[2] = {0, 0};     // how much of the step each foot has made (0 to 1)
        double body = 0;             // ... and he himself
        double arms = 0;             // how far his arms are out to balance him (0 to 1)
    };
    Saving saving(double t) const;
    void balance(double t, Pose& pose) const;
    void onHands(double t, const Vec3& p0, const Quat& q, Pose& pose);
    void showLanding(double t, Pose& pose) const;
    double landDeep_ = 0;            // ... how much deeper than in the clip he goes (m), from the speed he comes down with
    double landSoft_ = 0;            // ... and how much less on a setup's soft mat (m)
    double landSlow_ = 1;            // ... and how much longer he takes to stand up
    double firm_ = 0, firmFrom_[2] = {0, 0};   // from high up onto a track of a setup: how nearly straight he keeps his legs (0 to 1), and the knee and elbow he comes down with (rad)
    double firmV_ = 0;               // ... and the speed he came down with (m/s)
    void firmLegs(Pose& pose) const;
    Vec3 landFront_{-1, 0, 0};       // ... the way he faces
    // Out of a whip or a handspring he doesn't stop dead on the mat: that
    // landing's clip is a block, a straight jump and the landing of the jump.
    // Times from the touchdown (s) and speeds as he leaves the floor.
    struct Rebound {
        bool on = false;
        double off0 = 0, down0 = 0;  // off the floor and down on it again in the clip
        double off = 0, down = 0;    // ... and here: he jumps as high and far as his speed takes him
        Vec3 v0, v;
        double far = 0;              // how much further than in the clip he flies (m)
    } rebound_;
    static Rebound reboundIn(const Body& body, const ClipPhase& ph);   // is there such a jump in it, and where
    double landOff(const ClipPhase& first, double* over = nullptr) const;   // how far (rad) from that landing's first pose he comes down
    Vec3 reboundWay(double t) const;   // where he is on it against the clip
    double kinTau(double t) const;   // where in the contact's clip he is at time t (0 .. 1, beyond when it is over)
    bool falling_ = false;           // he came down too far short to stand it: the fall on feet, hands and knees
    bool fallOver_ = false;          // ... or turned too far: he sits down and rolls back
    double fallLift_ = 1e9;          // ... with his feet off the floor since then (s after the touchdown)
    bool handsFirst_ = false;        // (so far short that his hands touched down before the feet)
    double tFall_ = -1;   // when the fall began (limp after a crash)
    std::shared_ptr<Clip> kinClip_;  // the clip it plays
    Vec3 kinA_, kinB_, kinDp0_, kinF_, kinTm_, kinVt_;
    Quat kinD_;                      // direction of the pelvis at the start, against the clip's
    Vec3 kinDw_;                     // and its turning speed against the clip's
    Vec3 kinEnd_;                    // what of it he still has at the takeoff (axis * angle)
    bool kinEven_ = false;           // the COM's way over the feet: place and speed along the track at its start and end
    double kinX0_ = 0, kinXv0_ = 0, kinX1_ = 0, kinXv1_ = 0;
    // foot IK in kinematic contact: the ball of each foot stays where it was
    // put down (x, y), its height and the foot's direction are the clip's;
    // legs solved for it each step. In a handspring's hand contact the same
    // goes for the palms and the arms.
    struct KinFoot {
        Vec3 ball;                 // ball of the foot (palm) at touchdown (world)
        double dz = 0;             // its height there against the clip's
        Vec3 turn;                 // the foot's (hand's) direction there against the clip's (axis * angle)
        double corr[7] = {};       // last correction: hip (3), knee, ankle; shoulder (3), elbow, forearm, wrist (2)
    };
    bool kinHands_ = false;        // the kinematic contact is the hand contact of a handspring
    double kinAirEnd_ = -1;        // when the scheduled air phase ends (s)
    // the planned flight: since when, how long, from where in the clip's air phase
    double flyT0_ = 0, flyT_ = 1, flyS0_ = 0;
    double flyShort_ = 0;          // turn (rad) that a badly timed takeoff misses
    double flySlow_ = 1;           // a handspring's flight: how much longer than the clip's
    double flyMiss_ = 0;           // ... the part of it that goes by how hard the element is
    bool flyToClip_ = false;       // it ends in the first pose of the next element's clip
    bool flyTwist_ = false;        // the clip brings the twist with it (the autopilot starts none)
    Simulator::FlightPlan flyPlan_;   // how he turns in it; empty once an input changes the flight
    bool landTarget(LandTarget& g) const;
    double landAhead_ = 0;         // how much further round than in the next element's clip he comes down (rad)
    double aheadFor(int n, double v0) const;
    double beginsAt(int n) const;
    double leaveSpeed(int n, double v0) const;
    struct Reached { double ahead, far; };   // a try: landAhead_ and how much further round than that he came (rad)
    void planFlight(bool takeoff, double lack = 0, int pass = 0, const Reached* last = nullptr);
    void flyPoses(MotorProgram& m, double t, double T, int n, const std::function<Pose(double)>& at, const LandTarget* goal, bool takeoff) const;
    std::shared_ptr<Clip> fallClip() const;
    bool canFall() const;
    void armsOffFloor(const Vec3& p0, const Quat& q, Pose& pose, double dt) const;
    void startContact(double since);
    bool flyingFree() const;       // in the air, every joint on the program, nothing pulling at him
    std::array<KinFoot, 2> kinFoot_;
    // where a leg hung from a pelvis at (p, R) puts its foot: ankle, foot rotation
    void legFk(int side, const Vec3& p, const Mat3& R, const Pose& pose, Vec3& ankle, Mat3& foot) const;
    Vec3 ballLocal(int side) const;
    Pose kinPrevPose_;
    bool kinPrevOk_ = false;
    void kinFootIK(double t, const Vec3& p0, const Quat& q, Pose& pose);
    // where an arm of a body with the pelvis at (p, R) puts its hand: wrist, hand rotation
    void armFk(int side, const Vec3& p, const Mat3& R, const Pose& pose, Vec3& wrist, Mat3& hand) const;
    Vec3 palmLocal(int side) const;
    void kinHandIK(double t, const Vec3& p0, const Quat& q, Pose& pose);
    bool clipDrivesHands() const;   // the current element (a handspring) plays its hand contact from its clip
    Pose kinPose0_, kinRate0_;   // joints at touchdown against the clip's start: angles and rates
    void kinStart(double since = 0);
    void kinEvenPath();
    void kinStep(double dt);
    void kinFinish();
    bool kinRoot(double t, Vec3& p, Quat& q, bool corr = true) const;
    bool clipDrivesFeet(int idx) const;   // element idx plays its feet contact from a clip
    Vec3 kinClipCom(double tau, const Vec3& p, const Quat& q, Vec3* feet = nullptr) const;
    void clipFollow(double t);
    double tLanding_ = -1;
    double tNextBalance_ = 0, tNextFlat_ = 0, tNextSpot_ = 0;
    double spotPrev_ = 0;
    bool spotHave_ = false;
    bool absorbed_ = false;
    double absorbT_ = 0;
    bool standing_ = false;
    void installLandingAssist();   // planned absorption time (0: old yielding-leg landing)
    double holdKnee_ = 0, holdHip_ = 0, holdAnkle_ = 0, holdArms_ = 0;
    bool yawTorqueOn_ = false;
    bool snapPending_ = false;
    double yawTarget_ = 0;
    double yawStart_ = 0;
};

}  // namespace tumble
