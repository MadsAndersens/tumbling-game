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
    int skill = 0;
};

struct Timeline {
    std::vector<Sample> s;
    double t0() const { return s.empty() ? 0 : s.front().t; }
    double t1() const { return s.empty() ? 0 : s.back().t; }
    // Interpolated sample at time t (clamped).
    Sample at(double t) const;
};

enum class Key { Space, Up, Down, Left, Right, Shift };

struct KeyEvent { Key key; bool down; double t; };   // t in simulation seconds

struct ElementResult {
    std::string name;          // classified element, e.g. "Back tuck", "Double full"
    std::string technique;     // takeoff technique the engine used
    double somersault = 0, twist = 0, peakCom = 0, flight = 0, vz = 0;
    bool landedOnFeet = true;
};

struct PassOutcome {
    std::vector<ElementResult> elements;
    bool finished = false, crashed = false, stuck = false;
    std::string reason;
};

// A pass (or single skill) simulated live with player input.
class LiveRun {
public:
    // INTERIM single-element trainer: the takeoff technique comes from the keys
    // held at Space (see chooseTakeoff). Starts from the skill's tuned entry
    // state (the engine's standalone reset).
    // assist = Coach level: the player picks takeoff and shapes, the autopilot
    // times the opening (spotting) and the landing. Elite: the player times everything.
    LiveRun(tumble::SkillId takeoff, bool assist = true);
    bool assisted() const { return assist_; }
    // Advance to simulation time tEnd, applying events at their times.
    void advance(double tEnd, std::vector<KeyEvent>& events, double maxCpuSeconds);
    double time() const { return sim_.time(); }
    const Timeline& timeline() const { return tl_; }
    bool done() const { return pc_.finished(); }
    PassOutcome outcome() const;
    std::string phaseLabel() const;
    bool tucked() const { return tuckHeld_; }
    bool twisting() const { return twistHeld_; }
    double somersault() const { return pc_.somersaultAngle(); }
    tumble::SkillId takeoff() const { return takeoff_; }
    double trackEnd() const { return trackEnd_; }

private:
    void apply(const KeyEvent& e);
    void record();
    bool inFlight() const;
    tumble::Body body_;
    tumble::Simulator sim_;
    tumble::PassController pc_;
    tumble::SkillId takeoff_;
    Timeline tl_;
    double nextRecord_ = 0;
    bool tuckHeld_ = false, pikeHeld_ = false, twistHeld_ = false, opened_ = false, everTucked_ = false, everTwisted_ = false;
    double leftDownAt_ = -1, downDownAt_ = -1;
    bool tookOff_ = false;
    double trackEnd_ = 0.4;
    bool assist_ = true;
};

// Background computation of a full autopilot pass (demo and validation).
class DemoRun {
public:
    explicit DemoRun(std::vector<tumble::SkillId> pass, bool adaptive = true);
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
    Timeline tl_;
    PassOutcome out_;
};

// Keys held when Space is pressed choose the takeoff (controls doc).
tumble::SkillId chooseTakeoff(bool up, bool down, bool left, bool shift, bool ctrl);
// Judge the end of the timeline: a body lying down or sitting is a fall even
// if the engine reports a landing.
void judgeFinalPosture(const Timeline& tl, PassOutcome& o);
std::string classify(const tumble::SkillReport& r, bool tucked, bool piked);
Sample sampleFrom(const tumble::Simulator& sim, int skill);
// Standing pose sample (idle).
Sample standingSample(double x);
// x of the heel edge during the takeoff contact before the final flight: the
// end of the track (the landing mat starts just behind it).
double takeoffEdge(const Timeline& tl);
