#include "frontend.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

using score::fixed;
using Face = Hud::Face;
using Align = Hud::Align;

namespace {
#ifdef TUMBLE_FREESTYLE
constexpr bool kFreestyle = true;    // on the title screen (CMakeLists.txt: not in the downloads yet)
#else
constexpr bool kFreestyle = false;
#endif
constexpr Ink kNight{0.085f, 0.065f, 0.19f, 1}, kChalk{0.98f, 0.97f, 1.0f, 1}, kDusk{0.74f, 0.71f, 0.87f, 1};
constexpr Ink kSun{1.0f, 0.74f, 0.18f, 1}, kRed{1.0f, 0.45f, 0.40f, 1}, kMint{0.38f, 0.92f, 0.76f, 1};

double ease(double x) { x = std::clamp(x, 0.0, 1.0); return 1 - std::pow(1 - x, 3); }

const char* levelName(int l) { return l == 0 ? "Easy" : l == 1 ? "Medium" : "Hard"; }

std::string ordinal(int n) { return std::to_string(n) + (n == 1 ? "st" : n == 2 ? "nd" : n == 3 ? "rd" : "th"); }

// The pass behind the title screen, done by the autopilot.
Recording titlePass() {
    using tumble::SkillId;
    auto run = LiveRun::freePlay(SkillId::Whip, true);
    run->setAutoSequence({SkillId::Whip, SkillId::DoubleLayout, SkillId::Whip, SkillId::Whip, SkillId::Whip, SkillId::TripleBackTuck});
    run->goAtOnce();
    std::vector<KeyEvent> none;
    while (!run->done() && run->time() < 15) run->advance(run->time() + 0.1, none, 1e9);
    Recording r;
    r.tl = run->timeline();
    r.out = run->outcome();
    r.trackEnd = run->trackEnd();
    r.extraRun = run->extraRun();
    return r;
}
}  // namespace

void Frontend::init(Host h) {
    host_ = std::move(h);
    data_ = save::load();
    controls::load(data_.keys);
    host_.muted(data_.muted);
    if (data_.level < 0 || data_.level > 2) data_.level = data_.elite ? 2 : 1;
    if (std::getenv("TUMBLE_LEVEL")) data_.level = LiveRun::level();   // tests: this level, not the saved one
    if (host_.level) host_.level(data_.level);
    else host_.elite(data_.elite);
    host_.keyHelp(data_.keyHelp);
    host_.camera(data_.camera, data_.zoom);
    enter(!data_.careers.empty());
    seed_ = uint32_t(std::time(nullptr));
    titleSoon_ = std::async(std::launch::async, titlePass);
    if (const char* s = std::getenv("TUMBLE_SEED")) {   // tests: the same opponents, and the title pass from the first frame
        seed_ = uint32_t(std::atoi(s));
        titleSoon_.wait();
    }
    open(Screen::Title);
}

// ---------------------------------------------------------------- flow
void Frontend::open(Screen s) {
    screen_ = s;
    opened_ = false;
    since_ = 0;
    sel_ = 0;
    sure_ = -1;   // (another setup may be in that line now)
    items_.clear();
    rects_.clear();
    auto add = [&](std::string l, std::string n, std::function<void()> f, bool done = false) { items_.push_back({std::move(l), std::move(n), std::move(f), done}); };
    if (s == Screen::Title) {
        contest_.stop();
        const int n = int(lessons().size()), done = __builtin_popcount(data_.free.lessonsDone & ((1u << n) - 1));
        auto learn = [this] { enterFree(); open(Screen::Lessons); };
        const std::string learned = done == 0 ? "One key at a time, in " + std::to_string(n) + " short lessons." : std::to_string(done) + " of " + std::to_string(n) + " lessons done.";
        const bool first = done == 0 && data_.free.passes == 0 && data_.careers.empty();
        if (first) add("Learn the controls", learned, learn);
        if (data_.careers.empty()) add("Career", "Start on the air track as a club tumbler and work your way up to the World final.", [this] { renaming_ = 0; open(Screen::Name); });
        else add("Career", data_.careers.size() == 1 ? his().name + ", " + career::rank(his().state) + "." : std::to_string(data_.careers.size()) + " careers. Last played: " + his().name + ", " + career::rank(his().state) + ".",
                 [this] { if (data_.careers.size() == 1) { enterCareer(data_.current); open(Screen::Career); } else open(Screen::Careers); });
        add("Free play", "The world-class tumbler on any track. Nothing to earn, everything open.", [this] { enterFree(); open(Screen::Free); });
        if (kFreestyle) add("Freestyle", "Mini-tramps, plateaus and a double mini: pick a setup or build your own.", [this] { enterFree(); setupCam_ = false; open(Screen::Setups); });
        if (!first) add("Learn the controls", learned, learn);
        if (board::Board::there()) add("Scoreboard", "The best free-play passes of everybody, and yours if you send one.", [this] { boardLevel_ = LiveRun::level(); boardAt_ = 0; open(Screen::Board); });
        add("Settings", "Sound, help and full screen.", [this] { open(Screen::Settings); });
        add("Quit", "", [this] { host_.quit(); });
    } else if (s == Screen::Career) {
        contest_.stop();
        const auto& c = his();
        const auto& cr = c.state;
        const int n = int(lessons().size()), done = __builtin_popcount(c.lessonsDone & ((1u << n) - 1));
        int cheapest = 0, next = 0;
        for (int v : cr.steps) if (const int p = career::price(v); p && (!cheapest || p < cheapest)) cheapest = p;
        while (next < career::kEvents && career::medal(c.place[next])) ++next;
        add("Training", std::string("In your local gym, on the ") + (cr.airTrack || !cr.trackOpen ? "air track" : "eight-skill track") + ". Every pass earns XP.", [this] { ready(Mode::Training); });
        add("Competition", next == career::kEvents ? "You have a medal in every one of them." : "Next medal to win: " + std::string(Competition::events()[next].name) + ".", [this] { open(Screen::Events); });
        add("Upgrades", !cheapest ? "Every quality is at its best." : cr.xp >= cheapest ? std::to_string(cr.xp) + " XP to spend." : std::to_string(cr.xp) + " XP, the next upgrade costs " + std::to_string(cheapest) + ".", [this] { open(Screen::Upgrades); });
        add("Lessons", std::to_string(done) + " of " + std::to_string(n) + " done. Each one pays XP the first time.", [this] { open(Screen::Lessons); });
        add("Your tumbler", "Man or woman, hair, clothes, and a style of your own.", [this] { open(Screen::Tumbler); });
        add("Best passes", c.best.empty() ? "The best passes of this career and their replays." : "Your best is " + fixed(c.best.front().total, 1) + ".", [this] { open(Screen::Best); });
        add("All careers", "Play another one, start a new one, rename or delete.", [this] { open(Screen::Careers); });
    } else if (s == Screen::Careers) {
        for (const auto& c : data_.careers) {
            const int id = c.id;
            if (id == data_.current) sel_ = int(items_.size());
            add(c.name, "", [this, id] { enterCareer(id); open(Screen::Career); });
        }
        const bool full = int(data_.careers.size()) >= save::kCareers;
        add("New career", full ? "There is room for " + std::to_string(save::kCareers) + ". Delete one first." : "A new tumbler, from the air track up. The others stay as they are.",
            [this, full] { if (!full) { renaming_ = 0; open(Screen::Name); } });
        items_.back().locked = full;
    } else if (s == Screen::Name) {
        name_.clear();
        for (const auto& c : data_.careers) if (c.id == renaming_) name_ = c.name;
        add(renaming_ ? "Keep this name" : "Start the career", "", [this] { nameDone(); });
    } else if (s == Screen::Forget) {   // renaming_: the one in question
        add("Keep it", "", [this] { back(); });
        add("Delete it", "Its levels, medals, best passes and replays are gone for good.", [this] {
            if (career_ && data_.current == renaming_) enterFree();
            save::forget(data_, renaming_);
            open(data_.careers.empty() ? Screen::Title : Screen::Careers);
        });
    } else if (s == Screen::Free) {
        add("Tumble", "In your local gym, as you like. Every pass gets a score.", [this] { ready(Mode::Training); });
        add(std::string("Track: ") + (data_.freeAir ? "air track" : "eight-skill track"), data_.freeAir ? "Higher and slower, and a pass is five skills." : "The real one, as in the big competitions.", [this] {
            data_.freeAir = !data_.freeAir;
            keep();
            open(Screen::Free);
            sel_ = 1;
        });
        add("Your tumbler", "Man or woman, hair, clothes, and a style of your own.", [this] { open(Screen::Tumbler); });
        add("Best passes", data_.free.best.empty() ? "Your best passes in free play and their replays." : "Your best is " + fixed(data_.free.best.front().total, 1) + ".", [this] { open(Screen::Best); });
    } else if (s == Screen::Lessons) {
        const auto& ls = lessons();
        for (int i = 0; i < int(ls.size()); ++i)
            add(ls[i].name, ls[i].goal, [this, i] { lesson_ = i; ready(Mode::Lesson); }, book().lessonsDone >> ls[i].bit & 1);
        while (sel_ + 1 < int(items_.size()) && items_[sel_].done) ++sel_;   // the next one to do
    } else if (s == Screen::Upgrades) {
        for (int i = 0; i < career::kQualities; ++i)
            add(career::qualities()[i].name, career::qualities()[i].what, [this, i] {
                if (!career::train(his().state, i)) return;
                bought_ = clock_;
                opened_ = career::opensTrack(his().state, his().place);
                keep();
                if (opened_) { open(Screen::Upgrades); sel_ = i; opened_ = true; }   // (the line below it has changed)
            });
        const bool may = his().state.trackOpen;
        std::string need;
        for (const auto& m : career::missing(his().state, his().place)) need += (need.empty() ? "" : ", ") + m;
        add(std::string("Training on: ") + (his().state.airTrack || !may ? "air track" : "eight-skill track"),
            may ? "The air track sends his saltos higher and gives you more time for every key, and a pass is five skills. The eight-skill track is the real one, as in the big competitions." : "To open the eight-skill track you still need: " + need + ".", [this] {
            if (!his().state.trackOpen) return;
            his().state.airTrack = !his().state.airTrack;
            keep();
            const int at = sel_;
            open(Screen::Upgrades);
            sel_ = at;
        });
        items_.back().locked = !may;
    } else if (s == Screen::Events) {
        const auto& ev = Competition::events();
        for (int i = 0; i < int(ev.size()); ++i) {
            const int p = his().place[i];
            if (const std::string why = career::lockedBecause(his().state, his().place, i); !why.empty()) {
                add(ev[i].name, std::string(ev[i].about) + " " + why, [] {});
                items_.back().locked = true;
                continue;
            }
            add(ev[i].name, std::string(venueLook(ev[i].venue).name) + ". " + ev[i].about + (p ? " Your best place: " + ordinal(p) + "." : "") + " You play on " + levelName(LiveRun::level()) + (LiveRun::level() == 0 ? ", which pays less XP" : LiveRun::level() == 2 ? ", which pays more XP" : "") + ", see Settings.", [this, i] { contest_.start(i, seed_++); ready(Mode::Contest); }, p == 1);
        }
    } else if (s == Screen::Best) {
        for (const auto& b : book().best) {
            const uint32_t id = b.id;
            add(fixed(b.total, 1), b.skills, [this, id] { if (save::readReplay(folder(), id, stored_)) watch(&stored_, Screen::Best); });
        }
    } else if (s == Screen::Board) {
        board_.look(boardLevel_);
        boardSeen_ = board_.changes();
        for (const auto& r : board_.rows(boardLevel_)) add(fixed(r.total, 1), r.skills, [this, r] { board_.play(r); });
        sel_ = std::clamp(boardAt_, 0, std::max(0, int(items_.size()) - 1));
    } else if (s == Screen::Send) {
        add("Send as " + board::text(board_.name()), "", [this] { board_.send(last_.keys); last_.keys.clear(); sent_ = true; back(); });
        add("Another name", "", [this] { board_.rename(); open(Screen::Send); sel_ = 1; });
        add("Don't send", "", [this] { back(); });
    } else if (s == Screen::Settings) {
        auto set = [&](std::string l, std::string n, std::function<void()> f) {
            add(std::move(l), std::move(n), [this, f] { const int at = sel_; f(); keep(); open(Screen::Settings); sel_ = at; });
        };
        set(std::string("Sound: ") + (data_.muted ? "off" : "on"), "The track and the mat.", [this] { data_.muted = !data_.muted; host_.muted(data_.muted); });
        set("Camera: " + host_.cameraName(), controls::name(controls::Act::Camera) + " changes it during a pass, " + controls::name(controls::Act::Zoom) + " and the mouse wheel zoom.", [this] { host_.nextCamera(); });
        {
            static const char* names[] = {"Easy", "Medium", "Hard"};
            static const char* what[] = {"Wide timing windows: a press near the landing still gives a high takeoff, and a kick-out a bit off still lands. Kick-out cue, twists rounded. 30 % less XP in a career.",
                                         "A little tighter than Easy. Kick-out cue, twists rounded to the whole turn.",
                                         "Tight windows as at the Worlds. No kick-out cue: time it from his body. Twists are not rounded. 40 % more XP in a career."};
            const int lv = std::clamp(data_.level, 0, 2);
            set(std::string("Difficulty: ") + names[lv], what[lv], [this] {
                data_.level = (std::clamp(data_.level, 0, 2) + 1) % 3; data_.elite = data_.level == 2;
                if (host_.level) host_.level(data_.level); else host_.elite(data_.elite);
            });
        }
        set(std::string("Lessons: ") + (data_.lessonSlow ? "slowed down" : "full speed"), "Slowed down gives you time to find the keys.", [this] { data_.lessonSlow = !data_.lessonSlow; });
        set(std::string("List of keys during a pass: ") + (data_.keyHelp ? "shown" : "hidden"), controls::name(controls::Act::Help) + " shows and hides it too.", [this] { data_.keyHelp = !data_.keyHelp; host_.keyHelp(data_.keyHelp); });
        if (up_.possible())
            set(std::string("Look for updates: ") + (data_.updates ? "on" : "off"), "You have version " + update::ownVersion() + ". At the start the game asks the download page whether there is a newer one. Nothing about you is sent.", [this] { data_.updates = !data_.updates; lookForUpdates(); });
        add("Full screen or window", "F11 does the same.", [this] { host_.fullscreen(); });
        add("Controls", controls::changed() ? "Your own keys. Change any of them, or go back to the default ones." : "Choose your own keys for everything in a pass.", [this] { open(Screen::Controls); });
    } else if (s == Screen::Controls) {
        capture_ = -1;
        for (int i = 0; i < controls::kActs; ++i)
            add(controls::info(controls::Act(i)).label, controls::info(controls::Act(i)).about, [this, i] { capture_ = i; said_.clear(); });
        add("Back to the default keys", "Every key as it was at the start.", [this] { controls::reset(); keepKeys(); said_ = "All keys are back to the default ones."; });
        add("Back", "", [this] { back(); });
    } else if (s == Screen::Tumbler) {
        show_.stop();
        openTumbler();
    } else if (s == Screen::Setups) {
        show_.stop();
        openSetups();
    } else if (s == Screen::Pause) {
        add("Go on", "", [this] { screen_ = Screen::None; });
        if (mode_ != Mode::Contest) add("Start over", "", [this] { startAgain(); });
        add(mode_ == Mode::Contest ? "Leave the competition" : "Back to the menu", mode_ == Mode::Contest ? "It counts as not finished." : "", [this] { back(); });
    }
    if (overHall()) {
        if (!show_.running() && !title_.tl.s.empty()) { host_.track(title_.trackEnd, title_.extraRun, false); show_.start(&title_, true); }
    } else if (s != Screen::Replay) show_.stop();
}

void Frontend::openAt(Screen s, const std::string& label) {
    open(s);
    for (size_t i = 0; i < items_.size(); ++i) if (items_[i].label == label) sel_ = int(i);
}

bool Frontend::overHall() const {
    switch (screen_) {
        case Screen::None: case Screen::Pause: case Screen::Result: case Screen::Table: case Screen::Replay: case Screen::Tumbler: case Screen::Setups: case Screen::Builder: case Screen::Send: return false;
        default: return true;
    }
}

// The name is typed: a new career goes on with how its tumbler looks.
void Frontend::nameDone() {
    if (renaming_) {
        for (auto& c : data_.careers) if (c.id == renaming_) { if (const std::string n = save::cleanName(name_); !n.empty()) c.name = n; save::store(c); }
        open(Screen::Careers);
        for (size_t i = 0; i < data_.careers.size(); ++i) if (data_.careers[i].id == renaming_) sel_ = int(i);
        return;
    }
    enterCareer(save::newCareer(data_, name_).id);
    open(Screen::Tumbler);
}

void Frontend::ready(Mode m) {
    mode_ = m;
    show_.stop();
    screen_ = Screen::None;
    since_ = 0;
    held_ = {};
    dress(ownTumbler());
    host_.stand();
    host_.speed(1.0);
}

double Frontend::pace(const LiveRun* live) const {
    if (!live || screen_ != Screen::None || mode_ != Mode::Lesson || !data_.lessonSlow || lessons()[lesson_].whole) return 1;
    const Lesson& l = lessons()[lesson_];
    if (live->passOver() || (!l.second && l.at > 0 && live->currentElement() > l.at)) return 1;   // the lesson is over
    return 1 - 0.45 * std::clamp((live->time() + 0.6) / 0.5, 0.0, 1.0);
}

// Slides the camera sideways and down without turning it: he moves to the
// right and up in the picture.
Camera Frontend::framed(Camera c, const Sample& shown) {
    float right = 0, up = 0;   // of the height of the picture
    if (screen_ == Screen::Tumbler) c = cameraTumbler(shown);
    if (screen_ == Screen::Setups) c = cameraSetup();
    if (screen_ == Screen::Builder) c = cameraBuilder();
    switch (screen_) {
        case Screen::Title: case Screen::Career: case Screen::Careers: case Screen::Name: case Screen::Forget: case Screen::Free:
        case Screen::Upgrades: case Screen::Events: case Screen::Settings: case Screen::Best: right = 0.36f; break;
        case Screen::Controls: right = 0.10f; break;
        case Screen::Lessons: right = 0.02f; break;
        case Screen::Tumbler: right = 0.40f; break;
        case Screen::Setups: right = 0.32f; up = 0.16f; break;
        case Screen::Board: right = 0.36f; break;
        case Screen::Result: case Screen::Send: right = 0.10f; up = 0.20f; break;
        case Screen::Table: right = 0.55f; break;
        case Screen::Replay: up = 0.05f; break;
        case Screen::None:
            if (!host_.running()) right = 0.30f;
            else if (mode_ == Mode::Lesson) up = -0.15f * std::clamp((c.at.z - 1.25f) / 0.6f, 0.f, 1.f);   // high up he must not be behind the cue
            break;
        default: break;
    }
    if (screen_ != Screen::None && screen_ != Screen::Replay && screen_ != Screen::Setups && screen_ != Screen::Builder) c.dof = screen_ == Screen::Tumbler ? 1.4f : 2.f;   // the picture behind a menu
    if (right == 0 && up == 0) return c;
    const gfx::V3 to = c.at - c.eye;
    const float tall = 2 * gfx::length(to) * std::tan(c.fovy / 2);
    const gfx::V3 r = gfx::normalize(gfx::cross(to, {0, 0, 1})), by = r * (-right * tall) + gfx::V3{0, 0, -up * tall};
    c.at += by;
    c.eye += gfx::V3{by.x, by.y, 0};   // (not down: the track must not come between)
    c.at.z = std::max(c.at.z, 0.f);
    return c;
}

void Frontend::back() {
    switch (screen_) {
        case Screen::Pause: case Screen::Result: case Screen::None: {
            const Mode m = mode_;
            host_.stand();
            host_.speed(1.0);
            contest_.stop();
            open(m == Mode::Lesson ? Screen::Lessons : m == Mode::Freestyle ? Screen::Setups : hub());
            break;
        }
        case Screen::Replay: {
            const Screen to = replayFrom_;
            show_.stop();
            if (to == Screen::Result) { lay(last_); screen_ = to; since_ = 99; }   // no second reveal
            else open(to);
            break;
        }
        case Screen::Send: screen_ = Screen::Result; since_ = 99; break;
        case Screen::Board: openAt(Screen::Title, "Scoreboard"); break;
        case Screen::Controls: openAt(Screen::Settings, "Controls"); break;
        case Screen::Settings: openAt(Screen::Title, "Settings"); break;
        case Screen::Free: openAt(Screen::Title, "Free play"); break;
        case Screen::Setups: openAt(Screen::Title, "Freestyle"); break;
        case Screen::Career: case Screen::Careers: openAt(Screen::Title, "Career"); break;
        case Screen::Name: case Screen::Forget: open(data_.careers.empty() ? Screen::Title : Screen::Careers); break;
        case Screen::Lessons: if (career_) openAt(Screen::Career, "Lessons"); else openAt(Screen::Title, "Learn the controls"); break;
        case Screen::Upgrades: openAt(hub(), "Upgrades"); break;
        case Screen::Events: openAt(hub(), "Competition"); break;
        case Screen::Best: openAt(hub(), "Best passes"); break;
        case Screen::Tumbler: openAt(hub(), career_ && his().passes == 0 ? "Training" : "Your tumbler"); break;   // (a new career starts here)
        default: open(Screen::Title);
    }
}

// The local gym for free training and lessons, each competition in its own
// hall. The list of competitions shows the hall of the one looked at.
int Frontend::venue() const {
    const auto& ev = Competition::events();
    switch (screen_) {
        case Screen::Replay: return watched_;
        case Screen::Events: return ev[std::clamp(sel_, 0, int(ev.size()) - 1)].venue;
        case Screen::Lessons: case Screen::Tumbler: return kGym;
        case Screen::Setups: case Screen::Builder: return kWorlds;
        default: return overHall() ? int(kWorlds) : home();
    }
}

// The equipment a pass was done on, back in the hall.
void Frontend::lay(const Recording& r) {
    if (r.setup) host_.lay(*r.setup, r.setupX);
    else host_.track(r.trackEnd, r.extraRun, r.airTrack);
}

void Frontend::watch(const Recording* r, Screen from) {
    watched_ = r->venue;
    replayFrom_ = from;
    lay(*r);
    show_.start(r, false);
    screen_ = Screen::Replay;
    since_ = 0;
}

void Frontend::takeRecords(const Recording& r) {
    save::Book& b = book();
    ++b.passes;
    b.stuck += r.out.stuck && !r.out.crashed;
    auto better = [&](save::Record& have, double v, const std::string& skill, const std::string& text) {
        if (v <= have.value + 0.005) return;
        if (have.value > 0) news_.push_back(text);
        have = {v, skill};
    };
    save::Record high = b.highest, hard = b.hardest, fast = b.fastest;
    for (size_t i = 0; i < card_.elements.size(); ++i) {
        const auto& e = card_.elements[i];
        if (!e.notCounted.empty()) continue;
        if (e.somersaults > 0 && e.height > high.value) high = {e.height, e.name};
        if (e.somersaults > 0 && e.worth > hard.value) hard = {e.worth, e.name};
    }
    for (const auto& e : r.out.elements) if (e.vx > fast.value) fast = {e.vx, e.name};
    better(b.hardest, hard.value, hard.skill, "Your hardest skill so far: " + hard.skill + ", " + fixed(hard.value, 1));
    better(b.highest, high.value, high.skill, "Your highest salto so far: " + fixed(high.value, 2) + " m");
    better(b.fastest, fast.value, fast.skill, "Your fastest pass so far: " + fixed(fast.value, 1) + " m/s");
}

void Frontend::passOver(Recording r, bool counts) {
    // free play always has the same judges: equal passes, equal marks, also on the scoreboard
    r.seed = mode_ == Mode::Training && !career_ ? score::kFreePlayJudges : seed_++;
    r.venue = home();
    last_ = std::move(r);
    counts_ = counts;
    if (mode_ == Mode::Freestyle) last_.out.skills = std::max<int>(1, int(last_.out.elements.size()));   // as many skills as the setup has room for
    const bool contest = counts && mode_ == Mode::Contest && contest_.active();
    card_ = score::judge(last_.out, last_.tl, last_.trackEnd, last_.seed, contest ? &contest_.used() : nullptr, mode_ != Mode::Contest);
    // for the scoreboard: a whole pass, on one level, that he stood
    if (mode_ != Mode::Training || career_ || last_.airTrack || !counts || card_.fell || card_.total <= 0 || easiest_ != LiveRun::level()) last_.keys.clear();
    sent_ = false;
    news_.clear();
    gain_ = {};
    rank_ = -1;
    looked_ = -1;
    tableNext_ = contest;
    if (counts && mode_ != Mode::Freestyle) {   // (off trampolines everything is higher: no records, no list, no XP)
        takeRecords(last_);
        if (mode_ == Mode::Lesson) {
            lessonOk_ = lessonPassed(lessons()[lesson_], last_.out, card_.onMat, lessonWhy_);
            const uint32_t bit = 1u << lessons()[lesson_].bit;
            if (lessonOk_ && career_ && !(book().lessonsDone & bit)) gain_ = career::forLesson();
            if (lessonOk_) { book().lessonsDone |= bit; data_.free.lessonsDone |= bit; }   // (learned in a career is learned)
        } else if (card_.total > 0) {
            save::Best b;
            b.total = card_.total; b.D = card_.D; b.E = card_.E;
            b.when = (long long)std::time(nullptr);
            b.skills = score::skillList(last_.out);
            b.level = easiest_;
            rank_ = save::addBest(book(), folder(), b, last_);
        }
        if (contest) {
            contestLevel_ = contest_.round() == 0 ? easiest_ : std::min(contestLevel_, easiest_);
            contest_.finishPass(card_);
        }
        if (mode_ != Mode::Lesson && ownTumbler()) {
            gain_ = career::forPass(his().state, card_, easiest_);
        }
        if (career_) career::earn(his().state, gain_);
        keep();
    }
    host_.speed(1.0);
    open(Screen::Result);
}

void Frontend::update(double dt, const LiveRun*) {
    clock_ += dt;
    since_ += dt;
    if (titleSoon_.valid() && titleSoon_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        title_ = titleSoon_.get();
        if (overHall() && !title_.tl.s.empty()) { host_.track(title_.trackEnd, title_.extraRun, false); show_.start(&title_, true); }
    }
    if (screen_ == Screen::Replay && show_.over()) back();
    if (screen_ == Screen::Tumbler) updateTumbler(dt);
    if (screen_ == Screen::Title) updateButton();
    if (screen_ == Screen::Board) {
        if (board_.played(stored_)) { boardAt_ = sel_; watch(&stored_, Screen::Board); }
        else if (board_.changes() != boardSeen_) { boardAt_ = sel_; const int sure = sure_; open(Screen::Board); sure_ = sure; }
    }
    if (screen_ == Screen::Builder) updateBuilder(dt);
}

// Last in the list, so that nothing moves under the player's hand when it appears.
// The download goes on during a pass; the game only restarts from the title screen.
void Frontend::updateButton() {
    using S = update::Updater::State;
    const S s = up_.state();
    if (s == S::Ready && up_.install()) { host_.quit(); return; }
    const bool wanted = data_.updates && (s == S::Available || s == S::Loading || s == S::Ready || s == S::Failed);
    if (wanted != (!items_.empty() && items_.back().apart)) {
        if (wanted) {
            items_.push_back({"", "", [this] { if (up_.byHand()) up_.openPage(); else up_.load(); }});
            items_.back().apart = true;
        } else {
            items_.pop_back();
            sel_ = std::min(sel_, int(items_.size()) - 1);
        }
    }
    if (!wanted) return;
    Item& it = items_.back();
    it.label = s == S::Loading ? "Updating " + std::to_string(int(up_.progress() * 100)) + " %" : s == S::Ready ? "Restarting" : s == S::Failed && !up_.byHand() ? "Try again" : "Update game";
    it.note = s == S::Loading ? "You can go on playing. The game restarts when you are back here."
            : s == S::Ready ? ""
            : up_.byHand() ? "Opens the download page, where you get version " + up_.version() + ". Your progress stays."
                           : "Downloads version " + up_.version() + ", then the game restarts. Your progress stays.";
}

// ---------------------------------------------------------------- input
bool Frontend::key(int k, bool down) {
    if (controls::is(controls::Act::Tuck, k)) held_.left = down;
    if (controls::is(controls::Act::Straight, k)) held_.up = down;
    if (controls::is(controls::Act::Pike, k)) held_.down = down;
    if (controls::is(controls::Act::Twist, k)) held_.shift = down;
    if (screen_ == Screen::Controls && capture_ >= 0) return keyControls(down ? k : -1);
    if (k == GLFW_KEY_F11) { if (down) host_.fullscreen(); return true; }
    if (screen_ == Screen::None) {
        if (k != GLFW_KEY_ESCAPE || !down) return false;
        if (host_.running()) open(Screen::Pause);
        else back();
        return true;
    }
    if (screen_ == Screen::Builder) return keyBuilder(k, down);
    if (!down) return true;
    const bool enter = k == GLFW_KEY_ENTER || k == GLFW_KEY_KP_ENTER;
    if (screen_ == Screen::Replay) {
        if (k == GLFW_KEY_SPACE) show_.pause();
        else if (k == GLFW_KEY_LEFT) show_.wind(-0.5);
        else if (k == GLFW_KEY_RIGHT) show_.wind(0.5);
        else if (k == GLFW_KEY_UP) show_.faster(1);
        else if (k == GLFW_KEY_DOWN) show_.faster(-1);
        else if (k == GLFW_KEY_C) show_.nextView();
        else if (k == GLFW_KEY_ESCAPE || enter || k == GLFW_KEY_P) back();
        return true;
    }
    if (screen_ == Screen::Result) {
        const int n = int(card_.elements.size());
        if (k == GLFW_KEY_P) watch(&last_, Screen::Result);
        else if (k == GLFW_KEY_LEFT) looked_ = looked_ < 0 ? n - 1 : std::max(0, looked_ - 1);
        else if (k == GLFW_KEY_RIGHT) looked_ = looked_ < 0 ? 0 : std::min(n - 1, looked_ + 1);
        else if (tableNext_) {
            if (enter || k == GLFW_KEY_SPACE) {
                open(Screen::Table);
                tableNext_ = false;
                gain_ = {};
                // the competition is over for him: XP for his place
                if (contest_.round() == 1 || contest_.place() > 4) {
                    // (the first final gives places too: fifth to eighth)
                    const int ev = contest_.event(), place = contest_.place();
                    if (his().place[ev] == 0 || place < his().place[ev]) his().place[ev] = place;
                    opened_ = career::opensTrack(his().state, his().place);
                    gain_ = career::forPlace(ev, place, contest_.round() == 1);
                    career::byLevel(gain_, contestLevel_);
                    career::earn(his().state, gain_);
                    keep();
                }
            }
        }
        else if (k == GLFW_KEY_ESCAPE) back();
        else if (k == GLFW_KEY_S && canSend()) open(Screen::Send);
        else if (k == GLFW_KEY_U && mode_ == Mode::Training && career_) { host_.stand(); open(Screen::Upgrades); }
        else if (counts_ && mode_ == Mode::Lesson && enter) {
            if (lessonOk_ && lesson_ + 1 < int(lessons().size())) { ++lesson_; open(Screen::Lessons); sel_ = lesson_; }
            else if (lessonOk_) back();
            else startAgain();
        } else if (k == GLFW_KEY_SPACE) startAgain();
        else if (enter || k == GLFW_KEY_R) ready(mode_);
        return true;
    }
    if (screen_ == Screen::Table) {
        if (enter || k == GLFW_KEY_SPACE || k == GLFW_KEY_ESCAPE) {
            const int ev = contest_.event();
            if (contest_.goOn()) { ready(Mode::Contest); return true; }
            host_.stand();
            open(Screen::Events);
            sel_ = ev;
        }
        return true;
    }
    if (screen_ == Screen::Tumbler) return keyTumbler(k);
    if (screen_ == Screen::Setups) return keySetups(k);
    if (screen_ == Screen::Board && keyBoard(k)) return true;
    if (screen_ == Screen::Controls) said_.clear();
    if (screen_ == Screen::Name && k == GLFW_KEY_SPACE) return true;   // a letter here, see text()
    if (screen_ == Screen::Name && k == GLFW_KEY_BACKSPACE) {
        while (!name_.empty() && (name_.back() & 0xC0) == 0x80) name_.pop_back();   // (the second byte of a letter)
        if (!name_.empty()) name_.pop_back();
        return true;
    }
    if (screen_ == Screen::Careers && sel_ < int(data_.careers.size()) && (k == GLFW_KEY_R || k == GLFW_KEY_BACKSPACE || k == GLFW_KEY_DELETE)) {
        renaming_ = data_.careers[size_t(sel_)].id;
        open(k == GLFW_KEY_R ? Screen::Name : Screen::Forget);
        return true;
    }
    const int n = int(items_.size());
    if (k == GLFW_KEY_ESCAPE) {
        if (screen_ == Screen::Pause) screen_ = Screen::None;
        else if (screen_ != Screen::Title) back();
    } else if (n == 0) {
        return true;
    } else if (k == GLFW_KEY_DOWN) sel_ = (sel_ + 1) % n;
    else if (k == GLFW_KEY_UP) sel_ = (sel_ + n - 1) % n;
    else if (enter || k == GLFW_KEY_SPACE) { const auto go = items_[sel_].go; go(); }
    return true;
}

void Frontend::text(unsigned int c) {
    if (screen_ != Screen::Name || since_ == 0) return;   // (since_ 0: the letter of the key that opened the screen)
    std::string s;
    if (c < 0x80) s = std::string(1, char(c));
    else if (c < 0x800) s = {char(0xC0 | c >> 6), char(0x80 | (c & 0x3F))};
    const std::string kept = save::cleanName(name_ + s);
    if (c == ' ') { if (!name_.empty() && name_.back() != ' ' && int(kept.size()) < save::kNameLength) name_ += ' '; }   // (cleanName takes a last space off)
    else name_ = kept;
}

void Frontend::mouseMove(float x, float y) {
    if (screen_ == Screen::Builder) { moveBuilder(x, y); return; }
    mx_ = x; my_ = y;
    if (screen_ == Screen::Tumbler) { hoverTumbler(); return; }
    if (screen_ == Screen::None || screen_ == Screen::Replay || screen_ == Screen::Result || screen_ == Screen::Table) return;
    for (size_t i = 0; i < rects_.size() && i < items_.size(); ++i) {
        const Rect& r = rects_[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h && sel_ != int(i)) { sel_ = int(i); if (screen_ == Screen::Setups) lookAtSetup(); }
    }
}

void Frontend::mouseClick() {
    if (screen_ == Screen::Tumbler) { clickTumbler(); return; }
    if (screen_ == Screen::Builder) { clickBuilder(); return; }
    if (screen_ == Screen::None || screen_ == Screen::Replay || screen_ == Screen::Result || screen_ == Screen::Table) return;
    for (size_t i = 0; i < rects_.size() && i < items_.size(); ++i) {
        const Rect& r = rects_[i];
        if (mx_ >= r.x && mx_ < r.x + r.w && my_ >= r.y && my_ < r.y + r.h) { const auto go = items_[i].go; go(); return; }
    }
}

void Frontend::mouseRelease() {
    if (screen_ == Screen::Builder) releaseBuilder();
}

// ---------------------------------------------------------------- drawing
// Everything is laid out on a picture 1080 high; u = one of those pixels.
void Frontend::shade(Hud& h) const {
    const float W = float(h.width()), H = float(h.height());
    h.shade(0, 0, W * 0.75f, H, kNight.alpha(0.93f), kNight.alpha(0.0f));
}

void Frontend::list(Hud& h, float x, float y, float size, float gap, float width) {
    rects_.clear();
    for (int i = 0; i < int(items_.size()); ++i) {
        const bool on = i == sel_;
        const float hh = size * 1.12f;
        if (items_[i].apart) { rects_.push_back({}); continue; }
        rects_.push_back({x - size * 0.3f, y, width, hh});
        if (on) h.box(x - size * 0.3f, y, h.width(items_[i].label, size, Face::Display) + size * 0.65f, hh, size * 0.08f, kChalk);
        h.type(x, y + hh * 0.78f, items_[i].label, size, Face::Display, items_[i].locked ? (on ? kNight.alpha(0.55f) : kDusk.alpha(0.5f)) : on ? kNight : kChalk.alpha(0.88f));
        y += hh + gap;
    }
}

void Frontend::hints(Hud& h, const std::vector<std::pair<std::string, std::string>>& keys) const {
    const float u = h.height() / 1080.f, kh = 34 * u;
    float x = 90 * u;
    const float y = h.height() - 62 * u;
    for (const auto& k : keys) {
        x += h.keycap(x, y, kh, k.first, false) + 12 * u;
        x += h.type(x, y + kh * 0.72f, k.second, 24 * u, Face::Body, kChalk) + 34 * u;
    }
}

// What the chosen item does; on a narrow window in several lines, the last one at y.
void Frontend::note(Hud& h, float x, float y) const {
    if (sel_ >= int(items_.size())) return;
    const float u = h.height() / 1080.f;
    const auto lines = h.wrap(items_[sel_].note, h.width() - 2 * x, 28 * u, Face::Body);
    y -= 36 * u * float(std::max<size_t>(lines.size(), 1) - 1);
    for (const auto& l : lines) { h.type(x, y, l, 28 * u, Face::Body, kDusk); y += 36 * u; }
}

void Frontend::drawTitle(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u;
    shade(h);
    h.type(x, 214 * u, "Power", 190 * u, Face::Display, kChalk);
    h.type(x, 368 * u, "Tumbling", 190 * u, Face::Display, kChalk);
    list(h, x, 436 * u, 46 * u, 7 * u, 620 * u);
    note(h, x, h.height() - 80 * u);
    drawUpdate(h);
}

// Top right: the button of a new version, and what became of the last update.
void Frontend::drawUpdate(Hud& h) {
    const float u = h.height() / 1080.f, right = h.width() - 90 * u;
    const bool button = !items_.empty() && items_.back().apart && rects_.size() == items_.size();
    if (button) {
        const Item& it = items_.back();
        const bool on = sel_ + 1 == int(items_.size());
        const float w = std::max(330 * u, h.width(it.label, 56 * u, Face::Display) + 72 * u);
        const Rect r{right - w, 64 * u, w, 84 * u};
        rects_.back() = r;
        if (on) h.frame(r.x - 8 * u, r.y - 8 * u, r.w + 16 * u, r.h + 16 * u, 18 * u, 4 * u, kChalk);
        const bool loading = up_.state() == update::Updater::State::Loading;
        h.box(r.x, r.y, r.w, r.h, 12 * u, loading ? kChalk : kSun);
        if (loading) h.box(r.x, r.y, std::max(24 * u, r.w * float(up_.progress())), r.h, 12 * u, kSun);   // fills up
        h.type(r.x + r.w / 2, r.y + 61 * u, it.label, 56 * u, Face::Display, kNight, Align::Center);
    }
    std::string s = up_.said();
    if (s.empty() && button) s = "Version " + up_.version() + " is ready.";
    if (s.empty() || (!button && clock_ > 15)) return;
    float y = (button ? 192 : 100) * u;
    for (const auto& l : h.wrap(s, 620 * u, 28 * u, Face::Body)) { h.type(right, y, l, 28 * u, Face::Body, kChalk, Align::Right); y += 36 * u; }
}

void Frontend::drawMenu(Hud& h, const std::string& title) {
    const float u = h.height() / 1080.f, x = 90 * u;
    shade(h);
    const float room = h.width() - 2 * x;   // (the name of a career can be long)
    h.type(x, 190 * u, title, 120 * u * std::min(1.f, room / h.width(title, 120 * u, Face::Display)), Face::Display, kChalk);
    list(h, x, 270 * u, 58 * u, 12 * u, 900 * u);
    note(h, x, h.height() - 110 * u);
    hints(h, {{"Enter", "Choose"}, {"Esc", "Back"}});
}

// A key goes down while an action waits for its new key (-1: a key came up).
bool Frontend::keyControls(int k) {
    if (k < 0) return true;
    const controls::Act a = controls::Act(capture_);
    const std::string what = controls::info(a).label;
    if (k == GLFW_KEY_ESCAPE) { said_ = what + " stays on " + controls::names(a) + "."; capture_ = -1; return true; }
    if (controls::reserved(k)) { said_ = "Esc, Enter, F1 to F5 and F11 stay as they are. Press another key for " + what + ", or Esc."; return true; }
    const controls::Act from = controls::set(a, k);
    keepKeys();
    said_ = what + " is on " + controls::keyName(k) + " now.";
    if (from != controls::Act::Count && from != a)
        said_ += " " + std::string(controls::info(from).label) + " had it, and is on " + controls::names(from) + " instead.";
    capture_ = -1;
    return true;
}

// Two columns: the keys of a pass, the keys for any time; below, back to the
// defaults. The menus themselves always go by the arrows, Enter and Esc.
void Frontend::drawControls(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, W = float(h.width()), H = float(h.height());
    shade(h);
    h.shade(0, 0, W, H, kNight.alpha(0.55f), kNight.alpha(0.55f));
    h.type(x, 170 * u, "Controls", 110 * u, Face::Display, kChalk);
    const float colW = std::min(760 * u, (W - 3 * x) / 2), row = 50 * u, top = 290 * u;
    const int pass = int(controls::Act::Reset);
    rects_.assign(items_.size(), Rect{});
    auto line = [&](int i, float cx, float y) {
        const bool on = i == sel_, waiting = i == capture_;
        rects_[i] = {cx - 14 * u, y - row * 0.72f, colW, row};
        if (on) h.box(cx - 14 * u, y - row * 0.72f, colW, row - 4 * u, 6 * u, waiting ? kSun : kChalk);
        const Ink ink = on ? kNight : kChalk.alpha(0.9f);
        h.type(cx, y, items_[i].label, 30 * u, Face::Body, ink);
        if (i < controls::kActs) {
            const std::string k = waiting ? "press a key" : controls::names(controls::Act(i));
            h.type(cx + colW - 30 * u, y, k, 30 * u, Face::Body, on ? kNight : kSun, Align::Right);
        }
    };
    h.type(x, top - 46 * u, "In a pass", 34 * u, Face::Display, kDusk);
    h.type(x * 2 + colW, top - 46 * u, "Any time", 34 * u, Face::Display, kDusk);
    for (int i = 0; i < pass; ++i) line(i, x, top + row * float(i));
    for (int i = pass; i < controls::kActs; ++i) line(i, x * 2 + colW, top + row * float(i - pass));
    for (int i = controls::kActs; i < int(items_.size()); ++i) line(i, x, top + row * float(pass + 1 + i - controls::kActs));
    float y = H - 150 * u;
    const std::string say = capture_ >= 0 ? "Press the new key for " + std::string(controls::info(controls::Act(capture_)).label) + ". Esc keeps " + controls::names(controls::Act(capture_)) + "."
                                          : said_;
    if (!say.empty()) h.type(x, y, say, 30 * u, Face::Body, kSun);
    y += 44 * u;
    if (sel_ < int(items_.size()) && capture_ < 0) h.type(x, y, items_[sel_].note, 28 * u, Face::Body, kDusk);
    hints(h, {{"Enter", "Change"}, {"Esc", "Back"}});
}

// The menu of a career: whose it is and how far he is, then what to do.
void Frontend::drawCareer(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u;
    const auto& c = his();
    shade(h);
    h.type(x, 190 * u, c.name, 120 * u, Face::Display, kChalk);
    float px = x;
    px += h.type(px, 262 * u, std::to_string(c.state.xp) + " XP", 48 * u, Face::Display, kMint) + 28 * u;
    px += h.type(px, 260 * u, career::rank(c.state), 30 * u, Face::Body, kChalk) + 28 * u;
    const int medals = int(std::count_if(c.place.begin(), c.place.end(), career::medal));
    h.type(px, 260 * u, std::to_string(medals) + " of " + std::to_string(career::kEvents) + " medals", 30 * u, Face::Body, kDusk);
    list(h, x, 320 * u, 58 * u, 12 * u, 620 * u);
    note(h, x, h.height() - 110 * u);
    hints(h, {{"Enter", "Choose"}, {"Esc", "Main menu"}});
}

void Frontend::drawCareers(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u;
    h.shade(0, 0, float(h.width()), float(h.height()), kNight.alpha(0.94f), kNight.alpha(0.45f));
    h.type(x, 190 * u, "Careers", 120 * u, Face::Display, kChalk);
    list(h, x, 270 * u, 54 * u, 13 * u, 1240 * u);
    for (size_t i = 0; i < data_.careers.size() && i < rects_.size(); ++i) {
        const auto& c = data_.careers[i];
        const float base = rects_[i].y + rects_[i].h * 0.72f;
        const Ink ink = int(i) == sel_ ? kChalk : kDusk;
        const int medals = int(std::count_if(c.place.begin(), c.place.end(), career::medal));
        h.type(x + 700 * u, base, career::rank(c.state), 30 * u, Face::Body, ink);
        h.type(x + 1110 * u, base, std::to_string(medals) + (medals == 1 ? " medal" : " medals"), 30 * u, Face::Body, ink, Align::Right);
        h.type(x + 1270 * u, base, std::to_string(c.state.xp) + " XP", 34 * u, Face::Narrow, kMint, Align::Right);
    }
    note(h, x, h.height() - 110 * u);
    if (sel_ < int(data_.careers.size())) hints(h, {{"Enter", "Play"}, {"R", "Rename"}, {"Backspace", "Delete"}, {"Esc", "Back"}});
    else hints(h, {{"Enter", "Choose"}, {"Esc", "Back"}});
}

void Frontend::drawName(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, top = 290 * u;
    shade(h);
    h.type(x, 190 * u, renaming_ ? "Rename" : "New career", 120 * u, Face::Display, kChalk);
    h.type(x, top, "Type a name for your tumbler", 30 * u, Face::Body, kDusk);
    h.box(x, top + 30 * u, 900 * u, 110 * u, 10 * u, kChalk);
    float size = 72 * u, w = h.width(name_, size, Face::Display);
    if (w > 830 * u) { size *= 830 * u / w; w = 830 * u; }
    if (name_.empty()) h.type(x + 46 * u, top + 110 * u, "Name", size, Face::Display, kNight.alpha(0.28f));
    else h.type(x + 30 * u, top + 110 * u, name_, size, Face::Display, kNight);
    if (std::fmod(clock_, 1.0) < 0.55) h.box(x + 34 * u + w, top + 48 * u, 4 * u, 74 * u, 0, kNight);
    list(h, x, top + 190 * u, 58 * u, 12 * u, 620 * u);
    hints(h, {{"Enter", renaming_ ? "Keep" : "Start"}, {"Esc", "Back"}});
}

void Frontend::drawLessons(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u;
    shade(h);
    h.type(x, 190 * u, "Learn the controls", 120 * u, Face::Display, kChalk);
    list(h, x + 54 * u, 250 * u, 48 * u, 11 * u, 700 * u);
    for (size_t i = 0; i < rects_.size(); ++i) {   // number, or a tick when done
        const Rect& r = rects_[i];
        const float cx = x + 10 * u, cy = r.y + r.h / 2;
        if (items_[i].done) {
            h.line(cx - 9 * u, cy, cx - 2 * u, cy + 8 * u, 5 * u, kMint);
            h.line(cx - 2 * u, cy + 8 * u, cx + 12 * u, cy - 10 * u, 5 * u, kMint);
        } else h.type(cx, cy + 11 * u, std::to_string(i + 1), 34 * u, Face::Display, kDusk, Align::Center);
    }
    // the chosen lesson, on the right
    const Lesson& l = lessons()[sel_];
    const float px = h.width() - 800 * u, pw = 710 * u, py = 262 * u;
    std::vector<std::vector<std::string>> steps;
    float ph = 190 * u;
    for (const char* s : l.how) { steps.push_back(h.wrap(controls::text(s), pw - 130 * u, 28 * u, Face::Body)); ph += steps.back().size() * 37 * u + 14 * u; }
    ph += 80 * u;
    h.box(px, py, pw, ph, 14 * u, kNight.alpha(0.90f));
    h.type(px + 40 * u, py + 76 * u, l.name, 60 * u, Face::Display, kChalk);
    h.type(px + 40 * u, py + 120 * u, controls::text(l.goal), 28 * u, Face::Body, kSun);
    float y = py + 186 * u;
    for (size_t i = 0; i < steps.size(); ++i) {
        h.type(px + 40 * u, y, std::to_string(i + 1), 34 * u, Face::Display, kDusk);
        for (const auto& ln : steps[i]) { h.type(px + 86 * u, y, ln, 28 * u, Face::Body, kChalk); y += 37 * u; }
        y += 14 * u;
    }
    float kx = px + 40 * u;
    for (const char* k : l.keys) kx += h.keycap(kx, y - 4 * u, 50 * u, controls::text(k), false) + 16 * u;
    hints(h, {{"Enter", "Start the lesson"}, {"Esc", "Back"}});
}

// "+86 XP" and what it was for.
void Frontend::drawGain(Hud& h, float x, float y, const career::Gain& g) {
    const float u = h.height() / 1080.f;
    const float w = h.type(x, y + 30 * u, "+" + std::to_string(g.total) + " XP", 48 * u, Face::Display, kMint) + 24 * u;
    std::string s;
    for (const auto& p : g.parts) s += (s.empty() ? "" : ",  ") + p.first + " " + std::to_string(p.second);
    float ly = y + 28 * u;
    for (const auto& l : h.wrap(s, 760 * u - w, 26 * u, Face::Body)) { h.type(x + w, ly, l, 26 * u, Face::Body, kDusk); ly += 32 * u; }
}

void Frontend::drawUpgrades(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u;
    const auto& c = his().state;
    h.shade(0, 0, float(h.width()), float(h.height()), kNight.alpha(0.94f), kNight.alpha(0.45f));
    h.type(x, 176 * u, "Upgrades", 120 * u, Face::Display, kChalk);
    const float xw = h.type(x, 262 * u, std::to_string(c.xp) + " XP", 64 * u, Face::Display, kMint) + 24 * u;
    h.type(x + xw, 260 * u, std::string("to spend.  ") + career::rank(c) + ", " + std::to_string(career::stepsDone(c)) + " of " + std::to_string(career::kQualities * career::kSteps) + " steps", 28 * u, Face::Body, kDusk);
    list(h, x, 306 * u, 52 * u, 16 * u, 1160 * u);
    for (int i = 0; i < career::kQualities && i < int(rects_.size()); ++i) {
        const Rect& r = rects_[i];
        const int have = c.steps[i], p = career::price(have);
        const float bx = x + 400 * u, bw = 42 * u, by = r.y + r.h / 2 - 11 * u;
        for (int k = 0; k < career::kSteps; ++k) {
            const bool fresh = i == sel_ && k == have - 1 && clock_ - bought_ < 0.6;
            const float grow = fresh ? 6 * u * float(1 - (clock_ - bought_) / 0.6) : 0;
            if (!c.trackOpen && k == career::kTrackNeeds[i] - 1 && k >= have) h.frame(bx + k * (bw + 8 * u) - 4 * u, by - 4 * u, bw + 8 * u, 30 * u, 6 * u, 3 * u, kMint);   // so far for the eight-skill track
            h.box(bx + k * (bw + 8 * u), by - grow, bw, 22 * u + 2 * grow, 4 * u, k < have ? (fresh ? kChalk : kSun) : kChalk.alpha(i == sel_ && k == have ? 0.34f : 0.16f));
        }
        h.type(x + 1130 * u, r.y + r.h * 0.72f, p ? std::to_string(p) + " XP" : "Best", 36 * u, Face::Narrow, !p ? kMint : c.xp >= p ? kChalk : kDusk.alpha(0.6f), Align::Right);
    }
    // the chosen one in words
    float y = 868 * u;
    if (sel_ < career::kQualities) h.type(x, y, career::qualities()[sel_].feel, 34 * u, Face::Body, kSun);
    y += 44 * u;
    if (sel_ < int(items_.size())) for (const auto& l : h.wrap(items_[sel_].note, 1160 * u, 28 * u, Face::Body)) { h.type(x, y, l, 28 * u, Face::Body, kChalk); y += 38 * u; }
    const int p = sel_ < career::kQualities ? career::price(c.steps[sel_]) : 0;
    if (opened_) h.type(x + 620 * u, 176 * u, "The eight-skill track is open!", 64 * u, Face::Display, kSun);
    else if (!c.trackOpen) h.type(x + 620 * u, 176 * u, "Green frame: needed for the eight-skill track", 26 * u, Face::Body, kMint);
    const std::string does = sel_ >= career::kQualities ? (sel_ < int(items_.size()) && items_[sel_].locked ? "Locked" : "Change") : !p ? "At its best" : c.xp >= p ? "Buy for " + std::to_string(p) + " XP" : std::to_string(p - c.xp) + " XP missing";
    hints(h, {{"Enter", does}, {"Esc", "Back"}});
}

void Frontend::drawBest(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u;
    h.shade(0, 0, float(h.width()), float(h.height()), kNight.alpha(0.94f), kNight.alpha(0.70f));
    h.type(x, 190 * u, "Best passes", 120 * u, Face::Display, kChalk);
    if (items_.empty()) {
        h.type(x, 300 * u, "No passes yet. Finish one and it is kept here with its replay.", 32 * u, Face::Body, kChalk);
        hints(h, {{"Esc", "Back"}});
        return;
    }
    list(h, x, 262 * u, 54 * u, 14 * u, h.width() - 180 * u);
    for (size_t i = 0; i < rects_.size() && i < book().best.size(); ++i) {
        const auto& b = book().best[i];
        const Rect& r = rects_[i];
        const float base = r.y + r.h * 0.72f;
        h.type(x + 170 * u, base, b.skills, 30 * u, Face::Body, int(i) == sel_ ? kChalk : kDusk);
        char day[32] = "";
        const std::time_t w = std::time_t(b.when);
        if (const std::tm* tm = std::localtime(&w)) std::strftime(day, sizeof day, "%d %b %Y", tm);
        const float rx = h.width() - 100 * u;
        h.type(rx, base, day, 28 * u, Face::Narrow, kDusk, Align::Right);
        if (b.level >= 0) h.type(rx - 430 * u, base, levelName(b.level), 28 * u, Face::Narrow, kDusk, Align::Right);
        h.type(rx - 180 * u, base, "D " + fixed(b.D, 1) + "   E " + fixed(b.E, 1), 28 * u, Face::Narrow, kDusk, Align::Right);
    }
    float rx = x;
    const float ry = h.height() - 122 * u;
    auto rec = [&](const char* what, const save::Record& r, int dec, const char* unit, bool skill) {
        if (r.value <= 0) return;
        rx += h.type(rx, ry, what, 26 * u, Face::Body, kDusk) + 10 * u;
        rx += h.type(rx, ry, fixed(r.value, dec) + unit + (skill ? " " + r.skill : ""), 26 * u, Face::Body, kChalk) + 44 * u;
    };
    rec("Highest", book().highest, 2, " m", true);
    rec("Hardest", book().hardest, 1, "", true);
    rec("Fastest", book().fastest, 1, " m/s", false);
    hints(h, {{"Enter", "Watch the replay"}, {"Esc", "Back"}});
}

bool Frontend::keyBoard(int k) {
    const bool asked = sure_ == 0;
    sure_ = -1;
    if (k == GLFW_KEY_LEFT || k == GLFW_KEY_RIGHT) {
        boardLevel_ = (boardLevel_ + (k == GLFW_KEY_LEFT ? 2 : 1)) % 3;
        boardAt_ = 0;
        open(Screen::Board);
        return true;
    }
    if (k != GLFW_KEY_BACKSPACE || !board_.sentAny()) return false;
    if (asked) board_.forget();
    else sure_ = 0;
    return true;
}

// A list per level; as many lines as there is room for, round the chosen one.
void Frontend::drawBoard(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, W = float(h.width());
    h.shade(0, 0, W, float(h.height()), kNight.alpha(0.94f), kNight.alpha(0.70f));
    h.type(x, 170 * u, "Scoreboard", 120 * u, Face::Display, kChalk);
    float tx = x;
    for (int l = 0; l < 3; ++l) tx += h.type(tx, 236 * u, levelName(l), 44 * u, Face::Display, l == boardLevel_ ? kSun : kDusk.alpha(0.6f)) + 34 * u;
    if (const std::string s = board_.news(boardLevel_); !s.empty()) h.type(tx + 20 * u, 234 * u, s, 28 * u, Face::Body, kMint);
    const auto rows = board_.rows(boardLevel_);
    rects_.assign(items_.size(), Rect{});
    constexpr int kLines = 11;
    const int n = std::min(int(rows.size()), int(items_.size())), from = std::clamp(sel_ - kLines / 2, 0, std::max(0, n - kLines));
    const float size = 46 * u, hh = 58 * u;
    for (int i = from; i < std::min(n, from + kLines); ++i) {
        const board::Row& r = rows[size_t(i)];
        const bool on = i == sel_;
        const float y = 268 * u + hh * float(i - from), base = y + hh * 0.70f;
        rects_[size_t(i)] = {x - 14 * u, y, W - 2 * x + 28 * u, hh};
        if (on) h.box(x - 14 * u, y, W - 2 * x + 28 * u, hh - 4 * u, 6 * u, kChalk.alpha(0.16f));
        const Ink ink = r.you ? kSun : on ? kChalk : kDusk;
        h.type(x + 46 * u, base, std::to_string(i + 1), 34 * u, Face::Narrow, kDusk, Align::Right);
        h.type(x + 70 * u, base, items_[size_t(i)].label, size, Face::Display, r.you ? kSun : kChalk);
        h.type(x + 210 * u, base, board::text(r.name), 30 * u, Face::Body, ink);
        char day[32] = "";
        const std::time_t w = std::time_t(r.sent);
        if (const std::tm* tm = std::localtime(&w)) std::strftime(day, sizeof day, "%d %b %Y", tm);
        const float right = W - x;
        h.type(right, base, day, 28 * u, Face::Narrow, kDusk, Align::Right);
        h.type(right - 170 * u, base, "D " + fixed(r.D, 1) + "   E " + fixed(r.E, 1), 28 * u, Face::Narrow, kDusk, Align::Right);
        const float sx = x + 610 * u, room = right - 400 * u - sx;
        const auto skills = h.wrap(r.skills, room, 26 * u, Face::Narrow);
        if (!skills.empty()) h.type(sx, base, skills[0] + (skills.size() > 1 ? " ..." : ""), 26 * u, Face::Narrow, ink);
    }
    std::string s = board_.said();
    if (sure_ == 0) s = "Press Backspace again to delete all your passes from the scoreboard.";
    else if (s.empty() && n == 0) s = board_.loaded(boardLevel_) ? "Nobody is on this list yet." : "Asking for the list ...";
    if (!s.empty()) h.type(x, h.height() - 110 * u, s, 30 * u, Face::Body, kSun);
    std::vector<std::pair<std::string, std::string>> keys;
    if (n) keys.push_back({"Enter", "Watch the pass"});
    keys.push_back({"Left", ""});
    keys.push_back({"Right", "Other difficulty"});
    if (board_.sentAny()) keys.push_back({"Backspace", "Delete my passes"});
    keys.push_back({"Esc", "Back"});
    hints(h, keys);
}

void Frontend::drawSend(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u;
    h.shade(0, 0, float(h.width()), float(h.height()), kNight.alpha(0.94f), kNight.alpha(0.70f));
    h.type(x, 190 * u, "Send to the scoreboard", 120 * u, Face::Display, kChalk);
    float y = 262 * u;
    for (const auto& l : h.wrap("Everybody can see the scoreboard. It gets a made-up nickname, the keys you pressed, your difficulty, the version of the game and today's date. Nothing else about you is kept, "
                                "and you can delete your passes there at any time.", 1100 * u, 30 * u, Face::Body)) { h.type(x, y, l, 30 * u, Face::Body, kDusk); y += 42 * u; }
    list(h, x, y + 20 * u, 58 * u, 12 * u, 900 * u);
    hints(h, {{"Enter", "Choose"}, {"Esc", "Back"}});
}

// The pass as it was flown: the way of his centre of mass along the track, in
// true proportion, with every element's marks under its own arc.
void Frontend::drawFlight(Hud& h, float x, float y, float w, float ht, double grown) {
    const float u = h.height() / 1080.f;
    const Timeline& tl = last_.tl;
    if (card_.elements.empty() || tl.s.empty()) return;
    const double xa = card_.elements.front().x0 - 1.4, xb = std::max(last_.trackEnd + 4.0, tl.s.back().com.x + 0.6);
    double top = 0;
    for (const auto& e : card_.elements) top = std::max(top, last_.setup ? e.height + 1.0 : e.height);
    const float m = std::min(w / float(xb - xa), (ht - 160 * u) / float(0.92 * std::max(1.0, top)));   // pixels per metre, both ways (a short pass: as high as there is room)
    const float ground = y + ht - 118 * u;
    auto X = [&](double v) { return x + float(v - xa) * m; };
    auto Y = [&](double z) { return ground - float(std::max(0.0, z)) * m * 0.92f; };
    // track and mat
    if (last_.setup) for (size_t i = 0; i < last_.setup->pieces.size(); ++i) {   // what he went over, each piece at its height
        const double a = std::max(xa, last_.setupX + last_.setup->start(int(i))), b = last_.setupX + last_.setup->start(int(i)) + last_.setup->pieces[i].length;
        const bool mat = last_.setup->pieces[i].kind == tumble::PieceKind::Mat;
        if (b > a) h.line(X(a), Y(last_.setup->zAt(a - last_.setupX + 1e-6)) + 3 * u, X(b), Y(last_.setup->zAt(b - last_.setupX - 1e-6)) + 3 * u, 6 * u, mat ? kChalk.alpha(0.9f) : Ink{0.96f, 0.52f, 0.20f, 1});
    }
    else h.line(X(xa), ground + 3 * u, X(last_.trackEnd), ground + 3 * u, 6 * u, Ink{0.96f, 0.52f, 0.20f, 1});
    if (!last_.setup) h.box(X(last_.trackEnd), ground - 3 * u, X(xb) - X(last_.trackEnd), 14 * u, 2 * u, kChalk.alpha(0.9f));
    const double upTo = card_.elements.front().takeoff + (tl.t1() - card_.elements.front().takeoff) * grown;
    const int n = int(card_.elements.size());
    auto tone = [&](int i) {
        const auto& e = card_.elements[i];
        if (!e.notCounted.empty()) return kRed;
        double worst = 0;
        for (const auto& f : e.faults) worst += f.value;
        return worst >= 0.19 ? kRed : worst >= 0.05 ? kSun : kMint;
    };
    for (int i = 0; i < n; ++i) {
        const auto& e = card_.elements[i];
        const double t1 = i + 1 < n ? card_.elements[i + 1].takeoff : std::min(tl.t1(), e.land + 0.5);
        const bool on = i == looked_;
        const Ink c = tone(i);
        double px = 0, pz = 0, apex = e.height;
        for (int k = 0; k <= 28; ++k) {
            const double t = e.takeoff + (t1 - e.takeoff) * k / 28;
            if (t > upTo) break;
            const Sample s = tl.at(t);
            if (k) h.line(X(px), Y(pz), X(s.com.x), Y(s.com.z), (on ? 8 : 5) * u, c);
            px = s.com.x; pz = s.com.z;
            if (last_.setup) apex = std::max(apex, pz);   // (his height is counted from what he took off from)
        }
        if (e.land > upTo) continue;
        if (e.somersaults > 0) h.type(X((e.x0 + e.x1) / 2), Y(apex) - 14 * u, fixed(e.height, 1) + " m", 24 * u, Face::Narrow, kChalk, Align::Center);
        // marks below
        const float lo = i ? X(e.x0) : x, hi = i + 1 < n ? X(card_.elements[i + 1].x0) : x + w;
        const float cx = std::clamp(X((e.x0 + e.x1) / 2), lo, hi), room = std::clamp(hi - lo - 8 * u, 90 * u, 210 * u);
        if (on) h.box(cx - room / 2, ground + 18 * u, room, 98 * u, 6 * u, kChalk.alpha(0.14f));
        std::string name = e.name;
        const size_t cut = name.find(" - ");
        if (cut != std::string::npos) name = name.substr(0, cut);
        const auto lines = h.wrap(name, room, 23 * u, Face::Narrow);
        float ly = ground + 41 * u;
        for (size_t k = 0; k < lines.size() && k < 2; ++k) { h.type(cx, ly, lines[k], 23 * u, Face::Narrow, kChalk, Align::Center); ly += 23 * u; }
        ly = ground + 105 * u;
        if (e.notCounted.empty()) {
            const std::string d = fixed(e.difficulty + e.bonus, 1), x2 = "-" + fixed(e.deduction, 1);
            const float wd = h.width(d, 27 * u, Face::Narrow), wx = h.width(x2, 27 * u, Face::Narrow);
            const float sx = cx - (wd + wx + 12 * u) / 2;
            h.type(sx, ly, d, 27 * u, Face::Narrow, kChalk);
            h.type(sx + wd + 12 * u, ly, x2, 27 * u, Face::Narrow, c);
        } else h.type(cx, ly, "0", 27 * u, Face::Narrow, kRed, Align::Center);
    }
}

void Frontend::drawResult(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, W = float(h.width()), H = float(h.height());
    const double grown = ease((since_ - 0.2) / 1.6), shown = ease((since_ - 0.4) / 1.5);
    const bool lesson = counts_ && mode_ == Mode::Lesson;
    h.shade(0, 0, W * 0.62f, H, kNight.alpha(0.86f), kNight.alpha(0.0f));
    // the score
    float y = 200 * u;
    if (lesson) {
        h.type(x, 116 * u, lessons()[lesson_].name, 44 * u, Face::Display, kDusk);
        h.type(x, 212 * u, lessonOk_ ? "Lesson done" : "Not yet", 104 * u, Face::Display, lessonOk_ ? kMint : kChalk);
        y = 268 * u;
        for (const auto& l : h.wrap(controls::text(lessonWhy_), 760 * u, 32 * u, Face::Body)) { h.type(x, y, l, 32 * u, Face::Body, kChalk); y += 42 * u; }
        y += 14 * u;
        h.type(x, y, "Score " + fixed(card_.total, 1), 28 * u, Face::Body, kDusk);
    } else {
        const float big = 210 * u;
        const float w = h.type(x, 238 * u, fixed(card_.total * shown, 1), big, Face::Display, kChalk);
        if (counts_ && since_ > 1.7) {
            const std::string place = rank_ == 0 ? "Your best pass" : rank_ > 0 ? ordinal(rank_ + 1) + " on your list" : "";
            if (!place.empty()) h.type(x + w + 34 * u, 236 * u, place, 44 * u, Face::Display, kSun);
        }
        auto part = [&](float px, const std::string& a, const std::string& b, Ink c) {
            px += h.type(px, 300 * u, a, 30 * u, Face::Body, kDusk) + 12 * u;
            return px + h.type(px, 300 * u, b, 30 * u, Face::Body, c) + 34 * u;
        };
        float px = part(x, "Difficulty", fixed(card_.D, 1), kChalk);
        px = part(px, "Execution", fixed(card_.E, 1) + " of " + fixed(card_.maxE, 0), kChalk);
        if (card_.P > 0) part(px, "Penalty", "-" + fixed(card_.P, 1), kRed);
        y = 356 * u;
        const std::string head = card_.fell ? "Fall" : card_.landing.value <= 0 ? "Landing stuck" : card_.landing.text;
        h.type(x, y, head + (card_.landingDeduction > 0 ? ", -" + fixed(card_.landingDeduction, 1) : ""), 30 * u, Face::Body, card_.landing.value <= 0 && !card_.fell ? kMint : kRed);
        y += 42 * u;
        if (!card_.advice.empty() && card_.advice != card_.landing.text)
            for (const auto& l : h.wrap(card_.advice, 760 * u, 30 * u, Face::Body)) { h.type(x, y, l, 30 * u, Face::Body, kChalk); y += 40 * u; }
        for (const auto& s : news_) { h.type(x, y, s, 30 * u, Face::Body, kSun); y += 40 * u; }
    }
    if (const std::string s = board_.said(); sent_ && !s.empty())
        for (const auto& l : h.wrap(s, 760 * u, 30 * u, Face::Body)) { h.type(x, y, l, 30 * u, Face::Body, kMint); y += 40 * u; }
    if (counts_ && gain_.total > 0 && since_ > 1.2) drawGain(h, x, y + 12 * u, gain_);
    // the element looked at: its faults and the six marks
    const float bh = 400 * u, by = H - bh - 86 * u;
    if (looked_ >= 0 && looked_ < int(card_.elements.size())) {
        const auto& e = card_.elements[looked_];
        std::vector<std::string> ls;
        if (!e.notCounted.empty()) ls.push_back(std::string(1, char(std::toupper(e.notCounted[0]))) + e.notCounted.substr(1));
        for (const auto& f : e.faults) for (auto& l : h.wrap(f.text, 480 * u, 28 * u, Face::Body)) ls.push_back(l);
        if (ls.empty()) ls.push_back("Clean: only the usual small loss.");
        const float pw = 560 * u, ph = (176 + 38 * float(ls.size())) * u, px = W - pw - 60 * u, py = by - ph - 24 * u;
        h.box(px, py, pw, ph, 12 * u, kNight.alpha(0.97f));
        h.type(px + 36 * u, py + 62 * u, e.name, 48 * u, Face::Display, kChalk);
        float ly = py + 104 * u;
        for (const auto& l : ls) { h.type(px + 36 * u, ly, l, 28 * u, Face::Body, kChalk); ly += 38 * u; }
        ly += 24 * u;
        float jx = px + 36 * u + h.type(px + 36 * u, ly, "Six judges took", 26 * u, Face::Body, kDusk) + 20 * u;
        for (double m : e.marks) jx += h.type(jx, ly, fixed(m, 1), 28 * u, Face::Narrow, kChalk) + 16 * u;
    }
    // the pass: nearly solid, his legs are behind it
    h.box(0, by, W, H - by, 0, kNight.alpha(0.98f));
    drawFlight(h, x, by + 10 * u, W - 2 * x, bh - 14 * u, grown);
    if (tableNext_) hints(h, {{"Enter", "Table"}, {"P", "Replay"}, {"Right", "Marks per skill"}});
    else if (lesson) hints(h, {{"Enter", !lessonOk_ ? "Try again" : lesson_ + 1 < int(lessons().size()) ? "Next lesson" : "Done"}, {"Space", "Once more"}, {"P", "Replay"}, {"Right", "Marks per skill"}, {"Esc", "All lessons"}});
    else if (mode_ == Mode::Freestyle) hints(h, {{"Space", "Go again"}, {"P", "Replay"}, {"Right", "Marks per skill"}, {"Esc", "Setups"}});
    else if (career_) hints(h, {{"Space", "Go again"}, {"P", "Replay"}, {"Right", "Marks per skill"}, {"U", "Upgrades"}, {"Esc", "Menu"}});
    else if (canSend()) hints(h, {{"Space", "Go again"}, {"P", "Replay"}, {"Right", "Marks per skill"}, {"S", "Send to the scoreboard"}, {"Esc", "Menu"}});
    else hints(h, {{"Space", "Go again"}, {"P", "Replay"}, {"Right", "Marks per skill"}, {"Esc", "Menu"}});
}

void Frontend::drawTable(Hud& h) {
    const float u = h.height() / 1080.f, x = 90 * u, W = float(h.width());
    h.shade(0, 0, W, float(h.height()), kNight.alpha(0.95f), kNight.alpha(0.55f));
    const auto& t = contest_.table();
    const int place = contest_.place();
    const bool first = contest_.round() == 0;
    std::string head;
    if (first) head = place <= 4 ? "Through to the medal final" : ordinal(place) + " place";
    else head = place == 1 ? "Gold" : place == 2 ? "Silver" : place == 3 ? "Bronze" : "Fourth";
    h.type(x, 110 * u, std::string(Competition::events()[contest_.event()].name) + (first ? ", first final" : ", medal final"), 34 * u, Face::Body, kDusk);
    h.type(x, 214 * u, head, 120 * u, Face::Display, place == 1 && !first ? kSun : kChalk);
    float y = 300 * u;
    const float cD = x + 820 * u, cE = cD + 160 * u, cT = cE + 200 * u;
    h.type(cD, y, "Difficulty", 24 * u, Face::Body, kDusk, Align::Right);
    h.type(cE, y, "Execution", 24 * u, Face::Body, kDusk, Align::Right);
    h.type(cT, y, "Total", 24 * u, Face::Body, kDusk, Align::Right);
    y += 26 * u;
    for (size_t i = 0; i < t.size(); ++i) {
        const auto& r = t[i];
        const float rh = 62 * u;
        if (r.you) h.box(x - 24 * u, y, cT - x + 48 * u, rh, 6 * u, kChalk);
        const Ink a = r.you ? kNight : kChalk, b = r.you ? kNight.alpha(0.75f) : kDusk;
        const float base = y + rh * 0.69f;
        h.type(x, base, std::to_string(i + 1), 40 * u, Face::Display, a);
        h.type(x + 60 * u, base, r.name, 36 * u, Face::Body, a);
        h.type(x + 480 * u, base, r.country, 28 * u, Face::Narrow, b);
        if (r.fell) h.type(x + 560 * u, base, "Fall", 28 * u, Face::Narrow, r.you ? kNight : kRed);
        h.type(cD, base, fixed(r.D, 1), 34 * u, Face::Narrow, b, Align::Right);
        h.type(cE, base, fixed(r.E, 1), 34 * u, Face::Narrow, b, Align::Right);
        h.type(cT, base, fixed(r.total, 1), 40 * u, Face::Display, a, Align::Right);
        y += rh + 4 * u;
        if (first && i == 3) { h.line(x - 24 * u, y + 4 * u, cT + 24 * u, y + 4 * u, 3 * u, kSun); y += 12 * u; }   // the first four go on
    }
    if (first && place <= 4) h.type(x, y + 44 * u, "The medal final starts from zero. Saltos you have shown do not count again.", 28 * u, Face::Body, kChalk);
    if (gain_.total > 0) drawGain(h, x, y + (first ? 40 : 52) * u, gain_);
    if (opened_) h.type(x, y + (first ? 120 : 132) * u, "The eight-skill track is open to you now.", 40 * u, Face::Display, kSun);
    hints(h, {{"Enter", first && place <= 4 ? "Medal final" : "Finish"}});
}

void Frontend::drawReplay(Hud& h, const Sample& s) {
    const float u = h.height() / 1080.f, W = float(h.width()), H = float(h.height()), x = 90 * u;
    const Recording& r = replayFrom_ == Screen::Result ? last_ : stored_;
    const double t = show_.time();
    // the skill in the air
    const ElementResult* e = nullptr;
    for (const auto& q : r.out.elements) if (q.tTakeoff > 0 && t >= q.tTakeoff - 0.05 && t < q.tTakeoff + std::max(0.5, q.flight) + 0.25) e = &q;
    if (e && e->kind == 3) {
        const std::string facts = fixed(e->peakCom, 2) + " m high, " + fixed(e->flight, 2) + " s in the air";
        const float w = std::max(h.width(e->name, 64 * u, Face::Display), h.width(facts, 27 * u, Face::Body)) + 60 * u;
        h.box(x - 30 * u, H - 330 * u, w, 142 * u, 10 * u, kNight.alpha(0.86f));
        h.type(x, H - 262 * u, e->name, 64 * u, Face::Display, kChalk);
        h.type(x, H - 214 * u, facts, 27 * u, Face::Body, kDusk);
    }
    h.box(0, H - 150 * u, W, 150 * u, 0, kNight.alpha(0.86f));
    // the bar, with a mark for each skill
    const float bx = x, bw = W - 2 * x, by = H - 112 * u;
    auto X = [&](double v) { return bx + bw * float(std::clamp((v - show_.from()) / (show_.to() - show_.from()), 0.0, 1.0)); };
    h.line(bx, by, bx + bw, by, 6 * u, kDusk.alpha(0.35f));
    for (const auto& q : r.out.elements)
        if (q.kind == 3 && q.tTakeoff > 0) h.line(X(q.tTakeoff), by, X(q.tTakeoff + q.flight), by, 10 * u, kSun);
    h.line(bx, by, X(t), by, 6 * u, kChalk.alpha(0.9f));
    h.box(X(t) - 10 * u, by - 10 * u, 20 * u, 20 * u, 10 * u, kChalk);
    std::string sp = fixed(show_.speed(), 2);
    while (sp.back() == '0') sp.pop_back();
    if (sp.back() == '.') sp.pop_back();
    h.type(W - x, H - 38 * u, std::string(ReplayShow::viewName(show_.view())) + ", " + (show_.paused() ? "paused" : sp + "x"), 26 * u, Face::Body, kChalk, Align::Right);
    hints(h, {{"Space", show_.paused() ? "Play" : "Pause"}, {"Left", ""}, {"Right", "Wind"}, {"Up", ""}, {"Down", "Speed"}, {"C", "Camera"}, {"Esc", "Back"}});
    (void)s;
}

void Frontend::drawReady(Hud& h) {
    const float u = h.height() / 1080.f, W = float(h.width()), x = 90 * u;
    // solid behind the text, then out to the track
    h.shade(0, 0, W * 0.30f, float(h.height()), kNight.alpha(0.88f), kNight.alpha(0.84f));
    h.shade(W * 0.30f, 0, W * 0.34f, float(h.height()), kNight.alpha(0.84f), kNight.alpha(0.0f));
    float y = 190 * u;
    auto lines = [&](const std::string& s, Ink c) { for (const auto& l : h.wrap(s, 720 * u, 32 * u, Face::Body)) { h.type(x, y, l, 32 * u, Face::Body, c); y += 44 * u; } };
    h.type(x, 70 * u, mode_ == Mode::Contest && contest_.active() ? std::string(Competition::events()[contest_.event()].name) + ", " + venueLook(home()).name : mode_ == Mode::Freestyle ? "Freestyle" : venueLook(home()).name, 34 * u, Face::Body, kDusk);
    if (mode_ == Mode::Lesson) {
        const Lesson& l = lessons()[lesson_];
        h.type(x, y, l.name, 104 * u, Face::Display, kChalk);
        y += 66 * u;
        for (const char* s : l.how) { lines(controls::text(s), kChalk); y += 8 * u; }
    } else if (mode_ == Mode::Contest && contest_.active()) {
        h.type(x, y, contest_.round() == 0 ? "First final" : "Medal final", 120 * u, Face::Display, kChalk);
        y += 66 * u;
        lines(contest_.round() == 0 ? "You go last. The best four go on." : "You go last again. This one is for the medals.", kChalk);
        h.type(x, y + 118 * u, fixed(contest_.target(), 1), 130 * u, Face::Display, kSun);
        y += 164 * u;
        lines(contest_.round() == 0 ? "is the score to reach" : "leads", kDusk);
    } else if (mode_ == Mode::Freestyle) {
        h.type(x, y, setup_.name, 120 * u, Face::Display, kChalk);
        y += 66 * u;
        lines("He runs by himself. What you hold in the air decides what the salto becomes, as on the track.", kChalk);
        y += 26 * u;
        const std::pair<std::vector<const char*>, const char*> keys[] = {
            {{"Space"}, "Off the bed, or into a salto"}, {{"Left"}, "Tuck"}, {{"Left", "Down"}, "Pike"}, {{"Up"}, "Straight and tight"}, {{"Shift"}, "Tap: half twist. Hold: more"}};
        for (const auto& k : keys) {
            float kx = x;
            for (const char* c : k.first) kx += h.keycap(kx, y, 46 * u, controls::text(c), false) + 10 * u;
            h.type(std::max(x + 175 * u, kx + 20 * u), y + 34 * u, k.second, 30 * u, Face::Body, kChalk);
            y += 68 * u;
        }
        y += 34 * u;
        lines("Out of a front salto with a half he lands backwards and goes on into whips. Without it he goes into a round-off.", kDusk);
    } else {
        h.type(x, y, career_ ? "Training" : "Free play", 120 * u, Face::Display, kChalk);
        y += 66 * u;
        lines(controls::text("Space takes off into a salto. What you hold in the air decides what it becomes. Back handspring: ") + controls::name(controls::Act::Handspring) + ".", kChalk);
        y += 26 * u;
        const std::pair<std::vector<const char*>, const char*> keys[] = {
            {{"Left"}, "Tuck, spins fastest"}, {{"Up"}, "Straight and tight"}, {{"Left", "Down"}, "Pike"}, {{"Shift"}, "Twist, for as long as you hold it"},
            {{"Left", "Shift"}, "Twisting tuck. Let go of Shift early: full-in"}, {{"Up", "Shift"}, "Twisting straight. Hold both: full-full"}};
        for (const auto& k : keys) {
            float kx = x;
            for (const char* c : k.first) kx += h.keycap(kx, y, 46 * u, controls::text(c), false) + 10 * u;
            h.type(std::max(x + 175 * u, kx + 20 * u), y + 34 * u, controls::text(k.second), 30 * u, Face::Body, kChalk);
            y += 68 * u;
        }
        y += 34 * u;
        lines("Let go to open up for the landing.", kChalk);
        if (airTrack()) lines(!career_ || his().state.trackOpen ? "On the air track: five skills." : "On the air track: five skills. Medals and upgrades open the eight-skill track.", kSun);
        lines(!career_ ? "With the world-class tumbler. Nothing here counts for a career." : his().name + ", " + career::rank(his().state) + ", " + std::to_string(his().state.xp) + " XP", kDusk);
    }
    hints(h, {{controls::name(controls::Act::TakeOff), "Run"}, {controls::name(controls::Act::Camera), "Camera"}, {controls::name(controls::Act::Zoom), "Zoom"}, {"Esc", mode_ == Mode::Contest ? "Leave" : "Menu"}});
}

void Frontend::drawCue(Hud& h, const LiveRun& live, const Sample& shown) {
    if (lessons()[lesson_].whole && live.time() >= 0) return;   // the last lesson: no help
    Cue c = cue(live, shown);
    if (c.say.empty()) return;
    c.say = controls::text(c.say);
    const float u = h.height() / 1080.f, W = float(h.width()), kh = 60 * u, pad = 30 * u;
    const float tw = h.width(c.say, 50 * u, Face::Display);
    float kw = 0;
    for (const auto& k : c.keys) kw += h.keycapWidth(kh, controls::text(k)) + 14 * u;
    const float w = tw + kw + 2 * pad + (kw > 0 ? 14 * u : 0), x = (W - w) / 2, y = 34 * u, ht = 104 * u;
    h.box(x, y, w, ht, 12 * u, kNight.alpha(0.92f));
    if (c.now) h.frame(x, y, w, ht, 12 * u, 5 * u, kSun);
    float kx = x + pad;
    for (const auto& k : c.keys) {
        const bool down = k == "Left" ? held_.left : k == "Up" ? held_.up : k == "Shift" ? held_.shift : false;
        kx += h.keycap(kx, y + (ht - kh) / 2 - 3 * u, kh, controls::text(k), down || (c.now && !c.letGo && std::fmod(clock_, 0.3) < 0.15)) + 14 * u;
    }
    if (kw > 0) kx += 14 * u;
    h.type(kx, y + 69 * u, c.say, 50 * u, Face::Display, c.now ? kSun : kChalk);
}

void Frontend::draw(Hud& h, const LiveRun* live, const Sample& shown) {
    const float u = h.height() / 1080.f, W = float(h.width()), H = float(h.height());
    switch (screen_) {
        case Screen::Title: drawTitle(h); break;
        case Screen::Career: drawCareer(h); break;
        case Screen::Careers: drawCareers(h); break;
        case Screen::Name: drawName(h); break;
        case Screen::Forget: drawMenu(h, "Delete " + careerName(renaming_) + "?"); break;
        case Screen::Free: drawMenu(h, "Free play"); break;
        case Screen::Lessons: drawLessons(h); break;
        case Screen::Upgrades: drawUpgrades(h); break;
        case Screen::Events: drawMenu(h, "Competition"); break;
        case Screen::Best: drawBest(h); break;
        case Screen::Board: drawBoard(h); break;
        case Screen::Send: drawSend(h); break;
        case Screen::Settings: drawMenu(h, "Settings"); break;
        case Screen::Controls: drawControls(h); break;
        case Screen::Tumbler: drawTumbler(h); break;
        case Screen::Setups: drawSetups(h); break;
        case Screen::Builder: drawBuilder(h); break;
        case Screen::Pause:
            h.shade(0, 0, W, H, kNight.alpha(0.85f), kNight.alpha(0.35f));
            h.type(90 * u, 190 * u, "Paused", 120 * u, Face::Display, kChalk);
            list(h, 90 * u, 270 * u, 58 * u, 12 * u, 900 * u);
            if (sel_ < int(items_.size())) h.type(90 * u, H - 110 * u, items_[sel_].note, 28 * u, Face::Body, kDusk);
            hints(h, {{"Enter", "Choose"}, {"Esc", "Go on"}});
            break;
        case Screen::Result: drawResult(h); break;
        case Screen::Table: drawTable(h); break;
        case Screen::Replay: drawReplay(h, shown); break;
        case Screen::None:
            if (!host_.running()) drawReady(h);
            else if (mode_ == Mode::Lesson && live) drawCue(h, *live, shown);
            else if (mode_ == Mode::Contest && contest_.active()) {
                const std::string s = (contest_.round() == 0 ? "To go on: " : "To win: ") + fixed(contest_.target(), 1);
                const float w = h.width(s, 40 * u, Face::Display) + 48 * u;
                h.box((W - w) / 2, 28 * u, w, 62 * u, 8 * u, kNight.alpha(0.85f));
                h.type(W / 2, 73 * u, s, 40 * u, Face::Display, kChalk, Align::Center);
            }
            break;
    }
}
