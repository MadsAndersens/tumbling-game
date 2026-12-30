// Game layer on top of the physics engine (../code). Owns the simulator, maps
// player keys to engine inputs at their exact times, records a timeline of
// segment frames for drawing (and instant replay), and names each element
// after it lands.
//
// The engine is changed by other work; everything that depends on engine
// features not yet available is marked INTERIM below.
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "tumble/motion.hpp"
#include "tumble/ragdoll.hpp"
#include "tumble/setup.hpp"
#include "tumble/skills.hpp"

// One recorded moment: enough to skin the figure and deform the floor.
struct Sample {
    double t = 0;
    std::array<tumble::Mat3, tumble::kNumSeg> R;
    std::array<tumble::Vec3, tumble::kNumSeg> o;
    tumble::Vec3 com, vcom;
    std::vector<tumble::Vec3> cp;      // contact point positions (world); z < 0 = surface pressed in
    std::vector<float> cpForce;        // vertical force at each contact point (N)
    bool onMat = false;
    float sMat = 0;                    // landing-mat surface depression from the engine (m)
    int skill = 0;
    float form = 1;                    // how clean his lines are, 0 a beginner .. 1 (tumble::Athlete::style; drawn by style.cpp)
    float fist = 0;                    // hands closed as in running (0 relaxed or flat, 1 running)
    float twist = -1;                  // player twist: turns about the long axis since takeoff (-1 = not twisting)
    float twistTarget = 0;             // turns the twist will end on (0 while still open-ended)
    bool twistHeld = false;            // Shift held (arms wrapped)
    float airSom = -1;                 // fly controls: somersaults so far in a salto decided in the air (-1 = none)
    float airToBest = 0;               // seconds to the best kick-out
    int airLands = -1;                 // SkillId it lands as if let go now (-2 = he would fall)
    int airCame = 0;                   // ... and how: -1 short, 0 clean, +1 over
    std::string airName;               // its name (engine saltoName), when the engine gives one
    // On a freestyle setup (all heights above are those in the hall already, 0 = the track):
    int piece = -1;                    // the piece his feet or hands press, -1 = none
    float press = 0;                   // how far they push it in (m) ...
    float pressX = 0;                  // ... and where (x in the hall)
};

struct Timeline {
    std::vector<Sample> s;
    std::vector<std::pair<double, std::string>> flashes;   // grade shown at a press (time, text), for replays
    double t0() const { return s.empty() ? 0 : s.front().t; }
    double t1() const { return s.empty() ? 0 : s.back().t; }
    // Interpolated sample at time t (clamped).
    Sample at(double t) const;
};

enum class Key { Space, Up, Down, Left, Right, Shift, Handspring };   // Handspring: its own key (minus), press only

struct KeyEvent { Key key; bool down; double t; int arg = -1; };   // t in simulation seconds; Space: arg = chosen SkillId

struct ElementResult {
    std::string name;          // classified element, e.g. "Back tuck", "Double full"
    std::string technique;     // takeoff technique the engine used
    double somersault = 0, twist = 0, peakCom = 0, flight = 0, vz = 0;
    double tTakeoff = 0;       // sim time the element left the floor
    double vx = 0;             // horizontal speed at takeoff (m/s)
    double distance = 0;       // COM travel in the flight (m)
    bool landedOnFeet = true;
    // Free play: how Space was timed for this element (seconds before the
    // touchdown of the element before it; < 0 = not the player) and its grade.
    double lead = -1;
    std::string timing;        // "Perfect", "Good", "Early", or empty
    // For the judges (score.*): how the salto was flown and how it came down
    int kind = 3;              // 0 round-off, 1 back handspring, 2 whip, 3 salto
    tumble::Shape shape = tumble::Shape::Open;   // Open and Tight = straight
    int came = 0;              // -1 short, 0 clean, +1 over-rotated
    double kickOut = 0;        // s he let go too late (+) or too early (-); 0 if nothing was held
    double style = 1;          // how clean his form is, 0 a beginner .. 1 world class (tumble::Athlete)
};

struct PassOutcome {
    std::vector<ElementResult> elements;
    bool finished = false, crashed = false, stuck = false;
    double step = 0;           // the last landing: how far he had to step to save it (m); 0 = he stood it, or not known (old replays)
    bool hands = false;        // ... or that he went down onto his hands and got up again
    std::string reason;
    std::string note;          // free play: short pass, landed off the mat
    int skills = 8;            // how many a pass has: 8 (FIG), 5 on the air track (Mads 2026-12-24)
    int timingScore = 0;       // free play: 2 per Perfect, 1 per Good
};
// Space timing in free play ("punch on each contact"): the engine needs the
// next element before the current one leaves the floor, so Space for
// element i+1 is a beat on element i's contact. Grades: Perfect from 0.10 s
// before element i's touchdown until its takeoff, Good up to 0.35 s before
// the touchdown, Early before that, Late after the takeoff (refused or
// risky). The predicted grade goes to the engine as override "punch".
const char* timingGrade(double press, double touchdown, double takeoff);

// A full autopilot pass simulated ahead of time: what a demo plays back, and
// the technique the live run replays up to the player's element.
struct PassResult {
    Timeline timeline;                    // run-up (t < 0) + simulated pass
    PassOutcome outcome;
    std::vector<tumble::Params> params;   // technique after the engine's adaptation
    double trackEnd = 0.4;                // takeoffEdge(timeline)
};
PassResult simulatePass(const std::vector<tumble::SkillId>& pass, bool adaptive,
                        const std::atomic<bool>* stop = nullptr, std::atomic<double>* progress = nullptr);
std::string passLabel(const std::vector<tumble::SkillId>& pass);

struct KeyLog;

// Plans the live passes in the background while the game runs (INTERIM).
// The engine needs its adaptive look-ahead at the round-off and handspring
// contacts for the double back and double full to land, and that costs
// ~10-15 s of CPU per pass. The adapted technique (Params) of each pass is
// computed once here; a live run then replays it with adaptive off, which is
// deterministic and real-time. Drop this when the engine's non-adaptive
// transitions land.
class PassPlanner {
public:
    explicit PassPlanner(std::vector<std::vector<tumble::SkillId>> passes);
    ~PassPlanner();
    // nullptr until planned
    std::shared_ptr<const PassResult> get(const std::vector<tumble::SkillId>& pass) const;
    int planned() const { return done_; }
    int total() const { return int(passes_.size()); }

private:
    std::vector<std::vector<tumble::SkillId>> passes_;
    std::vector<std::shared_ptr<const PassResult>> results_;
    mutable std::mutex mu_;
    std::atomic<bool> stop_{false};
    std::atomic<int> done_{0};
    std::thread th_;
};

// A pass simulated live with player input. INTERIM until the engine can
// choose the next element at runtime: the whole pass is fixed when Space is
// pressed (round-off, back handspring, then the salto picked by the held
// keys), and the player's flight keys act on the last element.
class LiveRun {
public:
    // assist = Coach level: the player picks the salto and its shapes, the
    // autopilot times the opening (spotting) and the landing. Elite: the
    // player times the opening. plan: technique computed by the PassPlanner
    // (nullptr: the engine's tuned non-adaptive technique).
    // locateTakeoff: pre-run the pass to find where the mat goes (fixed passes).
    LiveRun(std::vector<tumble::SkillId> pass, bool assist = true, std::shared_ptr<const PassResult> plan = nullptr, bool locateTakeoff = true, const tumble::Athlete& who = {}, bool airTrack = false);
    // FREE PLAY (controls doc, Mads 2026-12-20): only the round-off and the
    // element after it are known at the start; Space with held keys during
    // each element picks the one that starts at the next touchdown, no Space =
    // that touchdown is the landing. At most kMaxElements. Needs the engine's
    // PassController::chooseNext (see freePlayAvailable()).
    static constexpr int kMaxElements = 24;   // safety cap: the end mat ends the pass
    // Free play: a pass is eight skills, round-off included (FIG; Mads 2026-12-23:
    // "the nine skills thing is the most annoying thing"). After the eighth he
    // stands, on the mat or, if the pass came out short, where he lands.
    static constexpr int kFreeSkills = 8;
    // On the air track of the gym, where a career begins, five (Mads 2026-12-24).
    static constexpr int kAirSkills = 5;
    int skills() const { return air5_ ? kAirSkills : kFreeSkills; }
    bool airTrack() const { return air5_; }
    // The run-up goes on until Space is pressed again: the round-off starts at
    // the next left toe-off after it (keys held then can still change the
    // element after the round-off). Without a press it starts by itself after
    // two extra steps.
    // passNo: which whips he gets, -1 = others than the pass before.
    static std::unique_ptr<LiveRun> freePlay(tumble::SkillId second, bool assist, const tumble::Athlete& who = {}, bool airTrack = false, int passNo = -1);
    // The keys so far (see KeyLog); only for a free-play pass on track or air track.
    const KeyLog& keyLog() const { return *log_; }
    // A pass over a freestyle setup (tumble/setup.hpp). Over a mini-tramp or a double mini
    // that comes right after the run-up (or after a few metres of track) he jumps off it into
    // a front salto: Space as his feet touch the bed, the shapes and Shift as in any salto, a
    // tap on Shift is a half twist. With a half he goes on backwards from it, without one into
    // a round-off. Any other setup begins with a round-off on its first track.
    static std::unique_ptr<LiveRun> freestyle(const tumble::Setup& setup, bool assist, const tumble::Athlete& who = {});
    const tumble::Setup* setup() const { return setup_ ? setup_.get() : nullptr; }
    double setupX0() const { return setupX0_; }   // where the setup's front edge is in the hall
    bool frontFirst() const { return !pass_.empty() && pass_[0] == tumble::SkillId::FrontSalto; }
    // Test driver: choose these elements one by one, each at the touchdown
    // before it (a Perfect press), after the element given to freePlay().
    void setAutoSequence(std::vector<tumble::SkillId> seq) { autoSeq_ = std::move(seq); autoSeqAt_ = 0; }
    // Round-off without waiting for Space (scripted captures).
    void goAtOnce() { go_ = true; }
    bool roundOffAsked() const { return go_; }
    bool isFreePlay() const { return free_; }
    // Elements so far (done, current, and the one chosen for the next touchdown).
    const std::vector<tumble::SkillId>& elements() const { return pass_; }
    int currentElement() const { return pc_.currentSkill(); }
    bool assisted() const { return assist_; }
    // Advance to simulation time tEnd, applying events at their times. Times
    // before 0 are the (recorded) run-up. If the run gets two extra steps, times
    // before 0 move back by what they take: go by time() afterwards.
    void advance(double tEnd, std::vector<KeyEvent>& events, double maxCpuSeconds);
    double time() const { return clock_ < 0 ? clock_ : now(); }
    double startTime() const { return tl_.t0(); }
    const Timeline& timeline() const { return tl_; }
    static bool flyControls();
    // Difficulty (Mads 2026-12-23): 0 Easy, 1 Medium, 2 Hard.
    // Hard = the timing as it was before levels (Elite). Sets the Space grade
    // windows, the punch a miss still gets, the kick-out tolerances passed to
    // the engine per salto (Params "level" too, for the engine's own help),
    // and with the front end the cue and twist rounding. TUMBLE_LEVEL=0/1/2.
    static double& whipHeight();   // how high his whips go, 0.85 to 1.5, 1 = as usual (his own style)
    static int& level();
    struct LevelTuning { double perfectLead, goodLead, perfectInContact, goodInContact, punchGood, punchMiss, outEarly, outLate, outShort, outOver, openClean, outAngle; };
    static LevelTuning tuning(int level);
    static bool flyTwist();   // engine 08431f5: Shift raw, names and twists from the engine    // engine has Salto/hold (and not switched off)
    struct AirView { bool valid = false; double som = 0, toBest = 0; std::string landsAs; int lands = -1, came = 0; bool falls = false, out = false, twisting = false; double twist = 0, twistTo = 0, twistMost = 0; };
    AirView air() const;
    bool passOver() const { return pc_.finished() || pc_.falling(); }   // landed or fell (a fall may still be playing out)
    bool fell() const { return pc_.crashed() || pc_.falling(); }      // ... and it was a fall
    bool done() const { return pc_.finished() && (crash_ ? crash_->done() : !pc_.settling()); }   // a fall plays out first
    PassOutcome outcome() const;
    std::string phaseLabel() const;
    bool tucked() const { return tuckHeld_; }
    bool twisting() const { return twistHeld_; }
    double somersault() const { return pc_.somersaultAngle(); }
    // Free-play feedback
    double speed() const { return pc_.speedCarried(); }     // horizontal speed he carries (m/s; a whip flies slower along than that)
    double timeToTouchdown() const { return predictedLead(); }   // s until his feet come down; 1 while he is on them
    // Speed change at the last takeoff: horizontal takeoff speed minus the one
    // before it (whips build speed, big skills spend it). at = takeoff time, -1 none.
    double speedChange(double* at) const;
    bool landsOnMat() const;      // airborne and the next touchdown is on the end mat
    bool landsOnBed() const;      // ... or on a trampoline of the setup that he can take off from
    bool inContactNow() const { return pc_.onFeet(); }   // on his feet (not the hands of a handspring)
    // the last Space press: predicted grade and when (sim time)
    const std::string& lastGrade() const { return lastGrade_; }
    double lastGradeAt() const { return lastGradeAt_; }
    double twistDone() const;     // turns twisted since the current salto's takeoff
    tumble::SkillId takeoff() const { return pass_.back(); }
    const std::vector<tumble::SkillId>& pass() const { return pass_; }
    double trackEnd() const { return trackEnd_ + handX_; }   // the mat moves along when the run takes extra steps
    static int setupTramp(const tumble::Setup& s);           // the piece he jumps off out of the run, -1 = none
    double extraRun() const { return handX_; }               // how much further down the hall those steps take him (m)
    bool planned() const { return planned_; }

private:
    std::shared_ptr<const tumble::Setup> setup_;
    double setupX0_ = 0;
    bool bedPressed_ = false;
    void pressBed(double beat);             // Space for the takeoff from the trampoline
    void releaseTwist();
    void autoFillAfter(int cur);   // weak whip after a whip / handspring / round-off with nothing chosen
    std::shared_ptr<KeyLog> log_;
    void apply(const KeyEvent& e);
    double addRunSteps();        // two more steps before the round-off; returns the time they take
    void record();
    double now() const { return crash_ ? crashAt_ + crash_->time() : sim_.time(); }
    void crash(const tumble::Kinematics& before, double rising);   // from here on the ragdoll has his body
    int pressed(Sample& s) const;
    bool chooseNext(tumble::SkillId next);   // free play; false if not accepted
    double predictedLead() const;            // seconds until his feet come down (1 while he is on them)
    bool playerElement(int i) const;         // flight keys act on element i
    bool inFlight() const;       // in the flight of a player's element
    bool tookOff() const;        // the current element has left the floor
    tumble::Body body_;
    tumble::Simulator sim_;
    std::vector<tumble::SkillId> pass_;
    int last_ = 0;               // index of the player's element
    tumble::PassController pc_;
    // A fall: the engine still plays its own to the end, for the report, but what is
    // recorded and shown is the ragdoll (TUMBLE_NO_RAGDOLL=1: the engine's fall as before).
    std::unique_ptr<tumble::Ragdoll> crash_;
    double crashAt_ = 0, crashX_ = 0;
    Timeline tl_;
    double nextRecord_ = 0;
    double clock_ = 0;           // display clock during the run-up (< 0)
    bool go_ = true;             // the round-off has been asked for (free play: by Space in the run)
    bool extraSteps_ = false;
    double handX_ = 0;           // where the engine's x = 0 (the first hand) is in the hall
    bool tuckHeld_ = false, pikeHeld_ = false, twistHeld_ = false, opened_ = false, everTucked_ = false, everTwisted_ = false, twistReleased_ = false, deferRelease_ = false;
    double psiTo_ = 0;           // twist angle at the current salto's takeoff
    double releaseTarget_ = 0;   // target once released
    double leftDownAt_ = -1, downDownAt_ = -1;
    bool wasTookOff_ = false;
    int curSeen_ = 0;
    std::vector<char> tuckedEl_, pikedEl_;   // per element: the player tucked / piked it
    double trackEnd_ = 0.4;
    bool assist_ = true;
    bool planned_ = false;
    bool free_ = false;
    bool air5_ = false;          // on the air track
    int passNo_ = 0;       // how many free passes there were before this one: no two of them get the same whips
    std::vector<double> pressT_;   // per element: sim time Space chose it (-1 = not the player)
    std::vector<double> touchT_;   // per element: touchdown that started it
    std::vector<tumble::SkillId> autoSeq_;
    size_t autoSeqAt_ = 0;
    int autoSeqFor_ = -1;
    std::vector<char> autoFill_;   // per element: set by the game (no press in time), a press may replace it
    std::vector<std::string> pressGrade_;   // per element: timing grade at the press (sent as the punch)
    void flash(const std::string& g);
    static bool holdTwist();
    // Mads's fly controls (engine Salto + hold(Shape)): Space takes off, the
    // shape held in the air decides the salto
    bool flyLeft_ = false, flyDown_ = false, flyUp_ = false;
    int flyShape_ = -1;
    void flyShapeChanged();
    tumble::SkillId carry_ = tumble::SkillId::Landing;   // a skill pressed too late, taken at the next landing
    bool carrying_ = false, carried_ = false;
    std::string lastGrade_;
    double lastGradeAt_ = -1;
};

// Everything a free-play pass was made of: the player's keys and when the pass took
// them. The same keys at the same times give the same pass, so this is enough to play
// and judge it again (replayKeys). A few hundred bytes as text.
struct KeyLog {
    struct Press { Key key; bool down; int arg; double t; };   // t: s since the pass began, extra running steps included
    tumble::SkillId second = tumble::SkillId::Whip;   // what the round-off goes into
    bool assist = true, airTrack = false;
    int level = 1;               // LiveRun::level()
    double whipHeight = 1;       // LiveRun::whipHeight()
    int pass = 0;                // which whips he gets (LiveRun::passNo_)
    std::vector<Press> presses;
};
std::string keyLogText(const KeyLog& k);
bool readKeyLog(const std::string& text, KeyLog& k);   // false: not a key log, or values the game never writes
// Plays such a pass from its keys, with a world-class tumbler. Not while another pass
// is going on: level and whip height are the whole game's.
std::unique_ptr<LiveRun> replayKeys(const KeyLog& k);

// True when this build's engine can choose the next element at runtime.
bool freePlayAvailable();
// The element picked by the keys held at Space in free play: Up = back
// handspring, Down = whip, otherwise the salto from chooseTakeoff.
tumble::SkillId chooseElement(bool up, bool down, bool left, bool shift, int saltos);
// Fly controls: Space + Down = handspring (its own key too: Key::Handspring), else a salto whose
// shape and count are decided in the air (falls back to chooseElement)
tumble::SkillId chooseFly(bool up, bool down, bool left, bool shift, int saltos);
std::string displayName(tumble::SkillId id);   // "Double layout", "Miller", ...
// Free play: distance from the round-off's first hand to the landing mat, by
// level (Easy, Medium, Hard). The track is 26 m; the easier levels fly higher
// and farther, so there the round-off starts nearer to its beginning. Any mix of
// whips and saltos then makes 8 onto the mat (96 passes a level with human
// errors: 92 of 94, 81 of 84, 53 of 54; with 24.0 for all 50, 73, 49).
constexpr double kFreeTrackFromHands[3] = {25.7, 24.9, 24.0};
// Somebody slower needs the mat nearer: the engine plays his pass to find out (kept, so that is done once).
double freeTrackFromHands(const tumble::Athlete& who = {}, bool airTrack = false);   // of the level that is set
double freePlayTrackEnd(const tumble::Athlete& who = {}, bool airTrack = false);
double freePlayHandsX();   // where his hands go down in the round-off (x, m)

// Background computation of a full autopilot pass (demo and validation).
class DemoRun {
public:
    // cached: the planner's result for this pass, if it has one (instant)
    explicit DemoRun(std::vector<tumble::SkillId> pass, bool adaptive = true, std::shared_ptr<const PassResult> cached = nullptr);
    ~DemoRun();
    bool ready() const { return ready_; }
    double progress() const { return progress_; }   // simulated seconds so far
    const Timeline& timeline() const { return tl_; }   // valid once ready()
    PassOutcome outcome() const { return out_; }
    std::string label;

private:
    std::thread th_;
    std::atomic<bool> ready_{false};
    std::atomic<double> progress_{0};
    std::atomic<bool> stop_{false};
    Timeline tl_;
    PassOutcome out_;
};

// Keys held when Space is pressed choose the takeoff (controls doc).
tumble::SkillId chooseTakeoff(bool up, bool down, bool left, bool shift, int saltos);   // saltos: 1, 2 or 3
// The live pass for the keys held at Space: round-off, back handspring, then
// the salto from chooseTakeoff (Up / Down are not used until the engine can
// link handsprings and whips).
std::vector<tumble::SkillId> livePass(bool left, bool shift, int saltos);
// First sample of a pass (standing at the start of the run-up).
Sample passStartSample(const std::vector<tumble::SkillId>& pass);
// The five live passes, in planning order.
std::vector<std::vector<tumble::SkillId>> livePasses();
// Judge the end of the timeline: a body lying down or sitting is a fall even
// if the engine reports a landing.
void judgeFinalPosture(const Timeline& tl, PassOutcome& o);
std::string classify(const tumble::SkillReport& r, bool tucked, bool piked);
Sample sampleFrom(const tumble::Simulator& sim, int skill);
// ... with his body as k has it: PassController::shown() for one that is drawn
Sample sampleFrom(const tumble::Simulator& sim, int skill, const tumble::Kinematics& k);
// Samples of a reference clip from t0 to t1 (240 Hz, both ends included).
std::vector<Sample> motionSamples(const tumble::Body& body, const tumble::RefMotion& clip, double t0, double t1, int skill = 0);
// Small life on a standing body (visual only, no physics): breathing in the
// chest and shoulders, a slow weight shift in the head, and after a pass the
// arms come down to his sides and he stands straight. tSince: seconds since the pose was reached;
// effort 0 = rested, 1 = just finished a pass (deeper, faster breaths).
// Feet are never moved. A body that isn't upright is left as it is.
Sample secondaryMotion(const Sample& s, double tSince, double effort, bool lowerArms);
// Standing pose sample (idle).
Sample standingSample(double x);
// x of the heel edge during the takeoff contact before the final flight: the
// end of the track (the landing mat starts just behind it).
double takeoffEdge(const Timeline& tl);
