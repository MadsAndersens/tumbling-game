// Power tumbling: real-time 3D front end for the tumbling physics engine.
//
// Interactive:  tumbling_game
// Headless capture (for visual checks, works under Xvfb):
//   tumbling_game --demo back_tuck --shots out/ --fps 30
//   tumbling_game --live --takeoff none --script "0.35:left:1,0.80:left:0" --shots out/
//   tumbling_game --clip round_off.json --cam 0 --shots out/      (a reference clip on the figure)
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <stb_image_write.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <thread>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "game.hpp"
#include "hud.hpp"
#include "frontend.hpp"
#include "controls.hpp"
#include "audio.hpp"
#include "impacts.hpp"
#include "platform.hpp"
#include "roam.hpp"
#include "save.hpp"
#include "scene.hpp"
#include "style.hpp"
#include "score.hpp"
#include "update.hpp"

using namespace tumble;

namespace {

struct Options {
    int width = 1600, height = 900;
    std::string shotsDir;              // non-empty: headless capture mode
    double fps = 30;
    double from = -1e9, to = 1e9;
    std::vector<SkillId> demo;
    bool live = false;
    std::string takeoff = "none";      // keys held at Space in --live capture
    std::string seq;                   // --free test: elements chosen at each landing, e.g. "whip,whip,layout,whip,db"
    std::string script;                // "t:key:down,..." (t in sim seconds)
    int cam = -1;                      // -1: the one used last (0 in captures)
    double zoom = 0;                   // 0: as used last
    double slow = 1.0;                 // capture playback speed (0.5 = half speed)
    bool hud = true;
    bool elite = false;
    bool air = false;                  // --air: on the air track
    tumble::Athlete athlete;           // --athlete "speed,strength,rotation,technique,style", each 0 to 1
    std::string setup;                 // capture --live --free --setup "NAME" (a ready one) or its line of text: a pass over a freestyle setup
    bool free = false;                 // capture --live --free: free play (engine chooseNext)
    int venue = -1;                    // --venue N (venue.hpp): shows this one whatever the menus say; captures: the big arena
    std::string clip;                  // capture --clip FILE: show a reference clip (tumble-clip/1 JSON), no simulation
    std::string trackFile;             // capture --track-file FILE: writes "t x y z" of the centre of mass per frame, to build a --cam-file from
    std::string camFile;               // capture --cam-file FILE: camera per time ("t ex ey ez ax ay az fovy" lines), e.g. the broadcast camera of a traced video
    std::string ui;                    // capture --ui SCRIPT: the whole game with its menus, played by a script (see runUi)
    double bot = -1;                   // --bot DELAY: plays the lessons by their own cues (see runBot)
    double uiLen = 10;                 // ... for this many seconds
    bool plan = true;                  // capture --live: use the planned technique (--no-plan: as before planning finishes)
};

// F1-F5: the live passes (planned in the background, so instant once planned).
// Without the run nothing lands: a handspring or a salto alone is no demo.
const char* kDemoKeys[] = {"round_off back_handspring back_layout", "round_off back_handspring back_tuck",
                           "round_off back_handspring full_twist", "round_off back_handspring double_back_tuck",
                           "round_off back_handspring double_full"};

std::string pretty(SkillId id) { return displayName(id); }

std::vector<SkillId> parsePass(const std::string& s) {
    std::vector<SkillId> v;
    std::istringstream is(s);
    std::string w;
    while (is >> w) v.push_back(skillFromName(w));
    return v;
}

// ---------------------------------------------------------------- camera
struct CameraRig {
    int mode = 0;
    gfx::V3 focus{0, 0, 1.1f};
    bool init = false;
    float matEnd = 6.4f;              // far end of the landing mat (x)
    float wide = 0;                   // extra angle of view in a high salto (rad)
    double track = freeTrackFromHands();   // from the first hand to the mat, of the tumbler who does the pass (m)
    bool onSetup = false;             // freestyle: higher saltos, and he has to see what he comes down on
    float matEndSeen = 6.4f;          // the same, eased: the mat moves when the run takes extra steps
    float back = 0;                   // follow cameras: 0 close (run-up) .. 1 drawn back (tumbling)
    float zoom = 1;                   // distance of the follow cameras, width of the picture of the others
    float topSeen = 1.8f;             // highest body point, eased (side camera keeps track and body in the picture)
    static constexpr int kModes = 6;
    static constexpr float kNear = 0.75f, kFar = 1.6f;
    const char* name() const {
        static const char* n[] = {"Side", "Follow, from ahead", "Low", "Follow, straight behind", "Judges (behind the mat)", "Follow, from behind"};
        return n[mode];
    }
    // The order of the C key: round him from the side, then the special ones.
    // (The numbers stay as they are: --cam and saved settings use them.)
    void next() {
        static const int after[] = {5, 2, 4, 1, 0, 3};
        mode = after[mode];
    }
    const char* zoomName() const { return zoom < 0.9f ? "close" : zoom < 1.2f ? "normal" : "wide"; }
    void nextZoom() { zoom = zoom < 0.9f ? 1.f : zoom < 1.2f ? 1.4f : 0.85f; }
    void zoomBy(float steps) { zoom = std::clamp(zoom * std::exp(0.08f * steps), kNear, kFar); }
    Camera update(const Sample& s, double dt) {
        const gfx::V3 com{float(s.com.x), float(s.com.y), float(s.com.z)};
        // Follow the athlete smoothly; vertical framing follows the COM only
        // partly at whip height and more in a high salto. The aim leads by the
        // way he runs on while the follow catches up.
        // Coming down, it aims where he will be in a third of a second: the
        // follow lags, and his feet would be below the picture just when he
        // lands and the next skill is timed.
        const float high = std::max(0.f, com.z - 1.25f);
        const float zNext = std::max(std::min(com.z, 0.85f), com.z + 0.35f * std::min(0.f, float(s.vcom.z)));
        // headroom: the highest point of the body (feet at the top of a layout)
        float top = com.z;
        for (const auto& o : s.o) top = std::max(top, float(o.z));
        const float over = std::max(0.f, top - 2.5f);
        // Only after a fall he lies on the floor: look down there.
        const float lies = std::clamp((0.5f - com.z) / 0.3f, 0.f, 1.f);
        const gfx::V3 target{com.x + 0.3f + 0.2f * float(s.vcom.x), 0.f, 0.75f - 0.45f * lies + 0.45f * std::clamp(zNext, 0.6f, 1.25f) + 0.6f * std::max(0.f, zNext - 1.25f) + 0.7f * over};
        // He only moves forward in a pass. When he is further back all at once,
        // a new one has begun: cut to him. (Gliding back, the view from straight
        // behind went through his body.)
        if (!init || target.x < focus.x - 2.f) { focus = target; matEndSeen = matEnd; init = true; }
        // horizontal follow is quick; vertical is slow so the camera doesn't
        // nod down at every landing (QA v4 #9), quicker when far off
        const float a = 1.f - std::exp(-float(dt) * 4.0f);
        const float az = 1.f - std::exp(-float(dt) * (1.5f + 12.f * std::clamp(std::fabs(target.z - focus.z) - 0.12f, 0.f, 0.5f)));
        focus.x += (target.x - focus.x) * a;
        focus.y += (target.y - focus.y) * a;
        focus.z += (target.z - focus.z) * az;
        matEndSeen += (matEnd - matEndSeen) * a;
        wide += (0.05f * high + 0.1f * over - wide) * az;
        {   // rising: at once and a little ahead (he must not leave the top); coming down: eased
            const float want = top + 0.12f * std::max(0.f, float(s.vcom.z));
            topSeen = want > topSeen ? want : topSeen + (want - topSeen) * (1.f - std::exp(-float(dt) * 3.f));
        }
        // The follow cameras stay close in the run-up and draw back as the
        // round-off comes, so that whole saltos fit.
        const float hands = matEndSeen - 6.f - float(track);       // where the round-off starts in free play
        const float backTo = com.x > hands - 3.f ? 1.f : 0.f;
        back += (backTo - back) * (1.f - std::exp(-float(dt) * 1.6f));
        Camera c;
        // Runs along with him: angle from straight behind (0) to straight
        // ahead (180 degrees), distance on the ground and height, both for
        // the run-up and for the tumbling.
        auto follow = [&](float degrees, float nearBy, float away, float lowUp, float highUp) {
            const float a = degrees * 3.14159265f / 180.f;
            const float d = (nearBy + (away - nearBy) * back) * zoom;
            const float side = std::min(d * std::sin(a), 7.4f);         // the stands begin behind that
            const float up = (lowUp + (highUp - lowUp) * back) * (0.4f + 0.6f * zoom);
            c.eye = {focus.x - d * std::cos(a), side, up + 0.4f * (focus.z - 1.1f)};
            c.at = {focus.x, 0.f, focus.z - 0.15f};
            c.fovy = 0.60f + 0.5f * wide;
            c.znear = 0.5f * d;                                         // the people behind the start don't stand in the way
        };
        const auto lens = [&](float fovy) { return 2.f * std::atan(std::tan(fovy / 2.f) * zoom); };
        switch (mode) {
            case 0: {
                c.eye = {focus.x - 0.3f, 6.2f, 1.4f}; c.at = focus; c.fovy = lens((onSetup ? 0.51f : 0.46f) + wide);
                // high saltos: keep the track (where he lands) and his highest
                // point both in the picture, tilting and widening as needed
                const float dist = 6.2f, half = dist * std::tan(c.fovy / 2.f);
                const float hi = topSeen + 0.3f, lo = std::max(-0.15f, hi - (onSetup ? 5.4f : 4.1f));   // at most ~4.1 m of picture: he stays big, the track edge may dip out at the very top
                if (c.at.z - half > lo || c.at.z + half < hi) {
                    const float need = std::max(half, 0.5f * (hi - lo));
                    c.at.z = std::clamp(c.at.z, hi - need, std::max(hi - need, lo + need));   // (the picture is at least as tall as lo .. hi)
                    if (need > half) { c.at.z = 0.5f * (lo + hi); c.fovy = 2.f * std::atan(need / dist); }
                }
                break;
            }
            case 1: follow(138.f, 5.8f, 6.6f, 2.3f, 2.7f); break;
            case 2:     // on a setup: above the edge of the highest block, and a little lower for the run-up on the hall floor
                c.eye = {focus.x - 1.8f, 4.2f, onSetup ? 0.9f : 0.35f}; c.at = {focus.x + 0.4f, 0, focus.z + (onSetup ? 0.1f : 0.35f)}; c.fovy = lens(onSetup ? 0.8f : 0.75f); break;
            case 3: follow(0.f, 5.4f, 6.8f, 2.0f, 2.6f); break;
            case 5: follow(38.f, 5.6f, 6.6f, 2.2f, 2.7f); break;
            default: {  // end-on judging view from behind the landing mat: a fixed
                        // tripod (no pan, tilt or zoom), framing the last part of the
                        // track and the mat (QA v5)
                c.eye = {matEndSeen + 6.0f, 0.0f, 2.9f};    // ~3 m up, like the Worlds end-on shot; room below for long finals
                c.at = {matEndSeen - 11.0f, 0, 0.6f};
                c.fovy = lens(0.46f);
                if (onSetup) { c.at.z = 2.35f; c.fovy = lens(0.70f); }   // off a trampoline he goes up to 6.3 m
                break;
            }
        }
        return c;
    }
};

// ---------------------------------------------------------------- game state
enum class State { Idle, Live, Result, DemoWait, DemoPlay, Replay, Walk };

struct App {
    Options opt;
    GLFWwindow* win = nullptr;
    Renderer renderer;
    Hud hud;
    CameraRig cam;
    State state = State::Idle;
    std::unique_ptr<LiveRun> live;
    std::unique_ptr<DemoRun> demo;
    std::unique_ptr<PassPlanner> planner;
    Timeline lastTimeline;           // for replay
    PassOutcome lastOutcome;
    std::string lastLabel;
    double t = 0;                    // display time within the current timeline
    Sample shown;                    // the sample on screen (twist counter, cues)
    // (no twist ticks or release click: Mads 2026-12-28, the bar and the counter are enough)
    ImpactDetector impacts;          // feet, hands and falls heard on the track
    bool muted = false;
    static std::string turnsText(double turns, double lead = 0.0) {
        const int h = int(std::floor(turns * 2.0 + 1e-3 + lead));
        if (h <= 0) return "0";
        if (h == 1) return "1/2";
        return std::to_string(h / 2) + (h % 2 ? " 1/2" : "");
    }
    double timeScale = 1.0;
    double resultAt = -1;
    bool showHelp = true;
    bool showKeys = std::getenv("TUMBLE_SHOW_KEYS") != nullptr;   // K: the keys held, lit (learning, and to check that the keyboard sends every combination)
    std::vector<KeyEvent> pending;   // live key events, in sim time
    std::set<Key> keysOfPass;        // flight keys the pass has been told are down
    bool wasFrozen = false;
    double frameWall = 0;            // wall time at the start of the current frame
    Sample idle = standingSample(0);
    bool idleTrackSet = false;
    int idleTrackLevel = -1;   // the mat depends on the level: set again after a change
    std::string toast;
    double toastUntil = 0;
    double fade = 0;                 // 1 = black

    std::set<int> scripted;          // --ui: keys the script holds
    double cpuPerFrame = 0.05;       // s of computing a frame may take before the pass slows down
    Frontend front;                  // menus, lessons, results, replays

    bool held(int key) const { return key >= 0 && (scripted.count(key) || (win && glfwGetKey(win, key) == GLFW_PRESS)); }
    // the player's keys (Settings > Controls): either key of the action
    bool held(controls::Act a) const { return held(controls::keys(a)[0]) || held(controls::keys(a)[1]); }

    // The menus take the keys during a pause: afterwards the pass learns which
    // are down by then, or a shape let go in between would stay held.
    void keysAfterPause() {
        const std::pair<Key, bool> now[] = {{Key::Left, held(controls::Act::Tuck)}, {Key::Down, held(controls::Act::Pike)}, {Key::Up, held(controls::Act::Straight)},
                                            {Key::Shift, held(controls::Act::Twist)}};
        for (const auto& k : now) if (k.second != (keysOfPass.count(k.first) > 0)) tellPass(k.first, k.second, t);
    }
    void tellPass(Key k, bool down, double at) {
        if (down) keysOfPass.insert(k); else keysOfPass.erase(k);
        pending.push_back({k, down, at});
    }

    // somersaults chosen by the keys held: 3, 2 (or Ctrl), otherwise 1
    int saltosHeld() const {
        if (held(GLFW_KEY_3) || held(GLFW_KEY_KP_3)) return 3;
        if (held(GLFW_KEY_2) || held(GLFW_KEY_KP_2) || held(GLFW_KEY_LEFT_CONTROL) || held(GLFW_KEY_RIGHT_CONTROL)) return 2;
        return 1;
    }
    void startLive(bool up, bool down, bool left, bool shift, int saltos) {
        keysOfPass.clear();
        front.passStarts();
        if (front.inContest()) timeScale = 1.0;   // slow motion may still be on from the training
        if (freePlayAvailable()) {
            // Free play: the keys pick the element after the round-off; Space
            // during each element picks the next one.
            // nothing held: the round-off goes into a whip (the usual pass)
            if (const tumble::Setup* s = front.setup()) live = LiveRun::freestyle(*s, !opt.elite, front.athlete());
            else live = LiveRun::freePlay(!up && !down && !left && !shift && saltos == 1 && !held(controls::Act::Handspring) ? tumble::SkillId::Whip : LiveRun::flyControls() && held(controls::Act::Handspring) ? tumble::SkillId::BackHandspring : (LiveRun::flyControls() ? chooseFly(up, down, left, shift, saltos) : chooseElement(up, down, left, shift, saltos)), !opt.elite, front.athlete(), front.airTrack());
            state = State::Live;
            t = live->startTime();
            pending.clear();
            resultAt = -1;
            fade = 1.0;
            if (live->setup()) {
                lastLabel = "Freestyle";
                showSetup(*live->setup(), live->setupX0());
                cam.track = cam.matEnd - 6.0;     // from the first hands, or the first bed, on
                return;
            }
            lastLabel = "Free play";
            cam.track = freeTrackFromHands(front.athlete(), front.airTrack());
            setTrackEnd(live->trackEnd(), 0, live->airTrack());
            return;
        }
        const auto pass = livePass(left, shift, saltos);
        auto plan = planner ? planner->get(pass) : nullptr;
        live = std::make_unique<LiveRun>(pass, !opt.elite, plan);
        state = State::Live;
        t = live->startTime();
        pending.clear();
        resultAt = -1;
        fade = 1.0;
        // Keys held at Space only pick the salto: the run-up is long, and the
        // autopilot shapes the salto unless the player presses keys in its flight.
        lastLabel = passLabel(pass);
        setTrackEnd(live->trackEnd());
        if (up || down) say("Handspring / whip links come with the next engine update");
        else if (!plan && (pass.back() == SkillId::DoubleFull || pass.back() == SkillId::DoubleBackTuck))
            say("Still planning this pass: the double may not land yet", 3.5);
    }
    // extraRun: track added in front of the mat without moving the start (extra running steps)
    void setTrackEnd(double x, double extraRun = 0, bool air = false) {
        Layout l = renderer.layout;
        cam.matEnd = float(x) + Layout{}.matLen;
        if (std::fabs(l.trackEnd - x) < 1e-3 && l.air == air && !l.setup) return;
        if (l.setup) l = Layout{};
        l.air = air;
        l.trackEnd = float(x);
        l.trackLen = air ? float(x) + 2.f : Layout{}.trackLen + float(extraRun);   // (an air track is only as long as his pass)
        // The mat moves with the level and his upgrades, the start of his run
        // does not (15 m before the round-off's hands): the hands stay on the
        // track and the run-up strip reaches back past where he stands
        // (Mads 2026-12-24: on Easy he stood on the floor behind the strip).
        const float hands = float(freePlayHandsX());
        if (!air) l.trackLen = std::max(l.trackLen, l.trackEnd - (hands - 0.3f));
        l.runUp = std::max(Layout{}.runUp, (l.trackEnd - l.trackLen) - (hands - 17.f));
        if (std::getenv("TUMBLE_LAYOUT_LOG")) std::fprintf(stderr, "layout mat %.2f track from %.2f strip from %.2f hands %.2f\n", l.trackEnd, l.trackEnd - l.trackLen, l.trackEnd - l.trackLen - l.runUp, hands);
        renderer.setLayout(l);
    }
    // Freestyle: this equipment instead of track and mat. start: x of its front edge.
    void showSetup(const tumble::Setup& s, double start) {
        Layout l;
        const int mat = s.next(tumble::PieceKind::Mat);
        l.setupX = float(start);
        l.trackEnd = float(start + s.start(mat < 0 ? int(s.pieces.size()) : mat));
        const Layout& now = renderer.layout;
        l.building = front.building();
        if (const tumble::Piece* p = front.loosePiece()) l.loose = std::make_shared<tumble::Piece>(*p);
        const bool sameLoose = !now.loose == !l.loose && (!l.loose || (now.loose->kind == l.loose->kind && now.loose->length == l.loose->length && now.loose->height == l.loose->height));
        if (now.setup && now.setupX == l.setupX && now.building == l.building && sameLoose && tumble::setupText(*now.setup) == tumble::setupText(s)) return;
        l.setup = std::make_shared<tumble::Setup>(s);
        l.trackLen = l.trackEnd - l.setupX;
        l.runUp = 0;
        l.matLen = mat < 0 ? 0.f : float(s.pieces[size_t(mat)].length);
        cam.matEnd = l.trackEnd + l.matLen;
        renderer.setLayout(l);
    }
    // Where he stands before he runs.
    void showStart() {
        if (const tumble::Setup* s = front.setup()) {
            // about to tumble: where this pass really begins. In the builder he stands
            // still while the pieces change behind him.
            const auto run = front.onSetup() ? LiveRun::freestyle(*s, !opt.elite, front.athlete()) : nullptr;
            startOnSetup = run ? run->timeline().s.front() : idle;
            if (!run) {   // (idle stands on the track, z = 0)
                const double up = s->zAt(idle.com.x - setupStart());
                startOnSetup.com.z += up;
                for (auto& o : startOnSetup.o) o.z += up;
                for (auto& c : startOnSetup.cp) c.z += up;
            }
            showSetup(*s, run ? run->setupX0() : setupStart());
        }
        else setTrackEnd(freePlayTrackEnd(front.athlete(), front.airTrack()), 0, front.airTrack());
        idleTrackSet = true;
    }
    Sample startOnSetup;
    double setupStart() const { return idle.com.x - 1.0; }   // he stands a metre in
    // ---- walking about the gym (roam.hpp)
    roam::Walker walker;
    roam::Cam walkCam;
    double chase = 0;                // the camera: 0 behind him as he walks .. 1 that of the pass
    double runAt = 0;                // s since his run began
    Sample before;                   // how he stood then
    int laneOn = 0;
    double laneShift = 0;            // from the pass to the hall (x)
    std::string lastDid;             // what he did in the last pass
    double didAt = -99, walkClock = 0;
    double mouseX = 0, mouseY = 0;
    bool turnsView = false;
    int cameraKept = 0;
    bool strolling = false;
    bool walks() const { return front.walking() && !renderer.layout.lanes.empty(); }
    void onLane(int i) {
        const auto& l = roam::lanes()[size_t(i)];
        const int mat = l.setup->next(tumble::PieceKind::Mat);
        Layout& y = renderer.layout;                          // (no new meshes: they all stand there already)
        laneOn = i;
        y.setup = l.setup; y.setupX = l.x; y.laneY = l.y;
        y.trackEnd = l.x + float(l.setup->start(mat));
        y.trackLen = y.trackEnd - y.setupX; y.runUp = 0;
        y.matLen = float(l.setup->pieces[size_t(mat)].length);
        cam.matEnd = y.trackEnd + y.matLen;
    }
    // Where he stands as a run at lane i begins, when he comes from x (in the hall): the pass itself says.
    std::unique_ptr<LiveRun> runFrom(int i, double x, double* shift) {
        const auto& l = roam::lanes()[size_t(i)];
        auto r = LiveRun::freestyle(*l.setup, !opt.elite, front.athlete(), x - l.x);
        *shift = l.x - r->setupX0();
        return r;
    }
    void placeRings() {
        for (int i = 0; i < 2; ++i) {
            const auto& l = roam::lanes()[size_t(i)];
            double shift = 0;
            const auto r = runFrom(i, l.x + 0.9, &shift);     // the longest run there, not right on the edge of the strip
            const float x = float(r->timeline().s.front().o[tumble::Pelvis].x + shift);
            renderer.rings[i] = {{x, l.y, float(roam::ground(x, l.y))}, 0};
        }
    }
    void lightRings(double dt) {
        const float most = state == State::Walk ? 1.f : 0.f, breath = 0.10f * float(std::sin(walkClock * 2.4));
        for (int i = 0; i < 2; ++i) {
            const auto& at = renderer.rings[i].at;
            const bool in = std::hypot(walker.x() - at.x, walker.y() - at.y) < 0.6;
            const float want = most * (in ? 1.5f : 0.75f + breath);
            renderer.rings[i].bright += (want - renderer.rings[i].bright) * float(1 - std::exp(-dt * 6));
        }
    }
    void startWalk() {
        if (!strolling) cameraKept = cam.mode;
        strolling = true;
        cam.mode = 5;
        Layout l;
        l.lanes = roam::lanes();
        l.setup = l.lanes[0].setup; l.setupX = l.lanes[0].x;
        renderer.setLayout(l);
        onLane(0);
        state = State::Walk;
        live.reset(); pending.clear(); keysOfPass.clear();
        walker.place(-42.2, 2.4, 0);                          // (both lit circles in front of him)
        walkCam = {}; walkCam.yaw = 0;
        chase = 0; fade = 1.0; didAt = -99;
        renderer.setVenue(kGym);
        placeRings();
    }
    // Space: on the strip he runs from where he is; from elsewhere he goes to the lit circle first.
    void runFromHere() {
        onLane(roam::nearest(walker.x(), walker.y()));
        const auto& ring = renderer.rings[laneOn].at;
        const bool here = std::abs(walker.y() - ring.y) < 1.0 && walker.x() > ring.x;
        live = runFrom(laneOn, here ? walker.x() : renderer.layout.setupX + 0.9, &laneShift);
        walker.goTo(inHall(live->timeline().s.front()));
        goingFor = 0;
    }
    double goingFor = 0;
    Sample inHall(Sample s) const {
        const double y = renderer.layout.laneY;
        const tumble::Vec3 by{laneShift, y, 0};
        for (auto& o : s.o) o = o + by;
        for (auto& c : s.cp) c = c + by;
        s.com = s.com + by;
        s.pressX += float(laneShift);
        return s;
    }
    Sample walk(double dt) {
        fade = std::max(0.0, fade - dt * 2.0);
        walkClock += dt;
        lightRings(dt);
        if (state == State::Live) {
            const double target = t + dt * timeScale;
            std::sort(pending.begin(), pending.end(), [](const KeyEvent& a, const KeyEvent& b) { return a.t < b.t; });
            live->advance(target, pending, cpuPerFrame);
            t = std::min(target, live->time());
            runAt += dt;
            Sample s = inHall(live->timeline().at(t));
            if (live->done()) {
                resultAt = std::max(0.0, resultAt) + dt;
                const auto out = live->outcome();
                if (resultAt > (out.crashed ? 1.4 : 0.9)) {
                    lastDid = out.crashed ? "Fall" : out.stuck ? "Stuck landing" : "Landed";
                    if (!out.crashed && !out.elements.empty()) lastDid = out.elements.back().name + ". " + lastDid;
                    didAt = walkClock;
                    s = secondaryMotion(s, resultAt, 1.0, true);
                    walker.from(s);
                    if (out.crashed) { walker.place(walker.x(), walker.y(), walker.yaw()); fade = 1.0; }   // (getting up is not animated yet)
                    state = State::Walk;
                    live.reset();
                    pending.clear(); keysOfPass.clear();
                    return s;
                }
                return secondaryMotion(s, resultAt, 1.0, true);
            }
            const double u = std::clamp(runAt / 0.45, 0.0, 1.0);
            return u < 1 ? roam::mix(before, s, u * u * (3 - 2 * u)) : s;
        }
        if (walker.going()) {
            goingFor += dt;
            if (goingFor > 14) { walker.steer(0, 0); live.reset(); say("He can't get there from here"); }
        }
        const double ahead = double(held(GLFW_KEY_UP) || held(GLFW_KEY_W)) - double(held(GLFW_KEY_DOWN) || held(GLFW_KEY_S));
        const double left = double(held(GLFW_KEY_LEFT) || held(GLFW_KEY_A)) - double(held(GLFW_KEY_RIGHT) || held(GLFW_KEY_D));
        if (dt > 0 && (ahead != 0 || left != 0 || !walker.going())) {
            if (walker.going()) live.reset();                 // he has thought better of it
            const double n = std::hypot(ahead, left), v = held(controls::Act::Twist) ? roam::Walker::kRun : roam::Walker::kWalk;
            const double c = std::cos(walkCam.yaw), s = std::sin(walkCam.yaw);
            walker.steer(n > 0 ? v * (ahead * c - left * s) / n : 0, n > 0 ? v * (ahead * s + left * c) / n : 0);
        }
        const double turn = double(held(GLFW_KEY_Q)) - double(held(GLFW_KEY_E));
        if (turn != 0) walkCam.turn(turn * 1.9 * dt, 0);
        const Sample s = walker.step(dt);
        if (!walker.going()) onLane(roam::nearest(walker.x(), walker.y()));
        else if (live && walker.there()) {
            before = s;
            state = State::Live;
            t = live->startTime();
            runAt = 0; resultAt = -1; timeScale = 1.0;
            pending.clear(); keysOfPass.clear();
            lastLabel = "Pass";
            cam.track = cam.matEnd - renderer.layout.matLen - laneShift;   // (from the first hands, or the bed, on)
            cam.init = false;
        }
        return s;
    }
    Camera walkCamera(const Sample& s, double dt) {
        const bool pass = state == State::Live;
        cam.onSetup = true;
        // the camera of the pass thinks he runs along y = 0; beside the other lane it goes on the side where there is room
        Camera a = walkCam.update(s, walker.going() || pass ? 0.0 : walker.yaw(), walker.going() || pass ? 1.6 : walker.speed(), dt), b = a;
        const float y = renderer.layout.laneY, side = y > 1 ? -1.f : 1.f;
        if (pass || chase > 0) {
            b = cam.update(s, dt);
            for (gfx::V3* p : {&b.eye, &b.at}) p->y = y + side * p->y;
        }
        if (pass && chase >= 1) { walkCam.yaw = std::atan2(b.at.y - b.eye.y, b.at.x - b.eye.x); walkCam.byHand = 1.2; }
        chase = std::clamp(chase + (pass ? dt / 1.3 : -dt / 1.1), 0.0, 1.0);
        const float u = float(chase * chase * (3 - 2 * chase));
        Camera c = a;
        c.at = a.at * (1 - u) + b.at * u;
        {   // round him, not through him
            const gfx::V3 p = a.eye - a.at, q = b.eye - b.at;
            const float from = std::atan2(p.y, p.x), by = std::remainder(std::atan2(q.y, q.x) - from, 6.2831853f);
            const float r = std::hypot(p.x, p.y) * (1 - u) + std::hypot(q.x, q.y) * u;
            c.eye = c.at + gfx::V3{r * std::cos(from + by * u), r * std::sin(from + by * u), p.z * (1 - u) + q.z * u};
        }
        c.fovy = a.fovy * (1 - u) + b.fovy * u;
        c.znear = a.znear * (1 - u) + b.znear * u;
        return c;
    }
    void drawWalk() {
        const float u = renderer.height() / 1080.f, W = float(renderer.width()), H = float(renderer.height());
        const Ink dark{0.02f, 0.03f, 0.06f, 0.62f}, light{0.95f, 0.96f, 0.98f}, dim{0.72f, 0.78f, 0.86f}, sun{1.f, 0.80f, 0.27f};
        using Face = Hud::Face;
        hud.begin(renderer.width(), renderer.height());
        if (fade > 0) hud.panel(0, 0, W, H, 0, 0, 0, float(fade));
        const std::string what = walker.going() ? "Off to his mark" : "Run at the " + std::string(laneOn == 0 ? "track" : "mini-tramp");
        const std::string key = controls::changed() ? controls::name(controls::Act::TakeOff) : "Space";
        const float kh = 54 * u, kw = walker.going() ? 0 : hud.keycapWidth(kh, key) + 18 * u, w = kw + hud.width(what, 38 * u, Face::Body) + 52 * u;
        float x = (W - w) / 2;
        const float y = H - 128 * u;
        hud.box(x, y, w, 82 * u, 10 * u, dark);
        x += 26 * u;
        if (kw > 0) hud.keycap(x, y + 11 * u, kh, key, false);
        hud.type(x + kw, y + 54 * u, what, 38 * u, Face::Body, light);
        const char* const help[] = {"Arrows or W A S D: walk", "+ Shift: run", "Q and E, or right mouse button: look round", "R: back to the start    Esc: menu"};
        if (showHelp) for (int i = 0; i < 4; ++i) hud.type(40 * u, 60 * u + 34 * u * float(i), i == 1 ? "  " + controls::name(controls::Act::Twist) + " held: run" : help[i], 26 * u, Face::Body, dim);
        if (walkClock - didAt < 4) hud.type(W / 2, 110 * u, lastDid, 64 * u, Face::Display, sun, Hud::Align::Center);
        if (!toast.empty() && glfwGetTime() < toastUntil) hud.type(W / 2, 170 * u, toast, 32 * u, Face::Body, light, Hud::Align::Center);
        hud.end();
    }
    bool walkKey(int key) {   // keys while he walks; true: used
        if (controls::is(controls::Act::TakeOff, key)) { if (!walker.going()) runFromHere(); return true; }
        if (key == GLFW_KEY_R || controls::is(controls::Act::Reset, key)) { startWalk(); return true; }
        for (const int k : {GLFW_KEY_W, GLFW_KEY_A, GLFW_KEY_S, GLFW_KEY_D, GLFW_KEY_Q, GLFW_KEY_E, GLFW_KEY_P, GLFW_KEY_T, GLFW_KEY_C, GLFW_KEY_Z}) if (key == k) return true;
        return (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F5);
    }
    void stand() { state = State::Idle; live.reset(); fade = 1.0; idleTrackSet = false; }
    // What the menus may do with the game (see frontend.hpp)
    void startFront() {
        Frontend::Host h;
        h.stand = [this] { stand(); if (front.walking()) { startWalk(); return; } if (freePlayAvailable()) showStart(); };
        h.lay = [this](const tumble::Setup& s, double x) { showSetup(s, x); };
        h.setupStart = [this] { return double(renderer.layout.setup ? renderer.layout.setupX : setupStart()); };
        h.run = [this] { startLive(false, false, false, false, 1); };
        h.quit = [this] { glfwSetWindowShouldClose(win, 1); };
        h.fullscreen = [this] { fullscreen(); };
        h.track = [this](double x, double extra, bool air) { setTrackEnd(x, extra, air); };
        h.speed = [this](double s) { timeScale = s; };
        h.muted = [this](bool on) { muted = on; audio::setMuted(on); };
        h.elite = [this](bool on) { opt.elite = on; };
        h.level = [this](int l) { LiveRun::level() = std::clamp(l, 0, 2); opt.elite = LiveRun::level() == 2; };
        h.tumbler = [this](const Tumbler& t) { wear(t); };
        h.keyHelp = [this](bool on) { showHelp = on; };
        h.camera = [this](int mode, double zoom) {
            cam.mode = mode >= 0 && mode < CameraRig::kModes ? mode : 0;
            cam.zoom = std::clamp(float(zoom), CameraRig::kNear, CameraRig::kFar);
        };
        h.nextCamera = [this] { cam.next(); front.keepCamera(cam.mode, cam.zoom); };
        h.cameraName = [this] { return std::string(cam.name()); };
        h.running = [this] { return state != State::Idle && state != State::Result; };
        front.init(std::move(h));
    }
    int windowed[4] = {60, 60, 1600, 900};
    void fullscreen() {
        if (glfwGetWindowMonitor(win)) { glfwSetWindowMonitor(win, nullptr, windowed[0], windowed[1], windowed[2], windowed[3], 0); return; }
        glfwGetWindowPos(win, &windowed[0], &windowed[1]);
        glfwGetWindowSize(win, &windowed[2], &windowed[3]);
        GLFWmonitor* mon = glfwGetPrimaryMonitor();
        const GLFWvidmode* v = mon ? glfwGetVideoMode(mon) : nullptr;
        if (v) glfwSetWindowMonitor(win, mon, 0, 0, v->width, v->height, v->refreshRate);
    }
    // One frame: the picture is a replay (also behind the menus), a pause, or the pass.
    // How loud the hall is: a murmur, more for a big salto, up on their feet
    // when he lands on the mat, a groan when he falls.
    double cheerNow = 0, landedFor = 0;
    void feelHall(const Sample& s, double dt, bool crashed) {
        const bool onMat = s.com.x > renderer.layout.trackEnd && (s.sMat > 0.01f || s.com.z < 1.15);
        landedFor = onMat ? landedFor + dt : 0;
        double want = 0.03;
        if (onMat && landedFor > 0.15) want = crashed ? 0.10 : 0.95 * std::exp(-std::max(0.0, landedFor - 3.0) / 5.0);
        else if (s.com.z > 1.9) want = 0.35;
        cheerNow += (want - cheerNow) * (1.0 - std::exp(-dt * (want > cheerNow ? 2.2 : 0.8)));
        renderer.cheer = float(cheerNow);
        renderer.time = (renderer.time < 0 ? 0 : renderer.time) + dt;
    }
    Camera frame(double dt) {
        front.update(dt, live.get());
        if (strolling && !front.walking()) {   // left it: track and mat are back
            strolling = false;
            for (auto& r : renderer.rings) r.bright = 0;
            if (!renderer.layout.lanes.empty()) renderer.setLayout(Layout{});
            if (state == State::Walk || live) stand();
            cam.mode = cameraKept; cam.init = false;
        }
        if (walks()) {
            const double d = front.frozen() ? 0.0 : dt * front.pace(live.get());
            if (state == State::Live && wasFrozen && !front.frozen()) keysAfterPause();
            wasFrozen = front.frozen();
            shown = walk(d);
            renderer.marked = -1; renderer.shift.clear();
            return walkCamera(shown, d);
        }
        if (opt.venue < 0) renderer.setVenue(front.venue());
        renderer.marked = front.markedPiece();
        renderer.shift = front.pieceShifts();
        cam.onSetup = renderer.layout.setup != nullptr;
        if (front.showing()) { shown = front.step(dt); return front.framed(front.camera(shown, dt), shown); }
        if (wasFrozen && !front.frozen() && state == State::Live) keysAfterPause();
        wasFrozen = front.frozen();
        if (!front.frozen()) shown = update(dt * front.pace(live.get()));
        return front.framed(cam.update(shown, front.frozen() ? 0.0 : dt), shown);
    }
    void drawOverlay() {
        if (front.gameHud()) { if (state == State::Walk) drawWalk(); else drawHud(); }
        hud.begin(renderer.width(), renderer.height());
        front.draw(hud, live.get(), shown);
        hud.end();
    }
    void wear(const Tumbler& t) {
        std::string err;
        if (!renderer.setLook(t.look, &err)) std::fprintf(stderr, "look: %s\n", err.c_str());
        renderer.tumblerStyle = t.style;
        LiveRun::whipHeight() = style::whipHeight(t.style);
    }
    void startDemo(int i) {
        const auto pass = parsePass(kDemoKeys[i]);
        demo = std::make_unique<DemoRun>(pass, true, planner ? planner->get(pass) : nullptr);
        state = State::DemoWait;
        t = 0;
        fade = 1.0;
    }
    void say(const std::string& s, double secs = 2.5) { toast = s; toastUntil = glfwGetTime() + secs; }

    void onKey(int key, int action, int mods) {
        (void)mods;
        if (action == GLFW_REPEAT) return;
        const bool down = action == GLFW_PRESS;
        if (front.key(key, down)) return;   // menus; the keys of a pass go on
        // Live flight keys: stamped with the sim time of the key event.
        if (state == State::Live && live) {
            const double now = glfwGetTime();
            const double tEv = t + (now - frameWall) * timeScale * front.pace(live.get());
            auto push = [&](Key k) { tellPass(k, down, tEv); };
            using controls::Act;
            // (the other key of the same action still down: no release yet)
            if (controls::is(Act::Tuck, key)) { if (down || !held(Act::Tuck)) push(Key::Left); }
            else if (controls::is(Act::Pike, key)) { if (down || !held(Act::Pike)) push(Key::Down); }
            else if (controls::is(Act::Twist, key)) { if (down || !held(Act::Twist)) push(Key::Shift); }
            else if (controls::is(Act::Straight, key)) { if (down || !held(Act::Straight)) push(Key::Up); }
            else if (controls::is(Act::Handspring, key) && down) push(Key::Handspring);
        }
        if (!down) return;
        if (state == State::Walk && walkKey(key)) return;
        // The player's keys: each action goes on as its default key below, and
        // a default key given to nothing does nothing (Esc and F1-F5 stay).
        {
            int as = controls::reserved(key) ? key : -1;
            for (int i = 0; i < controls::kActs; ++i)
                if (controls::is(controls::Act(i), key)) as = controls::defaults(controls::Act(i))[0];
            if (controls::is(controls::Act::Handspring, key)) return;   // (a key of the pass only)
            key = as;
        }
        // a competition pass counts as it is: no leaving it for another try
        if (state == State::Live && front.inContest() && (key == GLFW_KEY_R || key == GLFW_KEY_P || (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F5))) {
            say("Not during a competition pass");
            return;
        }
        switch (key) {
            case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(win, 1); break;
            case GLFW_KEY_SPACE:
                if (state == State::Live && live && live->isFreePlay()) {
                    const double tEv = t + (glfwGetTime() - frameWall) * timeScale * front.pace(live.get());
                    const SkillId next = chooseFly(held(controls::Act::Straight), held(controls::Act::Pike), held(controls::Act::Tuck),
                                                   held(controls::Act::Twist), saltosHeld());
                    pending.push_back({Key::Space, true, tEv, int(next)});
                    break;
                }
                if (state == State::Idle || state == State::Result || state == State::Replay || state == State::DemoPlay)
                    startLive(held(controls::Act::Straight), held(controls::Act::Pike), held(controls::Act::Tuck),
                              held(controls::Act::Twist), saltosHeld());
                break;
            case GLFW_KEY_R: stand(); break;
            case GLFW_KEY_P:
                if (!lastTimeline.s.empty()) { state = State::Replay; t = lastTimeline.t0(); timeScale = 0.35; say("Replay at 0.35x"); }
                break;
            case GLFW_KEY_G: {
                static const char* q[] = {"Graphics: low", "Graphics: medium", "Graphics: high"};
                renderer.setQuality((renderer.quality() + 1) % 3);
                say(q[renderer.quality()]);
                break;
            }
            case GLFW_KEY_M: muted = !muted; audio::setMuted(muted); say(muted ? "Sound off" : "Sound on"); break;
            case GLFW_KEY_C: cam.next(); say(std::string("Camera: ") + cam.name()); front.keepCamera(cam.mode, cam.zoom); break;
            case GLFW_KEY_Z: cam.nextZoom(); say(std::string("Zoom: ") + cam.zoomName()); front.keepCamera(cam.mode, cam.zoom); break;
            case GLFW_KEY_T:
                if (front.inContest()) { say("No slow motion in a competition"); break; }
                timeScale = timeScale < 1.0 ? 1.0 : 0.4;
                say(timeScale < 1.0 ? "Slow motion 0.4x" : "Real time");
                break;
            case GLFW_KEY_H: showHelp = !showHelp; break;
            case GLFW_KEY_K: showKeys = !showKeys; say(showKeys ? "Keys shown" : "Keys hidden"); break;
            case GLFW_KEY_A:
                // A cycles the difficulty (also in Settings); Hard = the old Elite
                LiveRun::level() = (LiveRun::level() + 1) % 3;
                opt.elite = LiveRun::level() == 2;
                front.keepLevel(LiveRun::level());
                say(LiveRun::level() == 0 ? "Difficulty: Easy (wide timing, kick-out cue, twists rounded)" : LiveRun::level() == 1 ? "Difficulty: Medium (kick-out cue, twists rounded)" : "Difficulty: Hard (tight timing, no kick-out cue, twists not rounded)");
                break;
            case GLFW_KEY_F12:   // (a program started from its icon may not write where it runs)
                say(saveShot(save::directory() + "/screenshot_" + std::to_string((long long)std::time(nullptr)) + ".png") ? "Picture saved in the folder with your progress" : "The picture could not be saved");
                break;
            default:
                // F1-F5: demos (the number keys choose doubles and triples)
                if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F5) startDemo(key - GLFW_KEY_F1);
        }
    }

    bool saveShot(const std::string& path) {
        auto px = renderer.readPixels();
        stbi_flip_vertically_on_write(1);
        return stbi_write_png(path.c_str(), renderer.width(), renderer.height(), 3, px.data(), renderer.width() * 3) != 0;
    }

    // Advance the game by dt wall seconds; returns the sample to draw.
    Sample update(double dt) {
        // standing still (idle or after a pass): breathing, head drift, and after a while his arms come down
        const State was = state;
        const Sample s = updateCore(dt);
        switch (was) {
            case State::Idle: case State::DemoWait: idleClock += dt; restClock = 0; return secondaryMotion(s, idleClock + 3.0, 0.0, false);
            case State::Live: restClock = live && live->done() ? restClock + dt : 0; break;   // (from the moment he stands, not only once the result is up)
            case State::DemoPlay: case State::Replay: restClock = std::max(0.0, t - lastTimeline.t1()); break;
            case State::Result: restClock += dt; break;
            case State::Walk: break;   // (walk() does that)
        }
        idleClock = 0;
        return restClock > 0 ? secondaryMotion(s, restClock, std::exp(-restClock / 6.0), true) : s;
    }
    double idleClock = 0, restClock = 0;   // s since he stands there at all, since he stands still at the end of a pass

    Sample updateCore(double dt) {
        fade = std::max(0.0, fade - dt * 3.0);
        switch (state) {
            case State::Idle:
                // the mat where the most common pass needs it, once planned
                if (idleTrackLevel != LiveRun::level()) { idleTrackSet = false; idleTrackLevel = LiveRun::level(); }
                if (!idleTrackSet && planner) {
                    if (freePlayAvailable()) showStart();
                    else if (auto p = planner->get(livePasses().front())) { setTrackEnd(p->trackEnd); idleTrackSet = true; }
                }
                return front.setup() ? startOnSetup : idle;
            case State::Live: {
                const double target = t + dt * timeScale;
                std::sort(pending.begin(), pending.end(), [](const KeyEvent& a, const KeyEvent& b) { return a.t < b.t; });
                live->advance(target, pending, cpuPerFrame);
                if (!live->setup()) setTrackEnd(live->trackEnd(), live->extraRun(), live->airTrack());
                t = std::min(target, live->time());      // if the engine falls behind, time slows rather than jumps
                if (live->done()) {
                    // (by the clock of the picture: the time of the pass stops here)
                    resultAt = std::max(0.0, resultAt) + dt;
                    if (resultAt > (live->outcome().crashed ? 0.5 : 0.8)) {
                        lastTimeline = live->timeline();
                        lastOutcome = live->outcome();
                        judgeFinalPosture(lastTimeline, lastOutcome);
                        state = State::Result;
                        front.passOver({lastTimeline, lastOutcome, live->trackEnd(), live->extraRun(), 1, live->airTrack(), renderer.layout.setup, renderer.layout.setupX}, true);
                    }
                }
                return live->timeline().at(t);
            }
            case State::Result:
                return lastTimeline.at(lastTimeline.t1());
            case State::DemoWait:
                if (demo->ready()) {
                    lastTimeline = demo->timeline();
                    lastOutcome = demo->outcome();
                    lastLabel = "Demo: " + demo->label;
                    state = State::DemoPlay;
                    setTrackEnd(takeoffEdge(lastTimeline));
                    t = lastTimeline.t0();
                    fade = 1.0;
                }
                return idle;
            case State::DemoPlay:
            case State::Replay: {
                t += dt * timeScale;
                if (t > lastTimeline.t1() + 1.0) { state = State::Result; timeScale = 1.0; front.passOver({lastTimeline, lastOutcome, renderer.layout.trackEnd, 0, 1, false, renderer.layout.setup, renderer.layout.setupX}, false); }
                return lastTimeline.at(t);
            }
            case State::Walk: break;
        }
        return idle;
    }

    // what the salto keys give in this build (big skills switch on as the engine gets them)
    static std::string saltoHelp() {
        const std::string t = [] {
            const bool hsDown = std::getenv("TUMBLE_HANDSPRING_UP") == nullptr;
            std::string t = LiveRun::flyControls()
                ? std::string(!hsDown ? "Space = take off into a salto (Space+Up = handspring)." : "Space = take off into a salto, " + controls::name(controls::Act::Handspring) + " = back handspring.") +
                      "  In the air: nothing = layout, hold Left = tuck, Up = tight straight (more flips), Left+Down = pike, Shift = twist, add it to a shape (Left+Shift = twisting tuck, Up+Shift = twisting straight); the last key let go = kick out.  Whips run by themselves"
                : std::string("Salto with Space: nothing = straight, Left = tuck, Left+Down = pike, Shift = twisting.  Hold 2 = double (2+Shift = full-full), 3 = triple back, 3+Shift = Miller");
            return t;
        }();
        return controls::text(t);
    }

    // the keys of a pass, in as many lines as the width of the window needs
    std::vector<std::string> keyList(float s) const {
        using controls::Act;
        auto n = [](Act a) { return controls::name(a); };
        const std::string help[] = {
            controls::text(freePlayAvailable() ? (LiveRun::flyControls() ? (std::getenv("TUMBLE_HANDSPRING_UP") ? std::string("Space: start the run, Space again = round-off. Whips run by themselves; Space before a landing = salto, Space + Up = handspring") : "Space: start the run, Space again = round-off. Whips run by themselves; Space before a landing = salto, " + n(Act::Handspring) + " = back handspring") : std::string("Space: start the run, Space again = round-off. Then Space on each landing picks the next: Down = whip, Up = handspring, no Space = land"))
                                : std::string("Space starts the pass: run-up, round-off, back handspring, salto.")),
            saltoHelp(),
            controls::text("In the air: hold Shift = twist, let go = open on the next turn (counter top right).  ") + n(Act::Difficulty) + ": Easy, Medium or Hard",
            "F1-F5: watch demo   " + n(Act::Replay) + ": replay slow   " + n(Act::Slow) + ": slow motion   " + n(Act::Camera) + ": camera   " + n(Act::Reset) + ": reset   " + n(Act::ShowKeys) + ": show keys   " + n(Act::Help) + ": hide help   " + n(Act::Screenshot) + ": screenshot   Settings: your own keys"};
        std::vector<std::string> lines;
        for (const auto& h : help)
            for (auto& l : hud.wrap(h, hud.width() - 24.f, 9 * s, Hud::Face::Body)) lines.push_back(std::move(l));   // 9: text() at a scale of 0.9
        return lines;
    }

    // speed meter (bottom left): horizontal speed now, the gain or loss at
    // the last takeoff, and the distance left to the landing mat
    void drawSpeed(int W, float s, float low, double vNow, double dv, bool over = false) {
        (void)W;
        const float bw = 220 * s / 2, bh = 10 * s / 2, bx = 18 * s / 2 + 6, by = low - 40 * s;
        const double v = std::max(0.0, vNow);
        hud.panel(bx - 4, by - 16 * s / 2 - 4, bw + 8, bh + 16 * s / 2 + 8, 0.02f, 0.03f, 0.06f, 0.45f);
        hud.panel(bx, by, float(bw * std::min(1.0, v / 7.5)), bh, 0.3f, 0.85f, 1.0f, 0.9f);
        char sp[64];
        std::snprintf(sp, sizeof sp, "SPEED %.1f m/s", v);
        hud.text(bx, by - 14 * s / 2, sp, s * 0.9f, 0.85f, 0.95f, 1.0f);
        if (std::fabs(dv) >= 0.05) {
            char d[32];
            std::snprintf(d, sizeof d, "%+.1f", dv);
            hud.text(bx + hud.textWidth(sp, s * 0.9f) + 8 * s, by - 14 * s / 2, d, s * 1.1f, dv > 0 ? 0.4f : 1.0f, dv > 0 ? 1.0f : 0.45f, dv > 0 ? 0.5f : 0.4f);
        }
        double toMat = renderer.layout.trackEnd - shown.com.x;
        const std::string bed = nextBed(&toMat), what = bed.empty() ? "MAT" : bed;   // a trampoline comes before the mat
        if (toMat > -0.5 && !(over && toMat > 0.3)) {   // after the pass ended off the mat: no distance
            char m[48];
            std::snprintf(m, sizeof m, toMat > 0.3 ? "%s IN %.0f m" : "ON THE %s", what.c_str(), toMat);
            const float mw = hud.textWidth(m, s * 0.9f);
            hud.panel(bx + bw - mw - 4, by + bh + 2 * s, mw + 8, 10 * s, 0.02f, 0.03f, 0.06f, 0.45f);
            hud.text(bx + bw - mw, by + bh + 4 * s, m, s * 0.9f, toMat < 4 ? 1.0f : 0.8f, toMat < 4 ? 0.85f : 0.85f, toMat < 4 ? 0.3f : 0.9f);
        }
    }

    // Freestyle: the trampoline ahead of him and how far it is ("" = none before the mat).
    std::string nextBed(double* metres) const {
        const auto& set = renderer.layout.setup;
        if (!set) return "";
        const double x = shown.com.x - renderer.layout.setupX;
        for (int i = 0; i < int(set->pieces.size()); ++i) {
            const tumble::PieceKind k = set->pieces[size_t(i)].kind;
            if ((k != tumble::PieceKind::MiniTramp && k != tumble::PieceKind::DoubleMini) || set->start(i) < x) continue;
            *metres = set->start(i) - x;
            return k == tumble::PieceKind::MiniTramp ? "MINI-TRAMP" : "DOUBLE MINI";
        }
        return "";
    }
    void drawHud() {
        const int W = renderer.width(), H = renderer.height();
        const float s = std::max(1.5f, H / 450.f);
        hud.begin(W, H);
        if (fade > 0) hud.panel(0, 0, float(W), float(H), 0, 0, 0, float(fade));
        // top-left status
        std::string title, line2;
        switch (state) {
            case State::Idle:
                title = "Ready";
                line2 = "Hold the salto keys and press Space: run-up, round-off, back handspring, salto";
                if (planner && planner->planned() < planner->total())
                    line2 += "   (planning passes " + std::to_string(planner->planned()) + "/" + std::to_string(planner->total()) + ")";
                break;
            case State::Live: title = lastLabel; line2 = live ? live->phaseLabel() + (LiveRun::level() == 0 ? "   [Easy]" : LiveRun::level() == 1 ? "   [Medium]" : "   [Hard]") : ""; break;
            case State::Result: title = lastLabel; break;
            case State::DemoWait: title = "Simulating demo..."; line2 = demo ? "simulated " + std::to_string(int(demo->progress() * 1000) / 1000.0).substr(0, 4) + " s" : ""; break;
            case State::DemoPlay: title = lastLabel; break;
            case State::Replay: title = "Replay  " + lastLabel; break;
            case State::Walk: break;
        }
        if (state != State::Live) {   // in a pass the menu has said which mode it is
            hud.panel(16 * s / 2, 16 * s / 2, std::max(hud.textWidth(title, s * 1.4f), hud.textWidth(line2, s)) + 20 * s / 2, 34 * s, 0.02f, 0.03f, 0.06f, 0.55f);
            hud.text(18 * s / 2 + 6, 18 * s / 2 + 6, title, s * 1.4f, 1, 1, 1);
            hud.text(18 * s / 2 + 6, 18 * s / 2 + 6 + 14 * s, line2, s, 0.75f, 0.85f, 1.0f);
        }
        if (state == State::Live && live) {
            std::string shape = live->tucked() ? "TUCK" : "";
            if (live->twisting()) shape += shape.empty() ? "TWIST" : " + TWIST";
            if (!shape.empty()) hud.text(18 * s / 2 + 6, 18 * s / 2 + 6 + 26 * s, shape, s * 1.2f, 1.0f, 0.85f, 0.3f);
        }
        if (state == State::Live && live) {
            // element strip: done (white), current (yellow), chosen next (cyan)
            const auto& el = live->elements();
            const int cur = live->currentElement();
            // free play: the last 10 (the pass runs until the end mat)
            const int first = live->isFreePlay() ? std::max(0, int(el.size()) + 1 - 10) : 0;
            const int slots = live->isFreePlay() ? std::min(10, int(el.size()) + 1) : int(el.size());
            float x = 18 * s / 2 + 6, y = 18 * s / 2 + 6;
            const PassOutcome lo = live->isFreePlay() ? live->outcome() : PassOutcome{};
            // a landed skill by what it became (a salto decided in the air is "Salto" until then)
            auto nameOf = [&](int i) -> std::string {
                if (i >= int(el.size())) return "-";
                if (i < cur && i < int(lo.elements.size()) && !lo.elements[i].name.empty()) return lo.elements[i].name;
                return pretty(el[i]);
            };
            float sw = 0;
            for (int i = first; i < first + slots; ++i) sw = std::max(sw, hud.textWidth("8 " + nameOf(i) + "  Perfect", s * 0.9f));
            hud.panel(16 * s / 2, y - 5 * s, sw + 20 * s / 2, slots * 10 * s + 6 * s, 0.02f, 0.03f, 0.06f, 0.72f);
            for (int i = first; i < first + slots; ++i) {
                std::string nm = nameOf(i);
                if (i < int(lo.elements.size()) && !lo.elements[i].timing.empty() && lo.elements[i].timing != "Auto") nm += "  " + lo.elements[i].timing;
                float r = 0.5f, g = 0.5f, b = 0.55f;
                if (i < int(el.size())) {
                    if (i < cur) { r = g = b = 0.95f; }
                    else if (i == cur) { r = 1.0f; g = 0.85f; b = 0.3f; }
                    else { r = 0.45f; g = 0.85f; b = 1.0f; }
                }
                hud.text(x, y, std::to_string(i + 1) + " " + nm, s * 0.9f, r, g, b);
                y += 10 * s;
            }
        }
        const std::vector<std::string> help = showHelp ? keyList(s) : std::vector<std::string>{};
        const float low = showHelp ? H - help.size() * 11 * s - 18 : float(H);   // the play cues stay above the help text
        if (state == State::Live && live && live->isFreePlay() && !live->frontFirst() && t < 0) {
            // run-up: Space asks for the round-off
            const bool asked = live->roundOffAsked();
            const std::string cue = asked ? "ROUND-OFF" : (controls::changed() ? controls::name(controls::Act::TakeOff) : "SPACE") + ": ROUND-OFF";
            const float cs = 1.2f * s, cw = hud.textWidth(cue, cs), cx = (W - cw) / 2, cy = low - 24 * s;
            hud.panel(cx - 6 * s, cy - 5 * s, cw + 12 * s, 19 * s, 0.02f, 0.03f, 0.06f, 0.55f);
            hud.text(cx, cy, cue, cs, asked ? 0.4f : 1.0f, asked ? 1.0f : 1.0f, asked ? 0.5f : 1.0f);
        }
        if (state == State::Live && live && live->isFreePlay() && (t >= 0 || (live->frontFirst() && t > -0.8))) {
            double at = -1;
            const double dv = live->speedChange(&at);
            const bool ending = live->passOver() || live->currentElement() >= int(live->elements().size()) || live->elements()[live->currentElement()] == tumble::SkillId::Landing;
            if (!ending) drawSpeed(W, s, low, live->speed(), at >= 0 && live->time() - at < 1.5 ? dv : 0.0, false);
            // end with a salto: a hint while the last whips run towards the mat
            // and nothing big is picked yet (a pass ending in whips costs 2.0)
            // (a lesson has its own cues)
            if (live->isFreePlay() && !live->passOver() && !front.inLesson()) {
                const auto& pe = live->elements();
                const int c = live->currentElement();
                double toMat = renderer.layout.trackEnd - shown.com.x;
                const std::string bed = nextBed(&toMat);
                const bool whipNow = c >= 1 && c < int(pe.size()) && pe[c] == tumble::SkillId::Whip;
                const bool saltoNext = c + 1 < int(pe.size()) && pe[c + 1] != tumble::SkillId::Whip && pe[c + 1] != tumble::SkillId::BackHandspring && pe[c + 1] != tumble::SkillId::Landing;
                const bool toBedNext = whipNow && live->landsOnBed() && live->time() - live->lastGradeAt() > 0.7;   // (not pressed yet)
                if (toBedNext || (whipNow && !saltoNext && bed.empty() && toMat > 3.5 && toMat < 13.0)) {   // the last ~3 whips
                    const std::string h = controls::text(toBedNext ? "ON THE BED: Space" : "LAST SALTO: Space");
                    const float hw = hud.textWidth(h, s * 1.4f), hy = H * 0.26f;   // above him, clear of hips and hands
                    hud.panel((W - hw) / 2 - 8 * s, hy - 5 * s, hw + 16 * s, 22 * s, 0.25f, 0.18f, 0.03f, 0.65f);
                    hud.text((W - hw) / 2, hy, h, s * 1.4f, 1.0f, 0.85f, 0.35f);
                }
            }
            const float bh = 10 * s / 2;
            // punch cue (bottom centre): fills as the next contact comes; green
            // in the Perfect window (0.10 s before touchdown until takeoff)
            const bool toBed = live->frontFirst() && live->currentElement() == 0 && t < 0.1;   // out of the run onto the trampoline
            const double ttd = toBed ? std::max(0.0, -t) : live->inContactNow() ? 0.0 : live->timeToTouchdown();
            const bool perfect = ttd <= 0.10;
            const double fill = std::clamp(1.0 - ttd / 0.6, 0.0, 1.0);
            const float cw = 160 * s / 2, cx = (W - cw) / 2, cy = low - 34 * s;
            if (!ending) hud.panel(cx - 4, cy - 4, cw + 8, bh + 8, 0.02f, 0.03f, 0.06f, 0.45f);
            if (!ending) hud.panel(cx, cy, float(cw * fill), bh, perfect ? 0.3f : 0.9f, perfect ? 1.0f : 0.8f, perfect ? 0.4f : 0.3f, 0.9f);
            const auto& el = live->elements();
            const int cur = live->currentElement();
            const bool snap = cur >= 1 && cur < int(el.size()) && (el[cur] == tumble::SkillId::Whip || el[cur] == tumble::SkillId::BackHandspring);
            const std::string cue = toBed ? (controls::changed() ? controls::name(controls::Act::TakeOff) : "SPACE") : snap ? "SNAP" : "PUNCH";
            const bool graded = !live->lastGrade().empty() && live->time() - live->lastGradeAt() < 0.6;   // (its text stands in the same place)
            if (!ending && !graded) hud.text((W - hud.textWidth(cue, s)) / 2, cy - 14 * s, cue, s, perfect ? 0.4f : 0.9f, perfect ? 1.0f : 0.9f, perfect ? 0.5f : 0.9f);
            // instant grade of the last press
            if (graded) {
                const std::string& g = live->lastGrade();
                const float gr = g == "Perfect" ? 0.4f : g == "Good" ? 1.0f : 1.0f, gg = g == "Perfect" ? 1.0f : g == "Good" ? 1.0f : 0.5f, gb = g == "Perfect" ? 0.5f : g == "Good" ? 1.0f : 0.4f;
                const float gw = hud.textWidth(g, s * 1.6f);
                hud.panel((W - gw) / 2 - 8 * s, cy - 26 * s, gw + 16 * s, 26 * s, 0.02f, 0.03f, 0.06f, 0.55f);
                hud.text((W - gw) / 2, cy - 40 * s / 2, g, s * 1.6f, gr, gg, gb);
            }
        }
        // twist counter (top right): half turns done; yellow
        // while Shift holds the arms in, white with the landing amount after
        if (shown.twist >= 0 && state != State::Idle && shown.airSom < 0) {
            const float cs = 2.2f * s;
            std::string txt = "TWIST " + turnsText(shown.twist, 0.4);   // the measured turn lags the body: a half is shown 0.1 turn early
            if (shown.twistTarget > 0.25) txt += "  -> " + turnsText(shown.twistTarget);
            const float cw = std::max(hud.textWidth(txt, cs), hud.textWidth("TWIST 2 1/2  -> 3", cs)), cx = W - cw - 24 * s, cy = 40 * s;   // fixed width: the box doesn't jump as the count grows   // top right, clear of the gymnast
            hud.panel(cx - 8 * s, cy - 6 * s, cw + 16 * s, 24 * s, 0.02f, 0.03f, 0.06f, 0.5f);
            if (shown.twistHeld) hud.text(cx, cy, txt, cs, 1.0f, 0.85f, 0.3f);
            else hud.text(cx, cy, txt, cs, 0.9f, 0.95f, 1.0f);
        }
        // fly controls: somersaults so far, what letting go now lands, and the
        // moment to kick out
        if (state != State::Idle && shown.airSom >= 0) {
            struct { double som, toBest; } a{shown.airSom, shown.airToBest};
            {
                // one panel for the whole salto: somersaults and twists side by
                // side (a full-in reads as SALTO 1/2  TWIST 1), and below it what
                // letting go now lands
                const float cs = 1.8f * s, cs2 = 1.3f * s;
                const bool falls = shown.airLands == -2;
                const bool tw = shown.twist >= 0;
                std::string top = "SALTO " + turnsText(a.som, 0.4);   // the measured turn lags the body, as the twist count
                if (tw) top += "   TWIST " + turnsText(shown.twist, 0.4);
                std::string lands = falls ? std::string("fall") : displayName(SkillId(shown.airLands));
                if (!falls && !shown.airName.empty()) lands = shown.airName;   // the engine's name (triple full, Killer, ...)
                else if (!falls && tw) {
                    const double T = shown.twistTarget > 0.25 ? shown.twistTarget : std::round(shown.twist * 2) / 2;
                    const int n = skillSomersaults(SkillId(shown.airLands));
                    lands = std::string(n >= 4 ? "Quadruple" : n == 3 ? "Triple" : n == 2 ? "Double" : "Single") + " salto, " + turnsText(T) + " twist";
                }
                if (!falls) lands += shown.airCame < 0 ? " (short)" : shown.airCame > 0 ? " (over)" : "";
                const std::string bot = "-> " + lands;
                const float cw = std::max({hud.textWidth(top, cs), hud.textWidth(bot, cs2), hud.textWidth("SALTO 2 1/2   TWIST 2 1/2", cs)});
                const float cx = W - cw - 24 * s, cy = 84 * s;   // below the grade flash
                hud.panel(cx - 8 * s, cy - 6 * s, cw + 16 * s, 40 * s, 0.02f, 0.03f, 0.06f, 0.55f);
                if (shown.twistHeld) hud.text(cx, cy, top, cs, 1.0f, 0.85f, 0.3f);
                else hud.text(cx, cy, top, cs, 0.9f, 0.95f, 1.0f);
                if (falls) hud.text(cx, cy + 20 * s, bot, cs2, 1.0f, 0.45f, 0.4f);
                else hud.text(cx, cy + 20 * s, bot, cs2, 0.75f, 0.85f, 0.95f);
                // Kick-out cue, built to be anticipated (like a rhythm game's
                // approach marker), not reacted to: a bar shrinks from both
                // sides and closes exactly at the best moment. Green = the
                // clean window (engine: 0.07 s early to 0.09 s late), with the
                // middle tick on the best moment. Measured by scripted play
                // (controls thread, 2026-12-23): the old cue emptied its bar
                // 0.09 s early and turned green then, so aiming at the empty
                // bar came down short and reacting to green (~0.2 s) came over;
                // both landed clean only a fifth to a third of the time, against
                // about three quarters when aiming at the real moment.
                // TUMBLE_OLD_KICK_CUE=1 = the old cue.
                static const bool oldCue = std::getenv("TUMBLE_OLD_KICK_CUE") != nullptr;
                // Elite: no cue, he is timed from his body (TUMBLE_ELITE_CUE=1 shows it)
                static const bool eliteCue = std::getenv("TUMBLE_ELITE_CUE") != nullptr;
                if (!oldCue && front.kickOutBar() && (!opt.elite || eliteCue || front.showsBar()) && !shown.twistHeld && a.som > 0.6 && a.toBest > -0.09 && a.toBest < 0.45) {
                    const std::string go = "KICK OUT";
                    const bool now = a.toBest < 0.07;   // inside the clean window
                    const float gw = hud.textWidth(go, s * 1.8f), gy = H * 0.72f, bw = std::max(gw, 160 * s), bx = (W - bw) / 2;
                    hud.panel((W - gw) / 2 - 8 * s, gy - 6 * s, gw + 16 * s, 28 * s, now ? 0.05f : 0.25f, now ? 0.25f : 0.2f, 0.05f, 0.7f);
                    hud.text((W - gw) / 2, gy, go, s * 1.8f, now ? 0.5f : 1.0f, 1.0f, now ? 0.5f : 0.4f);
                    const float by = gy + 26 * s, bh = 8 * s;
                    hud.panel(bx - 3 * s, by - 3 * s, bw + 6 * s, bh + 6 * s, 0.02f, 0.03f, 0.06f, 0.7f);   // dark backing, readable over the crowd
                    hud.panel(bx, by, bw, bh, 0.15f, 0.15f, 0.18f, 0.8f);                // track
                    hud.panel(W / 2 - 2 * s, by - 6 * s, 4 * s, bh + 12 * s, 1, 1, 1, 0.95f);   // the moment
                    const float half = 0.5f * bw * float(std::clamp(a.toBest / 0.45, 0.0, 1.0));
                    if (half > 2 * s) {   // closing in from both sides: tall brackets
                        hud.panel(W / 2 - half - 6 * s, by - 5 * s, 6 * s, bh + 10 * s, 1.0f, 0.9f, 0.35f, 1.0f);
                        hud.panel(W / 2 + half, by - 5 * s, 6 * s, bh + 10 * s, 1.0f, 0.9f, 0.35f, 1.0f);
                    } else {               // they meet: a short green flash over the bar
                        hud.panel(bx - 3 * s, by - 8 * s, bw + 6 * s, bh + 16 * s, 0.3f, 1.0f, 0.45f, 0.55f);
                    }
                } else if (oldCue && a.som > 0.6 && a.toBest > -0.07 && a.toBest < 0.30) {
                    const std::string go = "KICK OUT";
                    const bool now = a.toBest < 0.09;
                    const float gw = hud.textWidth(go, s * 1.8f), gy = H * 0.72f;
                    hud.panel((W - gw) / 2 - 8 * s, gy - 6 * s, gw + 16 * s, 28 * s, now ? 0.05f : 0.25f, now ? 0.25f : 0.2f, 0.05f, 0.7f);
                    hud.text((W - gw) / 2, gy, go, s * 1.8f, now ? 0.5f : 1.0f, 1.0f, now ? 0.5f : 0.4f);
                    if (!now) hud.panel((W - gw) / 2, gy + 20 * s, gw * float((a.toBest - 0.09) / 0.21), 3 * s, 1.0f, 0.9f, 0.4f, 0.9f);
                }
            }
        }
        // videos and replays: the grade flashed at each press
        if ((state == State::DemoPlay || state == State::Replay) && !lastTimeline.flashes.empty()) {
            const std::string* g = nullptr;
            for (auto& f : lastTimeline.flashes) if (f.first <= t && t - f.first < 0.6) g = &f.second;
            if (g) {
                const bool p = *g == "Perfect", gd = *g == "Good";
                const float fs = s * 1.6f, fy = 48 * s, fw = hud.textWidth(*g, fs);
                hud.panel((W - fw) / 2 - 8 * s, fy - 6 * s, fw + 16 * s, 26 * s, 0.02f, 0.03f, 0.06f, 0.55f);
                hud.text((W - hud.textWidth(*g, fs)) / 2, fy, *g, fs, p ? 0.4f : 1.0f, p ? 1.0f : gd ? 1.0f : 0.5f, p ? 0.5f : gd ? 1.0f : 0.4f);
            }
        }
        // videos and replays: the element strip and speed meter from the finished pass
        if ((state == State::DemoPlay || state == State::Replay) && !lastOutcome.elements.empty() && t <= lastTimeline.t1() + 0.3) {
            const auto& el = lastOutcome.elements;
            int cur = -1;
            for (int i = 0; i < int(el.size()); ++i) if (el[i].tTakeoff > 0 && el[i].tTakeoff - 0.15 <= t) cur = i;
            const int first = std::max(0, cur + 1 - 9), last = std::min(int(el.size()), first + 10);
            float x = 18 * s / 2 + 6, y = 18 * s / 2 + 6 + 40 * s;
            float sw = 0;
            for (int i = first; i < last; ++i) sw = std::max(sw, hud.textWidth("88 " + el[i].name + "  Perfect", s * 0.9f));
            if (t < lastTimeline.t1() - 0.6) {
                hud.panel(16 * s / 2, y - 5 * s, sw + 20 * s / 2, (last - first) * 10 * s + 6 * s, 0.02f, 0.03f, 0.06f, 0.72f);
                for (int i = first; i < last; ++i) {
                    const bool done = i < cur, now = i == cur;
                    const bool flying = now && t < el[i].tTakeoff + el[i].flight && el[i].somersault > 0.8;   // a salto in the air: named once he lands
                    std::string nm = std::to_string(i + 1) + " " + (flying ? std::string("Salto") : i <= cur ? el[i].name : std::string("-"));
                    if (i <= cur && !el[i].timing.empty() && el[i].timing != "Auto") nm += "  " + el[i].timing;
                    hud.text(x, y, nm, s * 0.9f, done ? 0.95f : now ? 1.0f : 0.5f, done ? 0.95f : now ? 0.85f : 0.5f, done ? 0.95f : now ? 0.3f : 0.55f);
                    y += 10 * s;
                }
            }
            // speed change of the element in the air now (from its own takeoff on)
            int air = -1;
            for (int i = 0; i < int(el.size()); ++i) if (el[i].tTakeoff > 0 && el[i].tTakeoff <= t) air = i;
            double dv = 0;
            if (air >= 1 && t - el[air].tTakeoff < 1.5 && el[air - 1].tTakeoff > 0) dv = el[air].vx - el[air - 1].vx;
            if (t >= 0) {
                const auto& le = lastOutcome.elements.back();
                // the speed that counts, as in live play: a whip covers the ground more slowly than
                // that, on the air track by a third. On the floor from the one to the next
                double v = shown.vcom.x;
                if (air >= 0) {
                    const double down = el[air].tTakeoff + el[air].flight;
                    if (t <= down) v = el[air].vx;
                    else if (air + 1 < int(el.size()) && el[air + 1].tTakeoff > down) v = el[air].vx + (el[air + 1].vx - el[air].vx) * (t - down) / (el[air + 1].tTakeoff - down);
                }
                drawSpeed(W, s, low, v, dv, le.tTakeoff > 0 && t >= le.tTakeoff + le.flight);
            }
        }
        if (timeScale < 1.0 && state != State::Idle) hud.text(W - hud.textWidth("SLOW 0.4x", s * 1.2f) - 20, 20, timeScale < 0.39 ? "SLOW 0.35x" : "SLOW 0.4x", s * 1.2f, 1, 0.8f, 0.3f);
        // result panel
        if ((state == State::Result || state == State::DemoPlay || state == State::Replay) && !lastOutcome.elements.empty() &&
            (state == State::Result || t > lastTimeline.t1() - 0.6)) {
            std::vector<std::string> lines;
            // "Auto" = the whip took off by itself: no press, so nothing to grade
            const auto grade = [](const ElementResult& e) { return e.timing == "Auto" ? std::string() : e.timing; };
            for (const auto& e : lastOutcome.elements) {
                char b[200];
                // compact: name, rotation (and twist), height, grade - the panel must stay clear of the gymnast
                if (std::fabs(e.twist) >= 0.25)
                    std::snprintf(b, sizeof b, "%-20s %.1f/%.1f  %.2f m  %s", e.name.c_str(), e.somersault, std::fabs(e.twist), e.peakCom, grade(e).c_str());
                else
                    std::snprintf(b, sizeof b, "%-20s %.1f      %.2f m  %s", e.name.c_str(), e.somersault, e.peakCom, grade(e).c_str());
                lines.push_back(b);
            }
            std::string verdict = lastOutcome.crashed ? "Fall: " + lastOutcome.reason : (lastOutcome.stuck ? "Stuck landing" : lastOutcome.hands ? "Landed (hands on the mat)" : "Landed (step)");
            lines.push_back(verdict);
            if (!lastOutcome.note.empty()) lines.push_back(lastOutcome.note);
            // final skill: height and length, and why
            for (int i = int(lastOutcome.elements.size()) - 1; i >= 0; --i) {
                const auto& e = lastOutcome.elements[i];
                if (e.name.find("Whip") != std::string::npos || e.name.find("handspring") != std::string::npos || e.name == "Round-off") continue;
                char b[200];
                // what happened, in the player's terms (thresholds: double back reference ~1.9 m high)
                std::string why;
                if (!grade(e).empty()) why = (e.timing == "Perfect" ? "on-beat snap" : e.timing == "Good" ? "slightly early snap" : e.timing == "Late" ? "late snap" : "early snap");
                // speed in = what the element before carried into the last contact
                const double vin = i > 0 ? lastOutcome.elements[i - 1].vx : e.vx;
                why += std::string(why.empty() ? "" : ", ") + (vin >= 4.4 ? "fast in" : "slow in");
                why += std::string(" -> ") + (e.peakCom >= 2.0 ? "high" : "lower") + (e.distance >= 3.2 ? " and long" : "");
                std::snprintf(b, sizeof b, "%s: %.2f m high, %.2f m long", e.name.c_str(), e.peakCom, e.distance);
                lines.push_back(b);
                std::snprintf(b, sizeof b, "speed in %.1f m/s: %s", vin, why.c_str());
                lines.push_back(b);
                break;
            }
            {
                int graded = 0;
                for (const auto& e : lastOutcome.elements) graded += !grade(e).empty();
                if (graded) lines.push_back("Timing " + std::to_string(lastOutcome.timingScore) + " / " + std::to_string(2 * graded));
            }
            float wmax = 0;
            const float ts = s * 0.9f;   // smaller, at the left: the gymnast stands in the middle
            for (auto& l : lines) wmax = std::max(wmax, hud.textWidth(l, ts));
            const float ph = (lines.size() * 12 + 10) * ts;
            const float px = 10 * s, py = 44 * s;   // top left, below the status box: keeps the gymnast and the landing visible
            hud.panel(px, py, wmax + 20 * ts, ph, 0.02f, 0.03f, 0.06f, 0.6f);
            for (size_t i = 0; i < lines.size(); ++i) {
                const bool last = i == lastOutcome.elements.size();   // verdict line
                const bool note = i > lastOutcome.elements.size();
                const float g = last ? (lastOutcome.crashed ? 0.45f : 1.0f) : (note ? 0.8f : 1.0f);
                hud.text(px + 10 * ts, py + 6 * ts + i * 12 * ts, lines[i], ts, last && lastOutcome.crashed ? 1.f : (last ? 0.5f : 1.f), g,
                         last && !lastOutcome.crashed ? 0.6f : (last ? 0.4f : (note ? 0.35f : 1.f)));
            }
        }
        // K: the keys held right now, lit, in the layout of the hands (left
        // hand: Shift and Space; right hand: the arrows). Shows what the
        // keyboard actually reports, so a combination it drops shows at once.
        if (showKeys) {
            const float ks = 1.3f * s, kh = 22 * s, gap = 6 * s, y0 = low - 2 * kh - 3 * gap;
            auto cap = [&](float x, float y, float w, const char* label, bool on) {
                hud.panel(x, y, w, kh, on ? 0.95f : 0.08f, on ? 0.8f : 0.09f, on ? 0.25f : 0.11f, on ? 0.95f : 0.6f);
                hud.text(x + (w - hud.textWidth(label, ks)) / 2, y + 4 * s, label, ks, on ? 0.05f : 0.8f, on ? 0.05f : 0.85f, on ? 0.05f : 0.9f);
            };
            const float u = 46 * s, x0 = W - (7.8f * u + 6 * gap) - 24 * s;   // bottom right, clear of the cues and the speed meter
            using controls::Act;
            auto c = [](Act a) { return controls::name(a); };
            cap(x0, y0 + kh + gap, 1.6f * u, c(Act::Twist).c_str(), held(Act::Twist));
            cap(x0 + 1.6f * u + gap, y0 + kh + gap, 3.2f * u, c(Act::TakeOff).c_str(), held(Act::TakeOff));
            const float ax = x0 + 4.8f * u + 4 * gap;
            cap(ax + u + gap, y0, u, c(Act::Straight).c_str(), held(Act::Straight));
            cap(ax, y0 + kh + gap, u, c(Act::Tuck).c_str(), held(Act::Tuck));
            cap(ax + u + gap, y0 + kh + gap, u, c(Act::Pike).c_str(), held(Act::Pike));
            cap(ax + 2 * (u + gap), y0 + kh + gap, u, c(Act::Handspring).c_str(), held(Act::Handspring));
        }
        if (showHelp) {
            float y = low + 6;
            float wmax = 0;
            for (const auto& h : help) wmax = std::max(wmax, hud.textWidth(h, s * 0.9f));
            hud.panel(0, y - 6, float(W), float(H) - y + 6, 0.f, 0.f, 0.f, 0.45f);
            for (const auto& h : help) { hud.text((W - wmax) / 2, y, h, s * 0.9f, 0.85f, 0.88f, 0.92f); y += 11 * s; }
        }
        if (!toast.empty() && glfwGetTime() < toastUntil) {
            const float tw = hud.textWidth(toast, s * 1.2f), ty = front.inLesson() || front.inContest() ? H * 0.14f : 20;   // below the cue of a lesson, or the score to reach
            hud.panel((W - tw) / 2 - 10, ty, tw + 20, 20 * s, 0, 0, 0, 0.5f);
            hud.text((W - tw) / 2, ty + 6, toast, s * 1.2f, 1, 1, 1);
        }
        hud.end();
    }
};

App* gApp = nullptr;
// A letter is the key it is printed on (on a German keyboard Y and Z have changed places), any other key goes by its place.
int printedKey(int key, int scancode) {
    const char* n = glfwGetKeyName(key, scancode);
    const int c = n && n[0] && !n[1] ? std::toupper((unsigned char)n[0]) : 0;
    return c >= 'A' && c <= 'Z' ? GLFW_KEY_A + (c - 'A') : key;
}
void keyCb(GLFWwindow*, int key, int scancode, int action, int mods) { if (gApp) gApp->onKey(printedKey(key, scancode), action, mods); }
void charCb(GLFWwindow*, unsigned int c) { if (gApp) gApp->front.text(c); }
void mouseCb(GLFWwindow* w, double x, double y) {
    if (!gApp) return;
    int ww, wh, fw, fh;
    glfwGetWindowSize(w, &ww, &wh);
    glfwGetFramebufferSize(w, &fw, &fh);
    if (gApp->turnsView && gApp->state == State::Walk) gApp->walkCam.turn(-(x - gApp->mouseX) * 0.005, (y - gApp->mouseY) * 0.004);
    gApp->mouseX = x; gApp->mouseY = y;
    if (ww > 0 && wh > 0) gApp->front.mouseMove(float(x * fw / ww), float(y * fh / wh));
}
void clickCb(GLFWwindow*, int button, int action, int) {
    if (gApp && button == GLFW_MOUSE_BUTTON_RIGHT) gApp->turnsView = action == GLFW_PRESS;
    if (gApp && button == GLFW_MOUSE_BUTTON_RIGHT) gApp->front.mouseTurn(action == GLFW_PRESS);
    if (!gApp || button != GLFW_MOUSE_BUTTON_LEFT) return;
    if (action == GLFW_PRESS) gApp->front.mouseClick();
    else gApp->front.mouseRelease();
}
void scrollCb(GLFWwindow*, double, double dy) {
    if (!gApp || gApp->front.scroll(dy) || gApp->front.showing()) return;
    gApp->cam.zoomBy(-float(dy));
    gApp->front.keepCamera(gApp->cam.mode, gApp->cam.zoom, false);
}
void focusCb(GLFWwindow*, int focused) { platform::shiftShortcuts(!focused); }
void sizeCb(GLFWwindow*, int w, int h) { if (gApp && w > 0 && h > 0) gApp->renderer.resize(w, h); }

std::vector<KeyEvent> parseScript(const std::string& s) {
    std::vector<KeyEvent> ev;
    std::istringstream is(s);
    std::string item;
    static const std::map<std::string, Key> km = {{"left", Key::Left}, {"down", Key::Down}, {"shift", Key::Shift}, {"up", Key::Up}, {"space", Key::Space}, {"hs", Key::Handspring}};
    while (std::getline(is, item, ',')) {
        double t; char k[64]; int d;
        if (std::sscanf(item.c_str(), "%lf:%63[^:]:%d", &t, k, &d) != 3) continue;
        const std::string ks = k;
        if (ks.rfind("space", 0) == 0 && ks.size() > 5) {
            // free play: "space+ctrl+left" = Space with those keys held
            auto has = [&](const char* m) { return ks.find(m) != std::string::npos; };
            ev.push_back({Key::Space, d != 0, t, int(chooseFly(has("+up"), has("+down"), has("+left"), has("+shift"), has("+3") ? 3 : (has("+2") || has("+ctrl")) ? 2 : 1))});
        } else if (ks == "space") ev.push_back({Key::Space, d != 0, t, int(chooseFly(false, false, false, false, 1))});
        else if (km.count(ks)) ev.push_back({km.at(ks), d != 0, t});
    }
    return ev;
}

// A camera path for captures: one key per line, interpolated in between.
struct CameraKey { double t; Camera c; };
std::vector<CameraKey> loadCameraPath(const std::string& path) {
    std::vector<CameraKey> v;
    std::ifstream f(path);
    CameraKey k;
    while (f >> k.t >> k.c.eye.x >> k.c.eye.y >> k.c.eye.z >> k.c.at.x >> k.c.at.y >> k.c.at.z >> k.c.fovy) {
        // a real broadcast camera stands further away than our hall is wide:
        // cut away what is more than 6 m in front of the athlete
        const float dx = k.c.at.x - k.c.eye.x, dy = k.c.at.y - k.c.eye.y, dz = k.c.at.z - k.c.eye.z;
        k.c.znear = std::max(0.1f, std::sqrt(dx * dx + dy * dy + dz * dz) - 6.f);
        v.push_back(k);
    }
    if (v.empty()) std::fprintf(stderr, "no camera keys in %s\n", path.c_str());
    return v;
}
Camera cameraAt(const std::vector<CameraKey>& v, double t) {
    if (t <= v.front().t) return v.front().c;
    for (size_t i = 1; i < v.size(); ++i) {
        if (t > v[i].t) continue;
        const Camera &a = v[i - 1].c, &b = v[i].c;
        const float u = float((t - v[i - 1].t) / std::max(1e-9, v[i].t - v[i - 1].t));
        auto mix = [u](const gfx::V3& p, const gfx::V3& q) { return gfx::V3{p.x + (q.x - p.x) * u, p.y + (q.y - p.y) * u, p.z + (q.z - p.z) * u}; };
        Camera c;
        c.eye = mix(a.eye, b.eye); c.at = mix(a.at, b.at); c.fovy = a.fovy + (b.fovy - a.fovy) * u;
        c.znear = std::min(a.znear, b.znear);
        return c;
    }
    return v.back().c;
}

// Headless capture: simulate (demo or scripted live run), then render frames.
int capture(App& app) {
    double fixedTrackEnd = -1e9, extraRun = 0, setupX0 = 0;
    tumble::Setup setup;
    Timeline tl;
    PassOutcome out;
    std::string label;
    if (!app.opt.clip.empty()) {
        const RefMotion clip = RefMotion::load(app.opt.clip);
        static const Body body;
        tl.s = motionSamples(body, clip, clip.t0(), clip.t1());
        out.finished = true;
        label = "Clip: " + clip.name();
        fixedTrackEnd = 20.0;   // the landing mat is out of the way
    } else if (!app.opt.demo.empty()) {
        auto plan = std::make_shared<PassResult>(simulatePass(app.opt.demo, true));
        DemoRun d(app.opt.demo, true, plan);
        while (!d.ready()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        tl = d.timeline(); out = d.outcome(); label = "Demo: " + d.label;
    } else {
        const std::string& k = app.opt.takeoff;
        const int saltos = k.find("3") != std::string::npos ? 3 : (k.find("ctrl") != std::string::npos || k.find("2") != std::string::npos) ? 2 : 1;
        const bool kl = k.find("left") != std::string::npos, ks = k.find("shift") != std::string::npos;
        if (app.opt.free) {
            if (!freePlayAvailable()) { std::fprintf(stderr, "--free: this engine has no chooseNext yet\n"); return 1; }
            auto run = LiveRun::freePlay(k == "none" ? SkillId::Whip : chooseElement(k == "up", k == "down", kl, ks, saltos), !app.opt.elite, app.opt.athlete, app.opt.air);
            if (!app.opt.seq.empty()) {
                // names: whip, bhs, layout, tuck, full, dfull, db (and the engine's big skills when present)
                static const std::map<std::string, SkillId> names = {
                    {"whip", SkillId::Whip}, {"bhs", SkillId::BackHandspring}, {"layout", SkillId::BackLayout}, {"tuck", SkillId::BackTuck},
                    {"full", SkillId::FullTwist}, {"dfull", SkillId::DoubleFull}, {"db", SkillId::DoubleBackTuck},
                    {"dlayout", SkillId::DoubleLayout}, {"ffl", SkillId::FullFullLayout}, {"fft", SkillId::FullFullTuck},
                    {"triple", SkillId::TripleBackTuck}, {"miller", SkillId::Miller},
                    {"pike", SkillId::BackPike}, {"half", SkillId::HalfTwist}, {"onehalf", SkillId::OneHalfTwist},
                    {"fullin", SkillId::FullInTuck}, {"fullout", SkillId::FullOutTuck},
                    {"fil", SkillId::FullInLayout}, {"fol", SkillId::FullOutLayout},
#ifdef TUMBLE_HAS_FLY
                    {"salto", SkillId::Salto},
#endif
                    };
                std::vector<SkillId> seq;
                std::istringstream ss(app.opt.seq);
                for (std::string w; std::getline(ss, w, ',');) {
                    if (!names.count(w)) { std::fprintf(stderr, "--seq: unknown element %s\n", w.c_str()); return 1; }
                    seq.push_back(names.at(w));
                }
                run = LiveRun::freePlay(seq.front(), !app.opt.elite, app.opt.athlete, app.opt.air);
                seq.erase(seq.begin());
                run->setAutoSequence(seq);
            }
            if (!app.opt.setup.empty()) {
                if (!tumble::setupFromText(app.opt.setup, setup))
                    for (const auto& r : tumble::readySetups()) if (r.name == app.opt.setup) setup = r;
                if (const auto why = tumble::setupProblem(setup); !why.empty()) { std::fprintf(stderr, "--setup: %s\n", why.c_str()); return 1; }
                run = LiveRun::freestyle(setup, !app.opt.elite, app.opt.athlete);
                setupX0 = run->setupX0();
            }
            auto ev = parseScript(app.opt.script);
            std::sort(ev.begin(), ev.end(), [](const KeyEvent& a, const KeyEvent& b) { return a.t < b.t; });
            // Space at a time before 0 asks for the round-off, as in the game; without one it starts at once
            if (std::none_of(ev.begin(), ev.end(), [](const KeyEvent& e) { return e.key == Key::Space && e.t < 0; })) run->goAtOnce();
            while (!run->done() && run->time() < 15.0) run->advance(run->time() + 0.1, ev, 1e9);
            tl = run->timeline(); out = run->outcome();
            judgeFinalPosture(tl, out);
            label = "Free play";
            fixedTrackEnd = run->trackEnd();   // fixed mat, not behind the last takeoff
            extraRun = run->extraRun();
        }
        const auto pass = livePass(kl, ks, saltos);
        if (!app.opt.free) {
        // As the player gets it once the background planner is done (--no-plan: before).
        std::shared_ptr<const PassResult> plan;
        if (app.opt.plan) plan = std::make_shared<PassResult>(simulatePass(pass, true));
        LiveRun run(pass, !app.opt.elite, plan);
        auto ev = parseScript(app.opt.script);   // times in sim seconds (0 = round-off hand contact)
        std::sort(ev.begin(), ev.end(), [](const KeyEvent& a, const KeyEvent& b) { return a.t < b.t; });
        while (!run.done() && run.time() < 8.0) run.advance(run.time() + 0.1, ev, 1e9);
        tl = run.timeline(); out = run.outcome();
        judgeFinalPosture(tl, out); label = passLabel(pass) + (plan ? "" : " (unplanned)");
        }
    }
    std::printf("%s: %s\n", label.c_str(), out.crashed ? ("FALL: " + out.reason).c_str() : (out.stuck ? "stuck" : "landed"));
    if (!tl.s.empty()) std::printf("  final COM x %.2f, mat starts %.2f\n", tl.s.back().com.x, fixedTrackEnd > -1e8 ? fixedTrackEnd : takeoffEdge(tl));
    for (auto& e : out.elements) std::printf("  %-24s som %.2f tw %.2f peakCOM %.2f takeoff %.3f flight %.2f vz %.2f vx %.2f %s\n", e.name.c_str(), e.somersault, e.twist, e.peakCom, e.tTakeoff, e.flight, e.vz, e.vx, e.timing.c_str());
    if (app.opt.free) {   // the judges' card
        const score::Card k = score::judge(out, tl, fixedTrackEnd);
        for (auto& e : k.elements) {
            std::printf("  judged %-24s D %.1f%s  E -%.1f ", e.name.c_str(), e.difficulty, e.bonus > 0 ? " +1" : "", e.deduction);
            for (auto& f : e.faults) std::printf(" | %.2f %s", f.value, f.text.c_str());
            std::printf(" %s\n", e.notCounted.c_str());
        }
        std::printf("  score D %.1f  E %.1f of %.0f  landing -%.1f %s  penalty %.1f  TOTAL %.1f  %s\n", k.D, k.E, k.maxE, k.landingDeduction, k.landing.text.c_str(), k.P, k.total, k.advice.c_str());
    }
    if (const char* pd = std::getenv("TUMBLE_POSE_DUMP")) {   // debug: all segment origins at 120 Hz
        std::ofstream f(pd);
        for (double t = tl.t0(); t <= tl.t1(); t += 1.0 / 120) {
            const Sample q = tl.at(t);
            f << t;
            for (auto& o : q.o) f << ' ' << o.x << ' ' << o.y << ' ' << o.z;
            f << '\n';
        }
    }
    if (!app.opt.trackFile.empty()) {
        std::ofstream f(app.opt.trackFile);
        for (double t = tl.t0(); t <= tl.t1(); t += 0.02) {
            const Vec3 c = tl.at(t).com;
            f << t << ' ' << c.x << ' ' << c.y << ' ' << c.z << '\n';
        }
    }
    if (app.opt.fps <= 0) return out.crashed ? 2 : 0;   // simulate only
    app.lastTimeline = tl; app.lastOutcome = out; app.lastLabel = label;
    app.state = State::DemoPlay;
    app.showHelp = false;
    app.setTrackEnd(fixedTrackEnd > -1e8 ? fixedTrackEnd : takeoffEdge(tl), extraRun, app.opt.air);
    if (!setup.pieces.empty()) app.showSetup(setup, setupX0);
    app.cam.onSetup = app.renderer.layout.setup != nullptr;
    const double t0 = std::max(tl.t0(), app.opt.from);
    const double t1 = app.opt.to < 1e8 ? app.opt.to : tl.t1() + (app.opt.clip.empty() ? 0.8 : 0.0);
    int n = 0;
    const std::vector<CameraKey> camPath = app.opt.camFile.empty() ? std::vector<CameraKey>{} : loadCameraPath(app.opt.camFile);
    if (!camPath.empty() && camPath.front().c.eye.y < 0) app.renderer.keyDir.y *= -1;   // light on the camera's side
    const double step = app.opt.slow / app.opt.fps;
    std::vector<audio::Timed> cues;   // impacts, written as audio.wav next to the frames
    std::vector<audio::TimedHit> hits;
    auto sampleAt = [&](double t) {
        const Sample s = tl.at(t);
        // after the pass: same standing life as the Result screen
        return t > tl.t1() && !out.crashed ? secondaryMotion(s, t - tl.t1(), std::exp(-(t - tl.t1()) / 6.0), true) : s;
    };
    // The follow camera has a memory. Run it up from the start of the pass, so
    // that a pass rendered in pieces (--from, --to) fits together without a jump.
    const int lead = int((t0 - tl.t0()) / step);
    for (int i = lead; i > 0; --i) {
        const Sample q = sampleAt(t0 - i * step);
        app.cam.update(q, i == lead ? 10.0 : step);
        app.feelHall(q, step, out.crashed);
    }
    if (std::getenv("TUMBLE_FRAMING")) {   // test: does the camera keep the whole body in the picture? No drawing.
        const float aspect = float(app.renderer.width()) / float(app.renderer.height());
        float low = 1, high = -1, wide = 0;   // -1 .. 1 = bottom .. top, 0 .. 1 = middle .. side
        double tLow = 0, tHigh = 0, tWide = 0;
        int cut = 0;
        for (; t0 + n * step <= t1 + 1e-9; ++n) {
            const double t = t0 + n * step;
            const Sample s = sampleAt(t);
            const Camera c = app.cam.update(s, n == 0 && lead == 0 ? 10.0 : step);
            const gfx::V3 to = gfx::normalize(c.at - c.eye), right = gfx::normalize(gfx::cross(to, {0, 0, 1})), up = gfx::cross(right, to);
            const float half = std::tan(c.fovy / 2);
            bool out = false;
            for (const auto& o : s.o) {
                const gfx::V3 p = gfx::V3{float(o.x), float(o.y), float(o.z)} - c.eye;
                const float d = gfx::dot(p, to), room = 0.15f;   // the joints stand for flesh, hands and feet round them
                const float lo = (gfx::dot(p, up) - room) / (d * half), hi = (gfx::dot(p, up) + room) / (d * half), w = (std::fabs(gfx::dot(p, right)) + room) / (d * half * aspect);
                if (lo < low) { low = lo; tLow = t; }
                if (hi > high) { high = hi; tHigh = t; }
                if (w > wide) { wide = w; tWide = t; }
                out = out || lo < -1 || hi > 1 || w > 1 || d < 0.5f;
            }
            cut += out;
        }
        std::printf("framing, %s, zoom %.2f: lowest %.2f at %.2f s, highest %.2f at %.2f s, widest %.2f at %.2f s, cut off in %d of %d frames\n",
                    app.cam.name(), app.cam.zoom, low, tLow, high, tHigh, wide, tWide, cut, n);
        return cut ? 2 : 0;
    }
    const bool bench = std::getenv("TUMBLE_BENCH") != nullptr;   // time the drawing, write no pictures
    std::vector<double> drawMs;
    for (; t0 + n * step <= t1 + 1e-9; ++n) {
        const double t = t0 + n * step;
        const Sample s = sampleAt(t);
        app.t = t;
        Camera c = app.cam.update(s, n == 0 && lead == 0 ? 10.0 : step);
        if (!camPath.empty()) c = cameraAt(camPath, t);
        app.feelHall(s, n || lead ? step : 0.0, out.crashed);
        const auto w0 = std::chrono::steady_clock::now();
        app.renderer.draw(s, c);
        if (bench) {
            glFinish();
            drawMs.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - w0).count());
            app.shown = s;
            continue;
        }
        app.shown = s;
        if (app.opt.hud) app.drawHud();
        char path[512];
        std::snprintf(path, sizeof path, "%s/frame_%04d.png", app.opt.shotsDir.c_str(), n);
        app.saveShot(path);
    }
    if (bench && drawMs.size() > 2) {
        std::printf("first frame %.0f ms\n", drawMs.front());
        drawMs.erase(drawMs.begin());
        std::sort(drawMs.begin(), drawMs.end());
        std::printf("%s, %dx%d, quality %d: median %.1f ms, 95%% %.1f ms, worst %.1f ms (%zu frames)\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
                    app.renderer.width(), app.renderer.height(), app.renderer.quality(), drawMs[drawMs.size() / 2], drawMs[drawMs.size() * 95 / 100], drawMs.back(), drawMs.size());
        for (auto& e : app.renderer.stageMs) {
            std::sort(e.second.begin(), e.second.end());
            std::printf("  %-22s %.1f ms\n", e.first.c_str(), e.second[e.second.size() / 2]);
        }
        return 0;
    }
    std::printf("wrote %d frames to %s\n", n, app.opt.shotsDir.c_str());
    // sound track in video time (slow motion stretches it)
    // impacts at the engine's own rate, not the frame rate: the rhythm is exact
    static const char* kImpactName[] = {"step", "hand", "feet", "big", "mat"};
    for (double t = t0; t <= t1; t += 1.0 / 240)
        for (const auto& h : app.impacts.step(sampleAt(t), app.renderer.layout)) {
            hits.push_back({(t - t0) / app.opt.slow, h});
            std::printf("hit %7.3f s  %-4s  %.2f\n", t, kImpactName[int(h.kind)], h.gain);
        }
    for (auto& q : cues) q.t /= app.opt.slow;
    audio::writeWav(app.opt.shotsDir + "/audio.wav", cues, hits, n / app.opt.fps);
    return out.crashed ? 2 : 0;
}

// Headless run of the whole game, menus included, played by a script:
//   --ui "1.0:down,1.5:enter,2.0:space,p-1.5:space,p1.40:space,p1.45:left:1,p2.08:left:0,9:p"
// "time:key[:1 down | :0 up]" (without the last part: pressed and let go).
// "time:at:0.25/0.6" moves the mouse to that part of the width and height,
// "time:press" and "time:release" are its button, "time:turn" and "time:unturn"
// the right one, "time:wheel:2" its wheel. The
// time is seconds since the start, or with p the time in the pass (0 = hands
// of the round-off). Frames go to --shots at --fps between --from and --to.
int runUi(App& app) {
    static const std::map<std::string, int> names = {
        {"space", GLFW_KEY_SPACE}, {"enter", GLFW_KEY_ENTER}, {"esc", GLFW_KEY_ESCAPE}, {"up", GLFW_KEY_UP}, {"down", GLFW_KEY_DOWN}, {"left", GLFW_KEY_LEFT},
        {"right", GLFW_KEY_RIGHT}, {"shift", GLFW_KEY_LEFT_SHIFT}, {"p", GLFW_KEY_P}, {"a", GLFW_KEY_A}, {"f1", GLFW_KEY_F1}, {"f12", GLFW_KEY_F12}, {"u", GLFW_KEY_U}, {"c", GLFW_KEY_C}, {"z", GLFW_KEY_Z}, {"r", GLFW_KEY_R}, {"t", GLFW_KEY_T}, {"h", GLFW_KEY_H}, {"tab", GLFW_KEY_TAB}, {"e", GLFW_KEY_E}, {"backspace", GLFW_KEY_BACKSPACE},
        {"minus", controls::defaults(controls::Act::Handspring)[0]}, {"w", GLFW_KEY_W}, {"x", GLFW_KEY_X}, {"g", GLFW_KEY_G},
        {"1", GLFW_KEY_1}, {"2", GLFW_KEY_2}, {"3", GLFW_KEY_3}, {"4", GLFW_KEY_4}};
    struct Ev { double t; bool pass; int key, act; bool done = false; std::function<void()> mouse = nullptr; };
    std::vector<Ev> ev;
    std::istringstream is(app.opt.ui);
    for (std::string w; std::getline(is, w, ',');) {
        Ev e{};
        e.pass = w[0] == 'p';
        if (e.pass) w = w.substr(1);
        char k[32] = "";
        e.act = 2;
        float mx, my;
        if (std::sscanf(w.c_str(), "%lf:at:%f/%f", &e.t, &mx, &my) == 3) e.mouse = [&app, mx, my] { app.front.mouseMove(mx * float(app.renderer.width()), my * float(app.renderer.height())); };
        else if (std::sscanf(w.c_str(), "%lf:%31[^:]", &e.t, k) == 2 && !std::strcmp(k, "press")) e.mouse = [&app] { app.front.mouseClick(); };
        else if (!std::strcmp(k, "release")) e.mouse = [&app] { app.front.mouseRelease(); };
        else if (!std::strcmp(k, "turn") || !std::strcmp(k, "unturn")) e.mouse = [&app, on = k[0] == 't'] { app.front.mouseTurn(on); };
        else if (float by; std::sscanf(w.c_str(), "%lf:wheel:%f", &e.t, &by) == 2) e.mouse = [&app, by] { app.front.scroll(by); };
        if (e.mouse) { ev.push_back(e); continue; }
        const bool read = std::sscanf(w.c_str(), "%lf:%31[^:]:%d", &e.t, k, &e.act) >= 2, letter = k[0] >= 'a' && k[0] <= 'z' && !k[1];
        if (!read || (!letter && !names.count(k))) { std::fprintf(stderr, "--ui: cannot read %s\n", w.c_str()); return 1; }
        e.key = letter ? GLFW_KEY_A + (k[0] - 'a') : names.at(k);
        ev.push_back(e);
    }
    app.cpuPerFrame = 1e9;
    const double dt = 1.0 / 120;
    const int every = std::max(1, int(std::lround(1 / (dt * app.opt.fps))));
    int n = 0;
    State before = app.state;
    for (int i = 0; i * dt < app.opt.uiLen && !glfwWindowShouldClose(app.win); ++i) {
        app.frameWall = glfwGetTime();
        for (auto& e : ev) {
            const bool inPass = app.state == State::Live && app.live;
            if (e.done || (e.pass ? !inPass || app.t < e.t : i * dt < e.t)) continue;
            e.done = true;
            if (e.mouse) { e.mouse(); continue; }
            if (e.act != 0) { app.scripted.insert(e.key); app.onKey(e.key, GLFW_PRESS, 0); if (e.key >= GLFW_KEY_A && e.key <= GLFW_KEY_Z) app.front.text(unsigned(e.key - GLFW_KEY_A + 'a')); if (e.key == GLFW_KEY_SPACE) app.front.text(' '); }
            if (e.act != 1) { app.scripted.erase(e.key); app.onKey(e.key, GLFW_RELEASE, 0); }
        }
        const Camera c = app.frame(dt);
        if (app.state == State::Result && before != State::Result)
            std::printf("%.2f s: pass over, %s\n", i * dt, app.lastOutcome.crashed ? app.lastOutcome.reason.c_str() : "landed");
        before = app.state;
        if (i % every || i * dt < app.opt.from || i * dt > app.opt.to) continue;
        app.renderer.draw(app.shown, c);
        app.drawOverlay();
        char path[512];
        std::snprintf(path, sizeof path, "%s/ui_%06.2f.png", app.opt.shotsDir.c_str(), i * dt);
        app.saveShot(path);
        ++n;
    }
    std::printf("wrote %d frames to %s\n", n, app.opt.shotsDir.c_str());
    return 0;
}

// --bot DELAY: a player who does what the lessons say, DELAY seconds late, plays
// all of them. Shows that every lesson can be done by following its cues.
int runBot(App& app) {
    app.cpuPerFrame = 1e9;
    const double dt = 1.0 / 120;
    int failed = 0;
    auto press = [&](int key, bool down) {
        if (bool(app.scripted.count(key)) == down) return;
        if (down) app.scripted.insert(key); else app.scripted.erase(key);
        app.onKey(key, down ? GLFW_PRESS : GLFW_RELEASE, 0);
    };
    // the cues name the default keys; the bot presses the player's own
    const std::pair<const char*, int> keys[] = {{"Left", controls::keys(controls::Act::Tuck)[0]}, {"Up", controls::keys(controls::Act::Straight)[0]},
                                                {"Shift", controls::keys(controls::Act::Twist)[0]}, {"Space", controls::keys(controls::Act::TakeOff)[0]}};
    for (int i = 0; i < int(lessons().size()); ++i) {
        app.front.startLesson(i);
        std::vector<std::pair<double, std::set<int>>> plan;   // when, which keys are down
        std::string log, said;
        for (double t = 0; t < 40 && app.state != State::Result; t += dt) {
            app.frameWall = glfwGetTime();
            if (app.live && app.state == State::Live) {
                const Cue c = app.front.cue(*app.live, app.shown);
                if (c.say != said) {
                    said = c.say;
                    char b[96];
                    std::snprintf(b, sizeof b, "    %6.2f  %-32s salto %.2f twist %.2f best in %.2f\n", app.t, said.c_str(), app.shown.airSom, app.shown.twist, app.shown.airToBest);
                    log += b;
                }
                std::set<int> want;
                if (c.letGo && !plan.empty()) want = plan.back().second;
                for (const auto& k : keys) {
                    if (std::find(c.keys.begin(), c.keys.end(), k.first) == c.keys.end()) continue;
                    if (c.letGo) want.erase(k.second);
                    else if (k.second != GLFW_KEY_SPACE || c.now) want.insert(k.second);
                }
                if (plan.empty() || plan.back().second != want) plan.push_back({t + app.opt.bot, want});
                for (const auto& p : plan)
                    if (p.first <= t) for (const auto& k : keys) press(k.second, p.second.count(k.second));
                while (plan.size() > 1 && plan[1].first <= t) plan.erase(plan.begin());
            }
            app.frame(dt);
        }
        for (const auto& k : keys) press(k.second, false);
        std::string why;
        const bool ok = app.state == State::Result && app.front.lessonOk(why);
        failed += !ok;
        std::printf("lesson %d %-32s %s  %s\n", i + 1, lessons()[i].name, ok ? "done  " : "FAILED", why.c_str());
        if (!ok || std::getenv("TUMBLE_DEBUG")) std::fputs(log.c_str(), stdout);
    }
    return failed != 0;
}

}  // namespace

int main(int argc, char** argv) {
    App app;
    Options& o = app.opt;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--version") { std::printf("%s\n", update::ownVersion().c_str()); return 0; }   // (also how an update is tried before it replaces the old one)
        else if (a == "--shots") o.shotsDir = next();
        else if (a == "--fps") o.fps = std::stod(next());
        else if (a == "--from") o.from = std::stod(next());
        else if (a == "--to") o.to = std::stod(next());
        else if (a == "--demo") o.demo = parsePass(next());
        else if (a == "--live") o.live = true;
        else if (a == "--takeoff") o.takeoff = next();
        else if (a == "--seq") o.seq = next();
        else if (a == "--setup") o.setup = next();
        else if (a == "--script") o.script = next();
        else if (a == "--cam") o.cam = std::clamp(std::stoi(next()), 0, CameraRig::kModes - 1);
        else if (a == "--venue") o.venue = std::clamp(std::stoi(next()), 0, int(kVenues) - 1);
        else if (a == "--zoom") o.zoom = std::stod(next());
        else if (a == "--slow") o.slow = std::stod(next());
        else if (a == "--no-hud") o.hud = false;
        else if (a == "--elite") { o.elite = true; LiveRun::level() = 2; platform::setEnv("TUMBLE_LEVEL", "2"); }
        else if (a == "--level") { LiveRun::level() = std::clamp(std::stoi(next()), 0, 2); platform::setEnv("TUMBLE_LEVEL", std::to_string(LiveRun::level()).c_str()); o.elite = LiveRun::level() == 2; }
        else if (a == "--no-plan") o.plan = false;
        else if (a == "--free") o.free = true;
        else if (a == "--air") o.air = true;
        else if (a == "--athlete") {
            if (std::sscanf(next().c_str(), "%lf,%lf,%lf,%lf,%lf", &o.athlete.speed, &o.athlete.strength, &o.athlete.rotation, &o.athlete.technique, &o.athlete.style) != 5) { std::fprintf(stderr, "--athlete: five numbers from 0 to 1\n"); return 1; }
        }
        else if (a == "--clip") o.clip = next();
        else if (a == "--cam-file") o.camFile = next();
        else if (a == "--track-file") o.trackFile = next();
        else if (a == "--ui") o.ui = next();
        else if (a == "--bot") { o.bot = std::stod(next()); if (o.shotsDir.empty()) o.shotsDir = "."; }
        else if (a == "--ui-len") o.uiLen = std::stod(next());
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &o.width, &o.height);
        else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 1; }
    }
    const bool headless = !o.shotsDir.empty();

#ifdef TUMBLE_PACKAGED
    if (!headless) platform::logTo(save::directory());
#endif
    glfwSetErrorCallback([](int, const char* what) { std::fprintf(stderr, "glfw: %s\n", what); });
    auto fail = [&](const std::string& what) { platform::fatal(what, !headless); return 1; };
    glfwInitHint(GLFW_COCOA_CHDIR_RESOURCES, GLFW_FALSE);   // paths on the command line stay relative to where it was started
    if (!glfwInit()) return fail("The window system could not be started (glfwInit failed).");
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    if (headless) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    app.win = glfwCreateWindow(o.width, o.height, "Power Tumbling", nullptr, nullptr);
    if (!app.win) return fail("This computer's graphics cannot open an OpenGL 3.3 window. Installing the newest graphics driver usually helps.");
    glfwMakeContextCurrent(app.win);
    if (!gladLoadGL(glfwGetProcAddress)) return fail("OpenGL could not be loaded.");
    std::fprintf(stderr, "graphics: %s, OpenGL %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)), reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    glfwSwapInterval(1);
    std::string err;
    if (!app.renderer.init(&err) || !app.hud.init()) return fail("The game's files could not be read, or the graphics could not be set up. Unpack the whole download, and keep the program together with its files.\n\n" + err);
    int fbw, fbh;
    glfwGetFramebufferSize(app.win, &fbw, &fbh);
    app.wear(tumbler::load(save::directory()));
    app.renderer.resize(fbw, fbh);
    app.renderer.setVenue(o.venue >= 0 ? o.venue : int(kWorlds));
    // the camera asked for, over the one used last (startFront brings that back)
    auto askedCamera = [&] {
        if (o.cam >= 0) app.cam.mode = o.cam;
        if (o.zoom > 0) app.cam.zoom = std::clamp(float(o.zoom), CameraRig::kNear, CameraRig::kFar);
    };
    askedCamera();

    if (headless) {
        int rc;
        if (!o.ui.empty() || o.bot >= 0) {
            app.idle = passStartSample(livePasses().front());
            app.startFront();
            if (std::getenv("TUMBLE_UPDATE_URL")) app.front.lookForUpdates();   // tests, never the real page
            askedCamera();
            rc = o.bot >= 0 ? runBot(app) : runUi(app);
        } else rc = capture(app);
        glfwTerminate();
        return rc;
    }

    // Plan the live passes in the background (see PassPlanner); the athlete
    // waits at the start of the run-up.
#ifdef TUMBLE_HAS_CHOOSE_NEXT
    // record every transition's guided contact now, so live play never stalls on first use
    static std::atomic<bool> warmDone{false};
    std::thread([] { tumble::PassController::warmGuides(); warmDone = true; }).detach();
#endif
    app.planner = std::make_unique<PassPlanner>(livePasses());
    app.idle = passStartSample(livePasses().front());
    gApp = &app;
    app.renderer.autoScale = true;
    audio::init();
    app.startFront();
    app.front.lookForUpdates();
    askedCamera();
    glfwSetKeyCallback(app.win, keyCb);
    glfwSetCharCallback(app.win, charCb);
    glfwSetScrollCallback(app.win, scrollCb);
    glfwSetCursorPosCallback(app.win, mouseCb);
    glfwSetMouseButtonCallback(app.win, clickCb);
    glfwSetFramebufferSizeCallback(app.win, sizeCb);
    glfwSetWindowFocusCallback(app.win, focusCb);
    if (glfwGetWindowAttrib(app.win, GLFW_FOCUSED)) focusCb(app.win, 1);
    GLFWcursor* const pointers[] = {nullptr, glfwCreateStandardCursor(GLFW_HAND_CURSOR), glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR), glfwCreateStandardCursor(GLFW_VRESIZE_CURSOR)};
    Frontend::Pointer pointer = Frontend::Pointer::Arrow;
    double prev = glfwGetTime();
    app.frameWall = prev;
    while (!glfwWindowShouldClose(app.win)) {
        glfwPollEvents();   // key callbacks stamp events relative to frameWall
        const double now = glfwGetTime();
        const double dt = std::min(0.1, now - prev);
        prev = now;
        const Camera c = app.frame(dt);
        app.frameWall = now;
        const Sample& s = app.shown;
        for (const auto& h : app.impacts.step(s, app.renderer.layout)) if (!app.front.quiet()) audio::play(h);
        app.feelHall(s, dt, app.front.showing() ? app.front.showsFall() : app.live && app.live->fell());
        app.renderer.draw(s, c);
        app.drawOverlay();
        if (app.front.pointer() != pointer) { pointer = app.front.pointer(); glfwSetCursor(app.win, pointers[int(pointer)]); }
        glfwSwapBuffers(app.win);
    }
    platform::shiftShortcuts(true);
    audio::shutdown();
    glfwTerminate();
#ifdef TUMBLE_HAS_CHOOSE_NEXT
    // quit while the guide warm-up still runs: leave without destroying the
    // static data it is using (that aborted: "mutex lock failed")
    if (!warmDone) { std::fflush(nullptr); std::_Exit(0); }
#endif
    return 0;
}
