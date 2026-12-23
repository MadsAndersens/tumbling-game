// The game around the pass: title screen, lessons, competitions, best passes,
// settings, pause, the result with the judges' marks, and replays. The pass
// itself (LiveRun, its keys and its screen) belongs to main.cpp and game.*;
// this class starts it through Host and is told when it is over.
#pragma once
#include <functional>
#include <future>
#include <string>
#include <vector>
#include "compete.hpp"
#include "hud.hpp"
#include "lessons.hpp"
#include "replay.hpp"
#include "save.hpp"
#include "score.hpp"

class Frontend {
public:
    struct Host {
        std::function<void()> stand;                     // stand at the start of the run-up
        std::function<void()> run;                       // start the run
        std::function<void()> quit, fullscreen;
        std::function<void(double, double)> track;       // end of the track (x), extra run-up (m)
        std::function<void(double)> speed;               // of the live pass
        std::function<void(bool)> muted, elite, keyHelp;
        std::function<void(int)> level;                  // difficulty 0 Easy, 1 Medium, 2 Hard
        std::function<void(int, double)> camera;         // the camera and zoom used last
        std::function<void()> nextCamera;
        std::function<std::string()> cameraName;
        std::function<bool()> running;                   // a pass is going on
    };
    void init(Host h);

    // Each frame, in this order.
    void update(double dt, const LiveRun* live);
    bool showing() const { return show_.running(); }     // the picture is a replay: use step() and camera()
    Sample step(double dt) { return show_.step(dt); }
    Camera camera(const Sample& s, double dt) { return show_.camera(s, dt); }
    int venue() const;                                   // where he is now (venue.hpp)
    bool frozen() const { return screen_ == Screen::Pause; }
    bool gameHud() const { return screen_ == Screen::None && host_.running(); }   // the screen of the pass is wanted
    double pace(const LiveRun* live) const;              // lessons run slowly from the round-off on
    bool quiet() const { return screen_ != Screen::None && screen_ != Screen::Replay && screen_ != Screen::Result; }
    Camera framed(Camera c) const;                       // moves the picture so that he stands clear of the text
    void draw(Hud& h, const LiveRun* live, const Sample& shown);

    // GLFW key; true if it was for a menu and must not reach the pass.
    bool key(int key, bool down);
    void mouseMove(float x, float y);                    // framebuffer pixels
    void mouseClick();

    void passOver(Recording r, bool counts);             // counts: played by hand (not a demo)
    // For a scripted player: the cue of the lesson going on, and how it ended.
    void startLesson(int i) { lesson_ = i; startAgainAs(Mode::Lesson); }
    Cue cue(const LiveRun& live, const Sample& shown) const { return lessonCue(lessons()[lesson_], live, shown, held_, 0.21 * pace(&live)); }   // 0.21 s = a normal reaction
    // Lessons explain the kick-out by its bar, so they show it on Hard too (not in the last one: no help there).
    bool showsBar() const { return inLesson() && !lessons()[lesson_].whole; }
    void keepLevel(int l) { data_.level = l; data_.elite = l == 2; keep(); }
    bool inLesson() const { return mode_ == Mode::Lesson; }
    // Not in the lessons where Shift is let go by the twists, not by the bar.
    bool kickOutBar() const { return !inLesson() || lessons()[lesson_].twists == 0 || (*lessons()[lesson_].hold && !lessons()[lesson_].letGoEarly); }
    bool lessonOk(std::string& why) const { why = lessonWhy_; return lessonOk_; }
    void keepCamera(int mode, double zoom, bool write = true) { data_.camera = mode; data_.zoom = zoom; if (write) keep(); }   // (the wheel turns too often to write each time)
    const save::Data& data() const { return data_; }

private:
    enum class Screen { None, Title, Lessons, Events, Best, Settings, Pause, Result, Table, Replay };
    enum class Mode { Training, Lesson, Contest };
    struct Item { std::string label, note; std::function<void()> go; bool done = false; };
    struct Rect { float x, y, w, h; };

    void open(Screen s);
    void back();
    void ready(Mode m);
    void startAgain() { startAgainAs(mode_); }
    void startAgainAs(Mode m) { ready(m); host_.run(); }
    int home() const { return mode_ == Mode::Contest ? Competition::events()[contest_.event()].venue : int(kGym); }   // where this pass is done
    void watch(const Recording* r, Screen from);
    void takeRecords(const Recording& r);
    void keep() { save::store(data_); }

    void shade(Hud& h) const;                            // darkens the hall behind a menu
    void list(Hud& h, float x, float y, float size, float gap, float width);
    void hints(Hud& h, const std::vector<std::pair<std::string, std::string>>& keys) const;
    void drawTitle(Hud& h);
    void drawMenu(Hud& h, const std::string& title);
    void drawLessons(Hud& h);
    void drawBest(Hud& h);
    void drawResult(Hud& h);
    void drawTable(Hud& h);
    void drawReplay(Hud& h, const Sample& s);
    void drawReady(Hud& h);
    void drawCue(Hud& h, const LiveRun& live, const Sample& shown);
    void drawFlight(Hud& h, float x, float y, float w, float ht, double grown);

    Host host_;
    save::Data data_;
    Screen screen_ = Screen::Title, replayFrom_ = Screen::Title;
    Mode mode_ = Mode::Training;
    std::vector<Item> items_;
    std::vector<Rect> rects_;
    int sel_ = 0;
    double clock_ = 0, since_ = 0;                       // s; since the screen was opened
    KeysHeld held_;
    float mx_ = -1, my_ = -1;

    int lesson_ = 0;
    bool lessonOk_ = false;
    std::string lessonWhy_;
    Competition contest_;

    Recording last_;                                     // the pass just done, or the one watched
    score::Card card_;
    int rank_ = -1, looked_ = -1;                        // place in the list; element looked at in the result
    bool counts_ = true, tableNext_ = false;
    std::vector<std::string> news_;                      // records of this pass
    Recording stored_;
    ReplayShow show_;
    int watched_ = kWorlds;                              // venue of the replay going on
    Recording title_;                                    // plays behind the title
    std::future<Recording> titleSoon_;
    uint32_t seed_ = 1;
};
