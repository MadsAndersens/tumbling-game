// Power tumbling: real-time 3D front end for the tumbling physics engine.
//
// Interactive:  tumbling_game
// Headless capture (for visual checks, works under Xvfb):
//   tumbling_game --demo back_tuck --shots out/ --fps 30
//   tumbling_game --live --takeoff none --script "0.35:left:1,0.80:left:0" --shots out/
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <stb_image_write.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include "game.hpp"
#include "hud.hpp"
#include "scene.hpp"

using namespace tumble;

namespace {

struct Options {
    int width = 1600, height = 900;
    std::string shotsDir;              // non-empty: headless capture mode
    double fps = 30;
    double from = -1e9, to = -1;
    std::vector<SkillId> demo;
    bool live = false;
    std::string takeoff = "none";      // keys held at Space in --live capture
    std::string script;                // "t:key:down,..." (t in sim seconds)
    int cam = 0;
    double slow = 1.0;                 // capture playback speed (0.5 = half speed)
    bool hud = true;
    bool elite = false;
};

const char* kDemoKeys[] = {"back_tuck", "back_layout", "full_twist", "double_full", "double_back_tuck",
                           "back_handspring back_layout", "whip back_layout", "round_off back_handspring back_layout"};

std::string pretty(SkillId id) {
    switch (id) {
        case SkillId::RoundOff: return "Round-off";
        case SkillId::BackHandspring: return "Back handspring";
        case SkillId::Whip: return "Whip";
        case SkillId::BackTuck: return "Back tuck";
        case SkillId::BackLayout: return "Back layout";
        case SkillId::FullTwist: return "Full twist";
        case SkillId::DoubleFull: return "Double full";
        case SkillId::DoubleBackTuck: return "Double back tuck";
        default: return "Landing";
    }
}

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
    static constexpr int kModes = 5;
    const char* name() const {
        static const char* n[] = {"Broadcast", "Three-quarter", "Low", "Down the track", "Judges (behind the mat)"};
        return n[mode];
    }
    Camera update(const Sample& s, double dt) {
        const gfx::V3 com{float(s.com.x), float(s.com.y), float(s.com.z)};
        // Follow the athlete smoothly; vertical framing follows the COM only partly.
        const gfx::V3 target{com.x + 0.3f, 0.f, 0.75f + 0.45f * std::max(com.z, 0.6f)};
        if (!init) { focus = target; init = true; }
        const float a = 1.f - std::exp(-float(dt) * 4.0f);
        focus = focus + (target - focus) * a;
        Camera c;
        switch (mode) {
            case 0: c.eye = {focus.x - 0.3f, 6.2f, 1.4f}; c.at = focus; c.fovy = 0.46f; break;
            case 1: c.eye = {focus.x + 5.2f, 4.6f, 2.1f}; c.at = {focus.x - 0.3f, 0, focus.z}; c.fovy = 0.62f; break;
            case 2: c.eye = {focus.x - 1.8f, 4.2f, 0.35f}; c.at = {focus.x + 0.4f, 0, focus.z + 0.35f}; c.fovy = 0.75f; break;
            case 3: c.eye = {focus.x - 8.5f, 1.3f, 2.3f}; c.at = {focus.x + 0.5f, 0, focus.z}; c.fovy = 0.5f; break;
            default:   // end-on judging view from behind the landing mat, looking back up the track
                c.eye = {matEnd + 5.0f, 0.0f, 1.5f};
                c.at = {focus.x, 0, focus.z};
                c.fovy = std::max(0.25f, std::min(0.6f, 2.0f * std::atan(1.9f / std::max(1.f, c.eye.x - focus.x))));
                break;
        }
        return c;
    }
};

// ---------------------------------------------------------------- game state
enum class State { Idle, Live, Result, DemoWait, DemoPlay, Replay };

struct App {
    Options opt;
    GLFWwindow* win = nullptr;
    Renderer renderer;
    Hud hud;
    CameraRig cam;
    State state = State::Idle;
    std::unique_ptr<LiveRun> live;
    std::unique_ptr<DemoRun> demo;
    Timeline lastTimeline;           // for replay
    PassOutcome lastOutcome;
    std::string lastLabel;
    double t = 0;                    // display time within the current timeline
    double timeScale = 1.0;
    double resultAt = -1;
    bool showHelp = true;
    std::vector<KeyEvent> pending;   // live key events, in sim time
    double frameWall = 0;            // wall time at the start of the current frame
    Sample idle = standingSample(0);
    std::string toast;
    double toastUntil = 0;
    double fade = 0;                 // 1 = black

    bool held(int key) const { return win && glfwGetKey(win, key) == GLFW_PRESS; }

    void startLive(bool up, bool down, bool left, bool shift, bool ctrl) {
        const SkillId tk = chooseTakeoff(up, down, left, shift, ctrl);
        live = std::make_unique<LiveRun>(tk, !opt.elite);
        state = State::Live;
        t = 0;
        pending.clear();
        resultAt = -1;
        fade = 1.0;
        // keys already held at Space count as pressed at t = 0
        if (left) pending.push_back({Key::Left, true, 0});
        if (shift) pending.push_back({Key::Shift, true, 0});
        lastLabel = pretty(tk) + " takeoff";
        setTrackEnd(live->trackEnd());
    }
    void setTrackEnd(double x) {
        Layout l = renderer.layout;
        cam.matEnd = float(x) + l.matLen;
        if (std::fabs(l.trackEnd - x) < 1e-3) return;
        l.trackEnd = float(x);
        renderer.setLayout(l);
        cam.matEnd = l.trackEnd + l.matLen;
    }
    void startDemo(int i) {
        demo = std::make_unique<DemoRun>(parsePass(kDemoKeys[i]));
        state = State::DemoWait;
        t = 0;
        fade = 1.0;
    }
    void say(const std::string& s, double secs = 2.5) { toast = s; toastUntil = glfwGetTime() + secs; }

    void onKey(int key, int action, int mods) {
        (void)mods;
        if (action == GLFW_REPEAT) return;
        const bool down = action == GLFW_PRESS;
        // Live flight keys: stamped with the sim time of the key event.
        if (state == State::Live && live) {
            const double now = glfwGetTime();
            const double tEv = t + (now - frameWall) * timeScale;
            auto push = [&](Key k) { pending.push_back({k, down, tEv}); };
            if (key == GLFW_KEY_LEFT) push(Key::Left);
            else if (key == GLFW_KEY_DOWN) push(Key::Down);
            else if (key == GLFW_KEY_LEFT_SHIFT || key == GLFW_KEY_RIGHT_SHIFT) push(Key::Shift);
            else if (key == GLFW_KEY_UP) push(Key::Up);
        }
        if (!down) return;
        switch (key) {
            case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(win, 1); break;
            case GLFW_KEY_SPACE:
                if (state == State::Idle || state == State::Result || state == State::Replay || state == State::DemoPlay)
                    startLive(held(GLFW_KEY_UP), held(GLFW_KEY_DOWN), held(GLFW_KEY_LEFT),
                              held(GLFW_KEY_LEFT_SHIFT) || held(GLFW_KEY_RIGHT_SHIFT),
                              held(GLFW_KEY_LEFT_CONTROL) || held(GLFW_KEY_RIGHT_CONTROL));
                break;
            case GLFW_KEY_R: state = State::Idle; live.reset(); fade = 1.0; break;
            case GLFW_KEY_P:
                if (!lastTimeline.s.empty()) { state = State::Replay; t = lastTimeline.t0(); timeScale = 0.35; say("Replay at 0.35x"); }
                break;
            case GLFW_KEY_C: cam.mode = (cam.mode + 1) % CameraRig::kModes; say(std::string("Camera: ") + cam.name()); break;
            case GLFW_KEY_T:
                timeScale = timeScale < 1.0 ? 1.0 : 0.4;
                say(timeScale < 1.0 ? "Slow motion 0.4x" : "Real time");
                break;
            case GLFW_KEY_H: showHelp = !showHelp; break;
            case GLFW_KEY_A:
                opt.elite = !opt.elite;
                say(opt.elite ? "Assist: Elite (you time the opening)" : "Assist: Coach (opening and landing assisted)");
                break;
            case GLFW_KEY_F12: saveShot("screenshot.png"); say("Saved screenshot.png"); break;
            default:
                if (key >= GLFW_KEY_1 && key <= GLFW_KEY_8) startDemo(key - GLFW_KEY_1);
        }
    }

    void saveShot(const std::string& path) {
        auto px = renderer.readPixels();
        stbi_flip_vertically_on_write(1);
        stbi_write_png(path.c_str(), renderer.width(), renderer.height(), 3, px.data(), renderer.width() * 3);
    }

    // Advance the game by dt wall seconds; returns the sample to draw.
    Sample update(double dt) {
        fade = std::max(0.0, fade - dt * 3.0);
        switch (state) {
            case State::Idle:
                return idle;
            case State::Live: {
                const double target = t + dt * timeScale;
                std::sort(pending.begin(), pending.end(), [](const KeyEvent& a, const KeyEvent& b) { return a.t < b.t; });
                live->advance(target, pending, 0.05);
                t = std::min(target, live->time());      // if the engine falls behind, time slows rather than jumps
                if (live->done()) {
                    if (resultAt < 0) resultAt = t;
                    if (t - resultAt > 1.2) {
                        lastTimeline = live->timeline();
                        lastOutcome = live->outcome();
                        judgeFinalPosture(lastTimeline, lastOutcome);
                        state = State::Result;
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
                if (t > lastTimeline.t1() + 1.0) { state = State::Result; if (state == State::Replay) timeScale = 1.0; }
                return lastTimeline.at(t);
            }
        }
        return idle;
    }

    void drawHud() {
        const int W = renderer.width(), H = renderer.height();
        const float s = std::max(1.5f, H / 450.f);
        hud.begin(W, H);
        if (fade > 0) hud.panel(0, 0, float(W), float(H), 0, 0, 0, float(fade));
        // top-left status
        std::string title, line2;
        switch (state) {
            case State::Idle: title = "Ready"; line2 = "Hold keys and press Space to take off"; break;
            case State::Live: title = lastLabel; line2 = live ? live->phaseLabel() + (opt.elite ? "   [Elite]" : "   [Coach]") : ""; break;
            case State::Result: title = lastLabel; break;
            case State::DemoWait: title = "Simulating demo..."; line2 = demo ? "simulated " + std::to_string(int(demo->progress() * 1000) / 1000.0).substr(0, 4) + " s" : ""; break;
            case State::DemoPlay: title = lastLabel; break;
            case State::Replay: title = "Replay  " + lastLabel; break;
        }
        hud.panel(16 * s / 2, 16 * s / 2, std::max(hud.textWidth(title, s * 1.4f), hud.textWidth(line2, s)) + 20 * s / 2, 34 * s, 0.02f, 0.03f, 0.06f, 0.55f);
        hud.text(18 * s / 2 + 6, 18 * s / 2 + 6, title, s * 1.4f, 1, 1, 1);
        hud.text(18 * s / 2 + 6, 18 * s / 2 + 6 + 14 * s, line2, s, 0.75f, 0.85f, 1.0f);
        if (state == State::Live && live) {
            std::string shape = live->tucked() ? "TUCK" : "";
            if (live->twisting()) shape += shape.empty() ? "TWIST" : " + TWIST";
            if (!shape.empty()) hud.text(18 * s / 2 + 6, 18 * s / 2 + 6 + 26 * s, shape, s * 1.2f, 1.0f, 0.85f, 0.3f);
        }
        if (timeScale < 1.0 && state != State::Idle) hud.text(W - hud.textWidth("SLOW 0.4x", s * 1.2f) - 20, 20, timeScale < 0.39 ? "SLOW 0.35x" : "SLOW 0.4x", s * 1.2f, 1, 0.8f, 0.3f);
        // result panel
        if ((state == State::Result || state == State::DemoPlay || state == State::Replay) && !lastOutcome.elements.empty() &&
            (state == State::Result || t > lastTimeline.t1() - 0.6)) {
            std::vector<std::string> lines;
            for (const auto& e : lastOutcome.elements) {
                char b[200];
                std::snprintf(b, sizeof b, "%-22s %.2f som  %.2f tw  peak COM %.2f m", e.name.c_str(), e.somersault, std::fabs(e.twist), e.peakCom);
                lines.push_back(b);
            }
            std::string verdict = lastOutcome.crashed ? "Fall: " + lastOutcome.reason : (lastOutcome.stuck ? "Stuck landing" : "Landed (step)");
            lines.push_back(verdict);
            float wmax = 0;
            for (auto& l : lines) wmax = std::max(wmax, hud.textWidth(l, s));
            const float ph = (lines.size() * 12 + 10) * s;
            const float px = (W - wmax) / 2 - 10 * s, py = 14 * s;   // top: keeps the landing visible
            hud.panel(px, py, wmax + 20 * s, ph, 0.02f, 0.03f, 0.06f, 0.6f);
            for (size_t i = 0; i < lines.size(); ++i) {
                const bool last = i + 1 == lines.size();
                const float g = last ? (lastOutcome.crashed ? 0.45f : 1.0f) : 1.0f;
                hud.text(px + 10 * s, py + 6 * s + i * 12 * s, lines[i], s, last && lastOutcome.crashed ? 1.f : (last ? 0.5f : 1.f), g, last && !lastOutcome.crashed ? 0.6f : (last ? 0.4f : 1.f));
            }
        }
        if (showHelp) {
            const char* help[] = {
                "Take off with Space. Hold with it: nothing = layout, Left = back tuck, Shift = full twist, Ctrl+Left = double back, Ctrl+Shift = double full",
                "In flight: hold Left = tuck, Left+Down = pike, hold Shift = twist (release unwraps), Down = open.  A: assist Coach/Elite",
                "1-8: watch demo   P: replay slow   T: slow motion   C: camera   R: reset   H: hide help   F12: screenshot"};
            float y = H - 3 * 11 * s - 12;
            float wmax = 0;
            for (auto* h : help) wmax = std::max(wmax, hud.textWidth(h, s * 0.9f));
            hud.panel(0, y - 6, float(W), float(H) - y + 6, 0.f, 0.f, 0.f, 0.45f);
            for (auto* h : help) { hud.text((W - wmax) / 2, y, h, s * 0.9f, 0.85f, 0.88f, 0.92f); y += 11 * s; }
        }
        if (!toast.empty() && glfwGetTime() < toastUntil) {
            const float tw = hud.textWidth(toast, s * 1.2f);
            hud.panel((W - tw) / 2 - 10, 20, tw + 20, 20 * s, 0, 0, 0, 0.5f);
            hud.text((W - tw) / 2, 26, toast, s * 1.2f, 1, 1, 1);
        }
        hud.end();
    }
};

App* gApp = nullptr;
void keyCb(GLFWwindow*, int key, int, int action, int mods) { if (gApp) gApp->onKey(key, action, mods); }
void sizeCb(GLFWwindow*, int w, int h) { if (gApp && w > 0 && h > 0) gApp->renderer.resize(w, h); }

std::vector<KeyEvent> parseScript(const std::string& s) {
    std::vector<KeyEvent> ev;
    std::istringstream is(s);
    std::string item;
    static const std::map<std::string, Key> km = {{"left", Key::Left}, {"down", Key::Down}, {"shift", Key::Shift}, {"up", Key::Up}, {"space", Key::Space}};
    while (std::getline(is, item, ',')) {
        double t; char k[32]; int d;
        if (std::sscanf(item.c_str(), "%lf:%31[^:]:%d", &t, k, &d) == 3 && km.count(k)) ev.push_back({km.at(k), d != 0, t});
    }
    return ev;
}

// Headless capture: simulate (demo or scripted live run), then render frames.
int capture(App& app) {
    Timeline tl;
    PassOutcome out;
    std::string label;
    if (!app.opt.demo.empty()) {
        DemoRun d(app.opt.demo);
        while (!d.ready()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        tl = d.timeline(); out = d.outcome(); label = "Demo: " + d.label;
    } else {
        const std::string& k = app.opt.takeoff;
        const bool ctrl = k.find("ctrl") != std::string::npos;
        const bool kl = k.find("left") != std::string::npos, ks = k.find("shift") != std::string::npos;
        const SkillId tk = chooseTakeoff(k == "up", k == "down", kl, ks, ctrl);
        LiveRun run(tk, !app.opt.elite);
        auto ev = parseScript(app.opt.script);
        if (kl) ev.insert(ev.begin(), {Key::Left, true, 0});
        if (ks) ev.insert(ev.begin(), {Key::Shift, true, 0});
        std::sort(ev.begin(), ev.end(), [](const KeyEvent& a, const KeyEvent& b) { return a.t < b.t; });
        while (!run.done() && run.time() < 8.0) run.advance(run.time() + 0.1, ev, 1e9);
        tl = run.timeline(); out = run.outcome();
        judgeFinalPosture(tl, out); label = pretty(tk) + " takeoff";
    }
    std::printf("%s: %s\n", label.c_str(), out.crashed ? ("FALL: " + out.reason).c_str() : (out.stuck ? "stuck" : "landed"));
    for (auto& e : out.elements) std::printf("  %-24s som %.2f tw %.2f peakCOM %.2f flight %.2f vz %.2f\n", e.name.c_str(), e.somersault, e.twist, e.peakCom, e.flight, e.vz);
    if (app.opt.fps <= 0) return out.crashed ? 2 : 0;   // simulate only
    app.lastTimeline = tl; app.lastOutcome = out; app.lastLabel = label;
    app.state = State::DemoPlay;
    app.showHelp = false;
    app.setTrackEnd(takeoffEdge(tl));
    const double t0 = std::max(tl.t0(), app.opt.from);
    const double t1 = app.opt.to > 0 ? app.opt.to : tl.t1() + 0.8;
    int n = 0;
    const double step = app.opt.slow / app.opt.fps;
    for (double t = t0; t <= t1 + 1e-9; t += step, ++n) {
        Sample s = tl.at(t);
        app.t = t;
        Camera c = app.cam.update(s, n == 0 ? 10.0 : step);
        app.renderer.draw(s, c);
        if (app.opt.hud) app.drawHud();
        char path[512];
        std::snprintf(path, sizeof path, "%s/frame_%04d.png", app.opt.shotsDir.c_str(), n);
        app.saveShot(path);
    }
    std::printf("wrote %d frames to %s\n", n, app.opt.shotsDir.c_str());
    return out.crashed ? 2 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    App app;
    Options& o = app.opt;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--shots") o.shotsDir = next();
        else if (a == "--fps") o.fps = std::stod(next());
        else if (a == "--from") o.from = std::stod(next());
        else if (a == "--to") o.to = std::stod(next());
        else if (a == "--demo") o.demo = parsePass(next());
        else if (a == "--live") o.live = true;
        else if (a == "--takeoff") o.takeoff = next();
        else if (a == "--script") o.script = next();
        else if (a == "--cam") o.cam = std::stoi(next());
        else if (a == "--slow") o.slow = std::stod(next());
        else if (a == "--no-hud") o.hud = false;
        else if (a == "--elite") o.elite = true;
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &o.width, &o.height);
        else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 1; }
    }
    const bool headless = !o.shotsDir.empty();

    if (!glfwInit()) { std::fprintf(stderr, "glfwInit failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    if (headless) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    app.win = glfwCreateWindow(o.width, o.height, "Power Tumbling", nullptr, nullptr);
    if (!app.win) { std::fprintf(stderr, "cannot create an OpenGL 3.3 window\n"); return 1; }
    glfwMakeContextCurrent(app.win);
    if (!gladLoadGL(glfwGetProcAddress)) { std::fprintf(stderr, "cannot load OpenGL\n"); return 1; }
    glfwSwapInterval(1);
    std::string err;
    if (!app.renderer.init(&err) || !app.hud.init()) { std::fprintf(stderr, "renderer: %s\n", err.c_str()); return 1; }
    int fbw, fbh;
    glfwGetFramebufferSize(app.win, &fbw, &fbh);
    app.renderer.resize(fbw, fbh);
    app.cam.mode = o.cam;

    if (headless) {
        const int rc = capture(app);
        glfwTerminate();
        return rc;
    }

    gApp = &app;
    glfwSetKeyCallback(app.win, keyCb);
    glfwSetFramebufferSizeCallback(app.win, sizeCb);
    double prev = glfwGetTime();
    app.frameWall = prev;
    while (!glfwWindowShouldClose(app.win)) {
        glfwPollEvents();   // key callbacks stamp events relative to frameWall
        const double now = glfwGetTime();
        const double dt = std::min(0.1, now - prev);
        prev = now;
        const Sample s = app.update(dt);
        app.frameWall = now;
        const Camera c = app.cam.update(s, dt);
        app.renderer.draw(s, c);
        app.drawHud();
        glfwSwapBuffers(app.win);
    }
    glfwTerminate();
    return 0;
}
