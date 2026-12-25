#include "lessons.hpp"
#include <cmath>

using tumble::SkillId;

const std::vector<Lesson>& lessons() {
    static const std::vector<Lesson> all = {
        {"The run and the round-off", "Get into the whips.",
         {"Press Space to start the run.", "Press Space again when he is up to speed: he goes into the round-off.", "Whips follow by themselves, and each one makes him faster."},
         {"Space"}, 0, "", 0, 0, false, false, false, 0, true},
        {"The first salto", "Land a straight single salto.",
         {"Let him do two whips.", "Press Space as his feet come down: he takes off into a salto. On the beat he goes highest.", "Hold nothing. He stretches out and lands."},
         {"Space"}, 3, "", 1, 0, false, false, false, 1, true},
        {"Double back", "Land a double back tuck.",
         {"Take off with Space after three whips.", "Hold Left as he leaves the track: he tucks and spins faster.", "Let go as the KICK OUT bar closes on the middle line. That opens him for the landing."},
         {"Space", "Left"}, 4, "Left", 2, 0, false, false, false, 2, true},
        {"Double straight", "Land a double layout.",
         {"It turns slowest, so it needs height: wait for three whips.", "Take off with Space and hold Up: straight and tight.", "Let go on KICK OUT."},
         {"Space", "Up"}, 4, "Up", 2, 0, false, false, false, 3, true},
        {"The full twist", "Land a single salto with one whole twist.",
         {"Take off with Space after three whips.", "Tap Shift: he wraps his arms in and twists.", "Let go, and he finishes the turn he is in."},
         {"Space", "Shift"}, 4, "", 1, 1, false, false, false, 4, true},
        {"Keep twisting", "Land a triple full: one salto, three twists.",
         {"It needs height, so wait for four whips.", "Take off with Space and hold Shift. He twists as long as you hold it.", "Let go in the third twist. He finishes that one."},
         {"Space", "Shift"}, 5, "", 1, 3, false, false, false, 8},
        {"The full-in", "Land a tucked double with a twist in the first salto.",
         {"Take off with Space after four whips and hold Left and Shift together.", "Let go of Shift at once and keep Left: one twist, then he goes on tucked.", "Let go of Left as the KICK OUT bar closes."},
         {"Space", "Left", "Shift"}, 5, "Left", 2, 1, false, false, false, 10},
        {"Twist in a double", "Land a full-full: two saltos, two twists.",
         {"Take off with Space after four whips.", "Hold Up and Shift together: one twist in each salto.", "Let go of both early in the second salto."},
         {"Space", "Up", "Shift"}, 5, "Up", 2, 2, false, false, false, 5},
        {"The Miller", "Land a double with three twists.",
         {"Wait for five whips, take off with Space and hold Up and Shift.", "Let go of Up half-way and keep Shift: now he twists faster.", "Let go of Shift in the third twist."},
         {"Space", "Up", "Shift"}, 6, "Up", 2, 3, false, false, true, 9},
        {"Out of a double, into the next", "Go on after a clean double and land another salto.",
         {"Do a double back after two whips.", "Let go in time and he keeps his speed. The whips go on.", "Take off again with Space before the mat."},
         {"Space", "Left"}, 3, "Left", 2, 0, true, false, false, 6},
        {"A whole pass", "Eight skills, with a double onto the mat.",
         {"Round-off, six whips, and the double comes eighth.", "Eight skills count in full. The last one has to be a salto and land on the mat.", "No help this time."},
         {"Space", "Left"}, 7, "Left", 2, 0, false, true, false, 7},
    };
    return all;
}

namespace {
// Somersaults done when Up comes up in the Miller: about 0.5 s after the
// takeoff, in the middle of the time that works (0.45 to 0.7 s).
constexpr double kLetGoUp = 0.62;
bool isLink(SkillId id) { return id == SkillId::RoundOff || id == SkillId::BackHandspring || id == SkillId::Whip || id == SkillId::Landing; }
}

Cue lessonCue(const Lesson& l, const LiveRun& run, const Sample& shown, const KeysHeld& held, double lead) {
    if (run.time() < 0) {
        if (run.roundOffAsked()) return {"Round-off is coming", {}, false, false};
        if (run.time() < -2.0) return {"He runs up", {}, false, false};
        return {"Press Space for the round-off", {"Space"}, true, false};
    }
    if (run.passOver()) return {};
    if (l.at == 0) return {"Whips: he gets faster with each one", {}, false, false};
    const auto& el = run.elements();
    const int cur = run.currentElement();
    const bool airborne = !run.inContactNow();
    const std::string hold = l.hold;
    int at = l.at;
    // the second salto comes from wherever the mat is close
    if (l.second && cur > l.at) {
        const double left = run.trackEnd() - shown.com.x;
        bool flying = cur < int(el.size()) && !isLink(el[cur]);
        if (flying) at = cur;
        else if (left > 6.5) return {"Whips again: get the speed back", {}, false, false};
        else at = cur + 1;
    }
    if (cur < at - 1) {
        const int n = at - 1 - cur;
        return {n == 1 ? "One more whip" : std::to_string(n) + " more whips", {}, false, false};
    }
    if (cur == at - 1) {
        const bool picked = at < int(el.size()) && !isLink(el[at]);
        if (!picked) {
            // on the beat = 0.10 s before his feet are down to 0.02 s after: the reaction, and the middle of that
            if (airborne && run.timeToTouchdown() < lead + 0.04) return {"Space!", {"Space"}, true, false};
            return {"Ready: Space as his feet come down", {"Space"}, false, false};
        }
        if (l.twists > 0 && hold.empty()) return {l.twists == 1 ? "Tap Shift" : "Hold Shift", {"Shift"}, true, false};
        if (l.twists > 0) return {"Hold " + hold + " and Shift", {hold, "Shift"}, true, false};
        if (!hold.empty()) return {"Hold " + hold, {hold}, true, false};
        return {"Hands off", {}, false, false};
    }
    if (cur == at) {
        const bool holds = hold == "Left" ? held.left : hold == "Up" ? held.up : false;
        const LiveRun::AirView air = run.air();
        // somersaults he lands if he lets go now (0: he would fall)
        const int lands = shown.airSom < 0 || shown.airLands < 0 ? 0 : int(std::lround(tumble::skillSomersaults(SkillId(shown.airLands))));
        // he has opened and there is no time to close again: nothing more to hold
        if (air.valid && air.out) return {"Stretched for the landing", {}, false, false};
        if (l.twists == 1 && !hold.empty() && (held.shift || (air.twistTo < 0.75 && air.som < 1))) {
            // the twist first, the shape goes on
            if (air.valid && holds && air.twistTo > 0.75) return {"Let go of Shift, keep " + hold, {"Shift"}, true, true};
            if (holds && held.shift) return {"Keep holding both", {hold, "Shift"}, false, false};
            return {"Hold " + hold + " and Shift", {hold, "Shift"}, true, false};
        }
        if (l.twists > 1 && !(l.letGoEarly || hold.empty())) {
            // shape and twist together, both let go on the kick-out
            const std::vector<std::string> both = {hold, "Shift"};
            const bool there = air.valid && lands >= l.somersaults && air.twistTo > l.twists - 0.25;
            if (there && !holds && !held.shift) return {"Stretched for the landing", {}, false, false};
            if (there && shown.airToBest < lead) return {"Let go!", both, true, true};
            if (holds && held.shift) return {"Keep holding both", both, false, false};
            return {"Hold " + hold + " and Shift", both, true, false};
        }
        if (l.twists > 1 || (l.twists > 0 && hold.empty())) {
            if (l.letGoEarly && shown.airSom < kLetGoUp) {
                if (holds && held.shift) return {"Keep holding both", {hold, "Shift"}, false, false};
                return {"Hold " + hold + " and Shift", {hold, "Shift"}, true, false};
            }
            if (l.letGoEarly && holds) return {"Let go of " + hold + ", keep Shift", {hold}, true, true};
            // the twists he ends up with if Shift comes up now
            const bool there = air.valid && air.twistTo > l.twists - 0.25;
            if (!held.shift) return there ? Cue{"Stretched for the landing", {}, false, false} : Cue{"Hold Shift", {"Shift"}, true, false};
            return there ? Cue{"Let go of Shift", {"Shift"}, true, true} : Cue{"Keep holding Shift", {"Shift"}, false, false};
        }
        if (hold.empty()) return {"He stretches out and lands", {}, false, false};
        const bool enough = lands >= l.somersaults || shown.airSom > l.somersaults - 0.4;
        if (!holds) return enough ? Cue{"Stretched for the landing", {}, false, false} : Cue{"Hold " + hold, {hold}, true, false};
        if (enough && shown.airToBest < lead) return {"Let go!", {hold}, true, true};
        return {"Keep holding " + hold, {hold}, false, false};
    }
    if (cur > at && (cur >= int(el.size()) || el[cur] == SkillId::Landing)) return {};   // that was the last one
    if (cur > at) return {"He goes on by himself", {}, false, false};
    return {};
}

bool lessonPassed(const Lesson& l, const PassOutcome& o, bool onMat, std::string& why) {
    const int n = int(o.elements.size());
    auto landed = [&](int i) { return i < n - 1 || !o.crashed; };
    if (l.at == 0) {
        const bool ok = n >= 3 && landed(2);
        why = ok ? "Each whip adds speed. Speed is what the big saltos are made of." : "Press Space once more during the run.";
        return ok;
    }
    int first = -1, count = 0;
    bool wrongCount = false, wrongTwist = false;
    const ElementResult* near = nullptr;
    for (int i = 0; i < n; ++i) {
        const ElementResult& e = o.elements[i];
        if (e.kind != 3) continue;
        near = &e;
        if (!landed(i)) continue;
        const int som = int(std::lround(e.somersault)), half = int(std::lround(std::fabs(e.twist) * 2));
        const bool right = som == l.somersaults || (l.second && first >= 0);
        const bool twisted = l.twists == 0 || (half >= 2 * l.twists && half % 2 == 0);
        if (!right) { wrongCount = true; continue; }
        if (!twisted) { wrongTwist = true; continue; }
        if (first < 0) first = i;
        ++count;
    }
    if (!near) { why = "No salto yet. Press Space just before his feet come down."; return false; }
    if (first < 0) {
        const std::string key = l.hold;
        if (near->timing == "Early" || near->timing == "Late")
            why = std::string("Space came too ") + (near->timing == "Early" ? "early, so he turned slowly. Press it just before his feet are down." : "late, so he went long and low. Press it just before his feet are down.");
        else if (o.crashed && std::fabs(near->kickOut) > 0.02) why = near->kickOut > 0 ? "You let go too late. Let go as the KICK OUT bar closes, not after." : "You let go too early. Hold on until the KICK OUT bar closes.";
        else if (o.crashed) why = "He fell. Try again, and follow the cue at the top.";
        else if (wrongTwist && !wrongCount) {
            const int turns = int(std::lround(std::fabs(near->twist)));
            if (l.twists == 1) why = "He did not twist a whole turn. Press Shift " + std::string(*l.hold ? "together with " + std::string(l.hold) + "." : "right after the takeoff.");
            else why = "That was " + std::to_string(turns) + (turns == 1 ? " twist" : " twists") + ", it takes " + std::to_string(l.twists) + (l.letGoEarly ? ". Let go of Up half-way and hold Shift longer." : ". Hold Shift longer.");
        }
        else if (wrongCount && l.somersaults > 1) why = "That was " + std::string(near->somersault < 1.5 ? "a single. Press " + key + " right after the takeoff and hold it longer." : "one salto too many. Let go of " + key + " earlier.");
        else why = "Not quite. Follow the cue at the top.";
        return false;
    }
    const ElementResult& e = o.elements[first];
    if (l.second) {
        if (e.came != 0) { why = e.came < 0 ? "The double came down short and cost him his speed. Let go a little later." : "The double was over-rotated and cost him his speed. Let go a little earlier."; return false; }
        if (count < 2) { why = o.crashed ? "The second salto fell." : "The double was clean. Now add a salto before the mat."; return false; }
        why = "Clean out of the double, and another salto at the end.";
        return true;
    }
    if (l.whole) {
        if (o.crashed) { why = "He fell on the last one."; return false; }
        if (n != 8) { why = "That was " + std::to_string(n) + " skills. The double should be number eight."; return false; }
        if (!onMat) { why = "The double landed on the track. It has to reach the mat."; return false; }
        why = "Eight skills and a double onto the mat. You are ready for a competition.";
        return true;
    }
    if (l.letGoEarly && e.came == 0) { why = "A Miller. Let go of Up a little sooner in the last salto onto the mat and it is four twists: a Killer."; return true; }
    why = e.came < 0 ? "Landed, a little short. Let go later and he keeps his speed." : e.came > 0 ? "Landed, but over-rotated. Let go earlier and he keeps his speed." : "Clean landing.";
    return true;
}
