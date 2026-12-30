// The game around the pass: title screen, lessons, competitions, best passes,
// settings, pause, the result with the judges' marks, and replays. The pass
// itself (LiveRun, its keys and its screen) belongs to main.cpp and game.*;
// this class starts it through Host and is told when it is over.
#pragma once
#include <algorithm>
#include <functional>
#include <future>
#include <map>
#include <string>
#include <vector>
#include "bench.hpp"
#include "board.hpp"
#include "compete.hpp"
#include "controls.hpp"
#include "hud.hpp"
#include "lessons.hpp"
#include "replay.hpp"
#include "save.hpp"
#include "score.hpp"
#include "tumbler.hpp"
#include "update.hpp"

class Frontend {
public:
    struct Host {
        std::function<void()> stand;                     // stand at the start of the run-up
        std::function<void()> run;                       // start the run
        std::function<void()> quit, fullscreen;
        std::function<void(double, double, bool)> track; // end of the track (x), extra run-up (m), air track
        std::function<void(double)> speed;               // of the live pass
        std::function<void(bool)> muted, elite, keyHelp;
        std::function<void(int)> level;                  // difficulty 0 Easy, 1 Medium, 2 Hard
        std::function<void(int, double)> camera;         // the camera and zoom used last
        std::function<void()> nextCamera;
        std::function<std::string()> cameraName;
        std::function<void(const Tumbler&)> tumbler;     // his looks and style (creator.cpp)
        std::function<void(const tumble::Setup&, double)> lay;   // this setup in the hall, front edge at x
        std::function<double()> setupStart;              // where the front edge of the setup on show is (x)
        std::function<bool()> running;                   // a pass is going on
    };
    void init(Host h);

    void lookForUpdates() { if (data_.updates) up_.look(); }

    // Each frame, in this order.
    void update(double dt, const LiveRun* live);
    bool showing() const { return show_.running() || previewing(); }     // the picture is a replay: use step() and camera()
    bool showsFall() const { return show_.fell(); }                       // ... of a fall
    Sample step(double dt) { return previewing() ? stepTumbler(dt) : show_.step(dt); }
    Camera camera(const Sample& s, double dt) { return previewing() ? cameraTumbler(s) : show_.camera(s, dt); }
    // Freestyle: the equipment that stands there instead of track and mat (nullptr: those),
    // and the piece the player is changing (-1: none).
    const tumble::Setup* setup() const;
    bool onSetup() const { return screen_ == Screen::None && mode_ == Mode::Freestyle; }   // about to tumble on it, or doing so
    int markedPiece() const;
    // In the builder: the piece in his hand while it is away from the row (else nullptr), and how far each piece,
    // that one last, is drawn from where it belongs (this one: from the front of the setup).
    bool building() const { return screen_ == Screen::Builder; }
    const tumble::Piece* loosePiece() const { return building() && bench_.carrying() && !bench_.inRow() ? &bench_.carried() : nullptr; }
    const std::vector<gfx::V3>& pieceShifts() const { return shifts_; }
    int venue() const;                                   // where he is now (venue.hpp)
    bool frozen() const { return screen_ == Screen::Pause; }
    bool gameHud() const { return screen_ == Screen::None && host_.running(); }   // the screen of the pass is wanted
    double pace(const LiveRun* live) const;              // lessons run slowly from the round-off on
    bool quiet() const { return screen_ != Screen::None && screen_ != Screen::Replay && screen_ != Screen::Result; }
    Camera framed(Camera c, const Sample& shown);                       // moves the picture so that he stands clear of the text
    void draw(Hud& h, const LiveRun* live, const Sample& shown);

    // GLFW key; true if it was for a menu and must not reach the pass.
    bool key(int key, bool down);
    void mouseMove(float x, float y);                    // framebuffer pixels
    void mouseClick();
    void mouseRelease();
    void mouseTurn(bool down);                           // the right button
    bool scroll(double by);                              // true if it was for a screen of its own
    enum class Pointer { Arrow, Hand, Sideways, UpDown };
    Pointer pointer() const;                             // what the mouse pointer should look like
    void text(unsigned int letter);                      // typed (Unicode): the name of a career

    void passOver(Recording r, bool counts);             // counts: played by hand (not a demo)
    // For a scripted player: the cue of the lesson going on, and how it ended.
    void startLesson(int i) { lesson_ = i; startAgainAs(Mode::Lesson); }
    Cue cue(const LiveRun& live, const Sample& shown) const { return lessonCue(lessons()[lesson_], live, shown, held_, 0.21 * pace(&live)); }   // 0.21 s = a normal reaction
    // Lessons explain the kick-out by its bar, so they show it on Hard too (not in the last one: no help there).
    bool showsBar() const { return inLesson() && !lessons()[lesson_].whole; }
    void passStarts() { easiest_ = LiveRun::level(); }
    void keepLevel(int l) { data_.level = l; data_.elite = l == 2; easiest_ = std::min(easiest_, l); keep(); }
    bool inLesson() const { return mode_ == Mode::Lesson; }
    bool inContest() const { return mode_ == Mode::Contest && contest_.active(); }
    // Not in the lessons where Shift is let go by the twists, not by the bar.
    bool kickOutBar() const { return !inLesson() || lessons()[lesson_].twists == 0 || (*lessons()[lesson_].hold && !lessons()[lesson_].letGoEarly); }
    bool lessonOk(std::string& why) const { why = lessonWhy_; return lessonOk_; }
    void keepCamera(int mode, double zoom, bool write = true) { data_.camera = mode; data_.zoom = zoom; if (write) keep(); }   // (the wheel turns too often to write each time)
    const save::Data& data() const { return data_; }
    // Who does the next pass: his own tumbler as far as he has trained him. The
    // lessons are made for the world-class one, and free play has him too.
    tumble::Athlete athlete() const { return ownTumbler() ? career::athlete(his().state) : career::worldClass(); }
    bool airTrack() const { return mode_ == Mode::Lesson ? lessons()[lesson_].air : mode_ == Mode::Contest ? Competition::events()[contest_.event()].airTrack : mode_ == Mode::Freestyle ? false : career_ ? his().state.airTrack || !his().state.trackOpen : data_.freeAir; }

private:
    enum class Screen { None, Title, Career, Careers, Name, Forget, Free, Upgrades, Lessons, Events, Best, Settings, Pause, Result, Table, Replay, Tumbler, Controls, Setups, Builder, Board, Send };
    enum class Mode { Training, Lesson, Contest, Freestyle };
    struct Item { std::string label, note; std::function<void()> go; bool done = false, locked = false, apart = false; };   // apart: list() leaves it to others to draw
    struct Rect { float x, y, w, h; };

    void open(Screen s);
    void openAt(Screen s, const std::string& label);     // with that line chosen
    bool overHall() const;                               // a menu with the title pass behind it
    // Free play and each career have their own tumbler, records and files.
    void enterFree() { enter(false); }
    void enterCareer(int id) { data_.current = id; enter(true); keep(); }
    void enter(bool career) { career_ = career; mine_ = tumbler::load(folder()); dress(career_); }
    save::Career& his() { for (auto& c : data_.careers) if (c.id == data_.current) return c; return data_.careers.at(0); }   // the career played (there is one while career_)
    const save::Career& his() const { return const_cast<Frontend*>(this)->his(); }
    save::Book& book() { return career_ ? his() : data_.free; }
    std::string folder() const { return save::directory(career_ ? data_.current : 0); }
    Screen hub() const { return career_ ? Screen::Career : Screen::Free; }
    void nameDone();
    std::string careerName(int id) const { for (const auto& c : data_.careers) if (c.id == id) return c.name; return {}; }
    void back();
    void ready(Mode m);
    void startAgain() { startAgainAs(mode_); }
    void startAgainAs(Mode m) { ready(m); host_.run(); }
    int home() const { return mode_ == Mode::Freestyle ? int(kWorlds) : mode_ == Mode::Contest ? Competition::events()[contest_.event()].venue : int(kGym); }   // where this pass is done
    void lay(const Recording& r);
    void watch(const Recording* r, Screen from);
    bool ownTumbler() const { return career_ && mode_ != Mode::Lesson; }
    void takeRecords(const Recording& r);
    // His style goes as far as his levels do (career::within). The world-class tumbler of
    // the lessons and of free play has all of it.
    Style styleFor(bool own) const { return own ? career::within(his().state, mine_.style) : mine_.style; }
    void dress(bool own) { host_.tumbler({mine_.look, styleFor(own)}); }
    void keep() { save::store(data_); if (career_) save::store(his()); }

    void shade(Hud& h) const;                            // darkens the hall behind a menu
    void list(Hud& h, float x, float y, float size, float gap, float width);
    void hints(Hud& h, const std::vector<std::pair<std::string, std::string>>& keys) const;
    void note(Hud& h, float x, float y) const;
    void drawTitle(Hud& h);
    void drawCareer(Hud& h);                             // the menu of one career
    void drawCareers(Hud& h);                            // the list of them
    void drawName(Hud& h);
    void updateButton();                                 // on the title screen, when there is a new version
    void drawUpdate(Hud& h);
    void drawMenu(Hud& h, const std::string& title);
    void drawControls(Hud& h);                           // Settings > Controls (controls.hpp)
    bool keyControls(int key);
    void keepKeys() { data_.keys = controls::save(); keep(); }
    void drawLessons(Hud& h);
    void drawUpgrades(Hud& h);
    void drawGain(Hud& h, float x, float y, const career::Gain& g);
    void drawBest(Hud& h);
    void drawResult(Hud& h);
    bool canSend() const { return board::Board::there() && !last_.keys.empty(); }   // the pass just done may go to the scoreboard
    void drawBoard(Hud& h);
    void drawSend(Hud& h);
    bool keyBoard(int key);                              // true: it was one of its own
    void drawTable(Hud& h);
    void drawReplay(Hud& h, const Sample& s);
    void drawReady(Hud& h);
    void drawCue(Hud& h, const LiveRun& live, const Sample& shown);
    void drawFlight(Hud& h, float x, float y, float w, float ht, double grown);

    // "Your tumbler" (creator.cpp)
    struct Choice;
    std::vector<Choice> choices();
    bool previewing() const { return screen_ == Screen::Tumbler && styleTab_ && !stylePass_.tl.s.empty(); }
    bool inside(const Rect& r) const { return mx_ >= r.x && mx_ < r.x + r.w && my_ >= r.y && my_ < r.y + r.h; }
    void openTumbler();
    void showChoice();
    void flyStyle();
    void changeTumbler(int by);
    void updateTumbler(double dt);
    Sample stepTumbler(double dt);
    Camera cameraTumbler(const Sample& s) const;
    bool keyTumbler(int key);
    void hoverTumbler();
    void clickTumbler();
    void drawTumbler(Hud& h);

    // Freestyle setups (builder.cpp)
    void openSetups();
    void lookAtSetup();
    void editSetup(bool copy);
    void rebuilt(bool changed);
    void builderButton(int i);
    bool keySetups(int key);
    bool keyBuilder(int key, bool down);
    void clickBuilder();
    void releaseBuilder();
    void moveBuilder(float x, float y);
    void updateBuilder(double dt);
    void placeBuilder();
    void aim();
    void holdSpot();
    gfx::V3 gripAt(int i, bool top) const;
    gfx::V3 builderEye() const;
    Camera cameraBuilder() const;
    Camera cameraSetup();
    void drawSide(Hud& h, float x, float y, float w, float ht);
    void drawSetups(Hud& h);
    void drawBuilder(Hud& h);

    Host host_;
    update::Updater up_;
    save::Data data_;
    bool career_ = false;                                // in the career data_.current, else free play and the title's lessons
    std::string name_;                                   // being typed
    int renaming_ = 0;                                   // the career that gets it; 0: a new one
    Screen screen_ = Screen::Title, replayFrom_ = Screen::Title;
    Mode mode_ = Mode::Training;
    std::vector<Item> items_;
    std::vector<Rect> rects_;
    int sel_ = 0;
    double clock_ = 0, since_ = 0;                       // s; since the screen was opened
    KeysHeld held_;
    float mx_ = -1, my_ = -1;

    int capture_ = -1;                                   // Controls: the action waiting for its new key
    std::string said_;                                   // Controls: what the last change did

    int lesson_ = 0;
    bool lessonOk_ = false;
    std::string lessonWhy_;
    Competition contest_;

    Recording last_;                                     // the pass just done, or the one watched
    score::Card card_;
    int rank_ = -1, looked_ = -1;                        // place in the list; element looked at in the result
    bool counts_ = true, tableNext_ = false;
    std::vector<std::string> news_;                      // records of this pass
    career::Gain gain_;                                  // XP of this pass, on the table of this place
    int easiest_ = 2;                                    // difficulty the pass counts as: the easiest it had on the way
    int contestLevel_ = 2;                               // ... and the competition: the easiest in both finals
    bool opened_ = false;                                // the eight-skill track has just been opened
    double bought_ = -9;                                 // clock_ of the last upgrade
    Recording stored_;
    ReplayShow show_;
    int watched_ = kWorlds;                              // venue of the replay going on
    Recording title_;                                    // plays behind the title
    std::future<Recording> titleSoon_;
    uint32_t seed_ = 1;

    board::Board board_;
    bool sent_ = false;                                  // the pass just done
    int boardLevel_ = 1, boardAt_ = 0, boardSeen_ = 0;    // the list looked at, the line, and board_.changes() as shown

    ::Tumbler mine_;                                     // as he chose it: the style may be more than he can do yet
    Look otherLook_;                                     // of the other body, while the screen is open
    bool styleTab_ = false;
    int turned_ = 0;                                     // quarter turns of the camera round him
    double near_ = 0, around_ = 0, styleT_ = 0;
    float styleFlown_ = 0;                               // whip height stylePass_ was flown with
    Recording stylePass_;
    std::future<Recording> styleSoon_;

    tumble::Setup setup_ = tumble::readySetups().front();   // the one on show, being built, or tumbled on
    std::vector<tumble::Setup> own_;                     // his own ones, as they are saved
    int setupAt_ = 0, ownAt_ = 0;                        // line of the list; the one being built
    bool newSetup_ = false;                              // ... was begun with "Build your own" on this visit
    Bench bench_;                                        // ... and the pieces under his mouse
    std::map<int, gfx::V3> slid_;                        // where each piece is drawn (by Bench::id): they slide to their places
    std::vector<gfx::V3> shifts_;                        // the same for the renderer: pieceShifts()
    struct Spot { gfx::V3 at; float far = 15, yaw = 0, pitch = 0.4f; } spot_, spotNow_;   // the builder's camera goes round this place on the floor; eased
    struct Moving { bool ahead = false, back = false, left = false, right = false, turnLeft = false, turnRight = false; } moving_;   // keys held
    bool grabbing_ = false, turning_ = false;            // the mouse has hold of the floor; turns the view
    gfx::V3 grabbed_;                                    // where on the floor
    float viewW_ = 0, viewH_ = 0;                        // size of the picture
    int sure_ = -1;                                      // line of the list that Backspace was pressed on once
    bool setupCam_ = false;                              // the camera of these screens has a place to glide from
    double setupSeen_ = 0;                               // clock_ when it last moved
    gfx::V3 setupAtNow_, setupEye_;
};
