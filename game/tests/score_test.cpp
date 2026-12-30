// Difficulty against the published FIG table, and the card's sums on made-up passes.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include "career.hpp"
#include "save.hpp"
#include "score.hpp"

using tumble::Shape;
static int fails = 0;
static void near(const char* what, double got, double want) {
    if (std::fabs(got - want) < 1e-6) return;
    std::printf("FAIL %s: %.3f, should be %.3f\n", what, got, want);
    ++fails;
}
static void yes(const char* what, bool ok) { if (!ok) { std::printf("FAIL %s\n", what); ++fails; } }

static ElementResult el(int kind, const char* name, double t, double som = 0, double tw = 0, Shape sh = Shape::Tuck) {
    ElementResult e;
    e.kind = kind; e.name = name; e.tTakeoff = t; e.flight = kind == 3 ? 1.1 : 0.4; e.somersault = som; e.twist = tw; e.shape = sh; e.peakCom = 2.5;
    return e;
}

// A pass played by hand (uneven frames, late key events) and the same one from its keys.
static void keys(bool airTrack, bool extraSteps) {
    LiveRun::whipHeight() = 1.1234567;
    auto run = LiveRun::freePlay(tumble::SkillId::Whip, true, {}, airTrack);
    const int salto = int(chooseFly(false, false, false, false, 1));
    std::vector<KeyEvent> now;
    if (!extraSteps) now.push_back({Key::Space, true, run->startTime() + 1.003, salto});
    int seen = -1, frame = 0;
    while (!run->done() && run->time() - run->startTime() < 40) {
        const double t = run->time();
        if (t > 0 && run->currentElement() != seen && !run->inContactNow()) {
            seen = run->currentElement();
            const double feet = t + run->timeToTouchdown();
            if (seen == run->skills() - 2)
                for (const KeyEvent& e : {KeyEvent{Key::Space, true, feet - 0.05, salto}, KeyEvent{Key::Left, true, feet + 0.05}, KeyEvent{Key::Shift, true, feet + 0.2},
                                          KeyEvent{Key::Shift, false, feet + 0.3}, KeyEvent{Key::Left, false, feet + 0.9}}) now.push_back(e);
        }
        run->advance(t + (++frame % 7 == 0 ? 0.043 : 0.0161), now, 1e9);
    }
    LiveRun::whipHeight() = 1;
    KeyLog k;
    const std::string text = keyLogText(*run->keyLog());
    yes("keys: readable", readKeyLog(text, k) && keyLogText(k) == text);
    LiveRun::level() = 2;   // what the game is set to does not matter
    const auto again = replayKeys(k);
    yes("keys: the game's own level is kept", LiveRun::level() == 2);
    LiveRun::level() = 1;
    const PassOutcome a = run->outcome(), b = again->outcome();
    yes("keys: a whole pass", int(a.elements.size()) == run->skills() && k.presses.size() >= 5);
    yes("keys: as many skills", a.elements.size() == b.elements.size());
    near("keys: ends at the same place", again->timeline().s.back().com.x, run->timeline().s.back().com.x);
    near("keys: the same score", score::judge(b, again->timeline(), again->trackEnd()).total, score::judge(a, run->timeline(), run->trackEnd()).total);
    yes("keys: cut off is refused", !readKeyLog(text.substr(0, text.size() - 4), k));
    yes("keys: junk is refused", !readKeyLog("", k) && !readKeyLog(text + "0 1 99 59000000\n", k) && !readKeyLog(text + "x", k));
}

int main() {
    LiveRun::level() = 1;
    keys(false, false);
    keys(false, true);
    keys(true, false);
    const Shape T = Shape::Tuck, P = Shape::Pike, S = Shape::Tight;
    struct { const char* n; int s, h; Shape sh; double v; } fig[] = {
        {"back tuck", 1, 0, T, 0.5}, {"back pike", 1, 0, P, 0.6}, {"back straight", 1, 0, S, 0.6}, {"half", 1, 1, S, 0.7},
        {"full", 1, 2, S, 0.9}, {"1 1/2", 1, 3, S, 1.1}, {"double full", 1, 4, S, 1.3}, {"triple full", 1, 6, S, 1.9},
        {"double tuck", 2, 0, T, 2.0}, {"double pike", 2, 0, P, 2.2}, {"double straight", 2, 0, S, 2.4},
        {"half-out tuck", 2, 1, T, 2.2}, {"half-out straight", 2, 1, S, 2.6}, {"full-in tuck", 2, 2, T, 2.4}, {"full-in pike", 2, 2, P, 2.6},
        {"full-in straight", 2, 2, S, 2.8}, {"full-in half-out straight", 2, 3, S, 3.2}, {"full-full tuck", 2, 4, T, 3.2}, {"full-full pike", 2, 4, P, 3.4},
        {"full-full straight", 2, 4, S, 3.6}, {"Miller tuck", 2, 6, T, 4.4}, {"Miller", 2, 6, S, 4.8}, {"Killer", 2, 8, S, 6.4},
        {"triple tuck", 3, 0, T, 4.5}, {"triple pike", 3, 0, P, 5.1}, {"triple straight", 3, 0, S, 5.7}, {"full-in triple tuck", 3, 2, T, 6.3}, {"full-in triple pike", 3, 2, P, 6.9}};
    for (auto& f : fig) near(f.n, score::saltoDifficulty(f.s, f.h, f.sh), f.v);

    Timeline tl;
    for (int i = 0; i <= 100; ++i) { Sample s = standingSample(0); s.t = i * 0.1; s.com.x = i * 0.3; tl.s.push_back(s); }
    PassOutcome o;
    o.finished = o.stuck = true;
    o.elements.push_back(el(0, "Round-off", 0.2));
    for (int i = 0; i < 5; ++i) o.elements.push_back(el(2, "Whip", 0.7 + 0.5 * i));
    o.elements.push_back(el(3, "Double back tuck", 3.4, 1.9));
    o.elements.push_back(el(3, "Miller", 4.8, 1.9, 3.0, S));
    score::Card c = score::judge(o, tl, 20);
    near("D: 0.1 + 5 whips + 2.0 + 4.8 + bonus", c.D, 0.1 + 1.0 + 2.0 + 4.8 + 1.0);
    near("full pass counts from 20", c.maxE, 20);
    yes("no penalties", c.P == 0);
    near("total", c.total, c.D + c.E);
    yes("same pass, same marks", score::judge(o, tl, 20).total == c.total);
    PassOutcome r = o;
    r.elements[6] = r.elements[7]; r.elements[6].tTakeoff = 3.4;
    yes("a repeat does not count", score::judge(r, tl, 20).D < 0.1 + 1.0 + 4.8 + 1.0 + 1e-6);
    std::set<std::string> used{c.elements[7].key};
    near("shown in the first final", score::judge(o, tl, 20, 1, &used).D, 3.1);
    PassOutcome f = o;
    f.crashed = true; f.stuck = false;
    const score::Card fc = score::judge(f, tl, 20);
    near("fall: the salto is lost", fc.D, 3.1);
    near("fall: seven elements", fc.maxE, 18);
    near("fall: landing", fc.landingDeduction, 2.0);
    PassOutcome w = o;
    w.elements.pop_back(); w.elements.pop_back();
    yes("must end with a salto", score::judge(w, tl, 20).P >= 2.0);
    const score::Card wt = score::judge(w, tl, 20, 1, nullptr, true);
    yes("in training only told so", wt.P == 0 && !wt.advice.empty());
    yes("on the track, not the mat", std::fabs(score::judge(o, tl, 40).P - 0.4) < 1e-9);
    PassOutcome late = o;
    late.elements[7].came = 1; late.elements[7].kickOut = 0.15;
    yes("a late kick-out costs", score::judge(late, tl, 20).E < c.E - 0.1);
    yes("... but he stood the landing", score::judge(late, tl, 20).landing.value == 0);
    late.stuck = false; late.step = 0.3;
    const score::Card small = score::judge(late, tl, 20);
    late.step = 0.55;
    const score::Card big = score::judge(late, tl, 20);
    yes("a step costs by its length", small.landing.value == 0.2 && big.landing.value == 0.3 && small.E < c.E - 0.3 && big.E < small.E);
    late.hands = true;
    near("hands on the mat (19.2.2.2)", score::judge(late, tl, 20).landingDeduction, 1.0);
    // a beginner's form costs execution, never difficulty
    PassOutcome loose = o;
    for (auto& e : loose.elements) e.style = 0;
    const score::Card lc = score::judge(loose, tl, 20);
    yes("loose form costs", lc.E < c.E - 0.4 && lc.E > c.E - 3 && lc.D == c.D);

    // ---- the career
    career::State s;
    const auto novice = career::athlete(s);
    yes("a beginner starts at 0", novice.speed == 0 && novice.strength == 0 && novice.rotation == 0 && novice.technique == 0 && novice.style == 0);
    yes("nothing without XP", !career::train(s, 0) && s.steps[0] == 0);
    const career::Gain first = career::forPass(s, c, 1), again = career::forPass(s, c, 1), hard = career::forPass(s, c, 2), fall = career::forPass(s, fc, 1);
    yes("a new skill pays once", first.total > again.total && again.parts.size() == 1);
    const career::Gain easy = career::forPass(s, c, 0);
    near("Easy pays 0.7 of Medium", easy.total, std::lround(0.7 * again.total));
    near("Hard pays 1.4 of Medium", hard.total, std::lround(1.4 * again.total));
    {
        career::State a, b;
        yes("... of a new skill too", career::forPass(a, c, 0).total < first.total && career::forPass(b, c, 2).total > first.total);
        career::Gain g = career::forPlace(4, 1, true);
        const int gold = g.total;
        career::byLevel(g, 0);
        int sum = 0;
        for (const auto& p : g.parts) sum += p.second;
        yes("... and of a place, and the parts add up", g.total == std::lround(0.7 * gold) && sum == g.total);
    }
    yes("Hard pays more, a fall less", hard.total > again.total && fall.total < again.total && fall.total > 0);
    {
        PassOutcome h = o;
        h.stuck = false; h.hands = true;
        const score::Card hc = score::judge(h, tl, 20);
        career::State n;
        const career::Gain hands = career::forPass(n, hc, 1);
        const auto& name = c.elements.back().name;
        yes("hands on the mat: the skill pays nothing, and is not landed", hc.hands && !n.landed.count(name) && s.landed.count(name) &&
            hands.parts.front().second < again.total - 8 * c.elements.back().difficulty);
    }
    yes("an empty pass pays nothing", career::forPass(s, score::Card{}, 1).total == 0);
    yes("gold over silver, World over Club", career::forPlace(0, 1, true).total > career::forPlace(0, 2, true).total && career::forPlace(4, 1, true).total > career::forPlace(3, 1, true).total && career::forPlace(0, 7, false).total > 0);
    s.xp = 0;
    int all = 0;
    for (int i = 0; i < career::kSteps; ++i) all += career::price(i);
    s.xp = career::kQualities * all;
    for (int q = 0; q < career::kQualities; ++q) while (career::train(s, q)) {}
    const auto best = career::athlete(s), world = career::worldClass();
    yes("all steps cost all the XP", s.xp == 0 && career::stepsDone(s) == career::kQualities * career::kSteps);
    yes("fully trained = world class", best.speed == world.speed && best.strength == world.strength && best.rotation == world.rotation && best.technique == world.technique && best.style == world.style);

    // ---- the air track: five skills
    PassOutcome five;
    five.finished = five.stuck = true;
    five.skills = 5;
    five.elements = {o.elements[0], o.elements[1], o.elements[2], o.elements[3], el(3, "Double back tuck", 3.4, 1.9)};
    const score::Card a5 = score::judge(five, tl, 10);
    near("five count in full there", a5.maxE, 14);
    yes("nothing missing", a5.valid == 5 && a5.landing.value == 0);
    career::State b;
    career::Places pl{};
    yes("a beginner starts on it", b.airTrack && !b.trackOpen);
    yes("only the first competition is open", career::lockedBecause(b, pl, 0).empty() && !career::lockedBecause(b, pl, 1).empty() && !career::lockedBecause(b, pl, 2).empty());
    b.steps = career::kTrackNeeds;
    yes("qualities alone do not open the track", !career::opensTrack(b, pl) && career::missing(b, pl).size() == 1);
    pl = {1, 4, 0, 0, 0};
    yes("a medal opens the next, fourth place does not", career::lockedBecause(b, pl, 1).empty() && !career::opensTrack(b, pl));
    pl[1] = 3;
    b.steps[3] = 2;
    yes("the medal alone does not either", !career::opensTrack(b, pl) && !career::lockedBecause(b, pl, 2).empty());
    b.steps[3] = 3;
    yes("both do, once", career::opensTrack(b, pl) && !b.airTrack && b.trackOpen && !career::opensTrack(b, pl));
    yes("then the Club cup, and no further", career::lockedBecause(b, pl, 2).empty() && !career::lockedBecause(b, pl, 3).empty() && !career::lockedBecause(b, pl, 4).empty());
    pl[3] = 2;
    yes("an old medal does not skip the locked track", !career::lockedBecause(career::State{}, pl, 4).empty() && career::lockedBecause(b, pl, 4).empty());

    // ---- his own style goes as far as his levels
    {
        career::State c;
        Style fast;   // low and fast, everything tight
        fast.whipHeight = -1; fast.whipArch = -0.5f; fast.layoutArch = -1; fast.pike = 1; fast.tuck = 1; fast.knees = 1; fast.arms = 1;
        Style loose;
        loose.whipArch = -1; loose.pike = -1; loose.tuck = -1; loose.knees = -1; loose.arms = -1;
        const Style now = career::within(c, fast);
        yes("a beginner gets nothing of low and fast", now.whipHeight == 0 && now.layoutArch == 0 && now.pike == 0 && now.tuck == 0 && now.knees == 0 && now.arms == 0 && now.whipArch == -0.5f);
        yes("the loose ends are open to him", career::within(c, loose) == loose);
        c.steps[0] = 8;
        yes("speed alone does not make low whips", career::within(c, fast).whipHeight == 0 && career::reachNeeds(c, &Style::whipHeight, -1) == "Technique 2");
        c.steps[3] = 5;
        yes("half of the technique, half of the way", career::within(c, fast).whipHeight == -0.5f && career::reachNeeds(c, &Style::whipHeight, -1) == "Technique 6");
        yes("nobody is pushed further than he chose", career::within(c, Style{}).plain());
        c.steps = {8, 8, 8, 8, 8};
        bool all = career::within(c, fast) == fast;
        for (const auto& p : tumbler::presets()) all = all && career::within(c, p.style) == p.style;
        for (const auto& r : career::reaches()) all = all && career::reachNeeds(c, r.part, r.end).empty();
        yes("at 8 everywhere every style is open", all);
    }

    // ---- saved and read again
    const auto dir = std::filesystem::temp_directory_path() / "tumble_score_test";
    std::filesystem::remove_all(dir);
#ifdef _WIN32
    _putenv_s("TUMBLE_SAVE_DIR", dir.string().c_str());
#else
    setenv("TUMBLE_SAVE_DIR", dir.string().c_str(), 1);
#endif
    yes("nothing there, no career", save::load().careers.empty());
    save::Data d;
    save::newCareer(d, "  Mette Øst ");
    save::newCareer(d, "");
    {
        save::Career& k = d.careers[0];
        k.state.xp = 77; k.state.earned = 500; k.state.steps = {1, 2, 3, 4, 10}; k.state.airTrack = false; k.state.trackOpen = true; k.place = {1, 2, 3, 4, 5}; k.state.landed = {"Double back tuck", "Miller"};
        k.lessonsDone = 5; k.passes = 9;
        d.free.passes = 3; d.freeAir = true; d.current = 1;
        yes("stored", save::store(k) && save::store(d));
    }
    save::Data g = save::load();
    yes("two careers", g.careers.size() == 2 && g.careers[0].id == 1 && g.careers[1].id == 2 && g.current == 1);
    if (g.careers.size() == 2) {
        const save::Career &k = d.careers[0], &q = g.careers[0], &other = g.careers[1];
        yes("a career comes back", q.name == "Mette Øst" && q.state.xp == 77 && q.state.earned == 500 && q.state.steps == k.state.steps && !q.state.airTrack && q.state.trackOpen && q.place == k.place && q.state.landed == k.state.landed && q.lessonsDone == 5 && q.passes == 9);
        yes("the other one is untouched", other.name == "Career 2" && other.state.earned == 0 && other.passes == 0 && !other.state.trackOpen && other.state.landed.empty());
        yes("free play is apart", g.free.passes == 3 && g.freeAir);
    }
    yes("names", save::cleanName("a\nb\x01\xE2\x82\xAC c ") == "ab c" && save::cleanName("123456789012345678901234") == "12345678901234567890" && save::cleanName(" \xC3") == "");
    save::forget(g, 1);
    g = save::load();
    yes("one deleted, the other stays", g.careers.size() == 1 && g.careers[0].id == 2 && g.current == 2 && g.free.passes == 3);

    // ---- a folder from before there were several careers
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    auto put = [&](const char* name, const char* text) { std::ofstream(dir / name, std::ios::binary) << text; };
    put("progress.txt", "muted 1\nelite 0\nlevel 0\ncamera 2 1.5\nlessons 7\npasses 12\nstuck 4\nplaces 3 0 0\nair_places 1 2\nhighest 3.1 Miller\n"
                        "best 20.5 5 15.5 1700000000 4 2 whips, Miller\nbest_level 4 2\nxp 77 500\nair_track 0 1\nguest 1\nquality speed 4\nlanded Miller\nkeys twist F\n");
    put("tumbler.txt", "body 1\nhead 2\n");
    put("pass_4.replay", "replay");
    for (int turn = 0; turn < 2; ++turn) {   // the second time it is moved already
        g = save::load();
        const std::string at = save::directory(1);
        yes(turn ? "still one career" : "the old progress is a career", g.careers.size() == 1 && g.current == 1);
        if (g.careers.size() != 1) break;
        const save::Career& q = g.careers[0];
        yes("with all of it", q.state.xp == 77 && q.state.earned == 500 && q.state.steps[0] == 4 && q.state.trackOpen && !q.state.airTrack && q.place == career::Places{1, 2, 3, 0, 0} && q.passes == 12 && q.stuck == 4
                              && q.lessonsDone == 7 && q.highest.skill == "Miller" && q.best.size() == 1 && q.best[0].level == 2 && q.state.landed.count("Miller"));
        yes("replay and tumbler too", std::filesystem::exists(at + "/pass_4.replay") && !std::filesystem::exists(dir / "pass_4.replay") && tumbler::load(at).look.body == 1 && tumbler::load(save::directory()).look.body == 1);
        yes("settings stay", g.muted && g.level == 0 && g.camera == 2 && g.keys.size() == 1 && g.free.lessonsDone == 7 && g.free.passes == 0 && g.free.best.empty());
    }
    yes("the old file is kept", std::filesystem::exists(dir / "progress_before_careers.txt"));
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    put("progress.txt", "muted 1\npasses 0\nxp 0 0\n");
    g = save::load();
    yes("only settings: no career", g.careers.empty() && g.muted);
    std::filesystem::remove_all(dir);
    std::printf("clean pass: D %.1f E %.1f\n%s\n", c.D, c.E, fails ? "FAILED" : "score: all ok");
    return fails != 0;
}
