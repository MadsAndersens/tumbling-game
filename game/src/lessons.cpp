#include "lessons.hpp"
#include <cmath>

using tumble::SkillId;

const std::vector<Lesson>& lessons() {
    static const std::vector<Lesson> all = {
        {"The run and the round-off", "Get into the whips.",
         {"Press Space to start the run.", "Press Space again when he is up to speed: he goes into the round-off.", "Whips follow by themselves, and each one makes him faster."},
         {"Space"}, 0, "", 0, 0, false, false},
        {"The first salto", "Land a straight single salto.",
         {"Let him do two whips.", "Press Space as his feet come down: the next takeoff is a salto.", "Hold nothing. He stretches out and lands."},
         {"Space"}, 3, "", 1, 0, false, false},
        {"Double back", "Land a double back tuck.",
         {"Take off with Space after three whips.", "Hold Left as he leaves the track: he tucks and spins faster.", "Let go as the KICK OUT bar closes on the middle line. That opens him for the landing."},
         {"Space", "Left"}, 4, "Left", 2, 0, false, false},
        {"Double straight", "Land a double layout.",
         {"It needs more speed, so wait for four whips.", "Take off with Space and hold Up: straight and tight.", "Let go on KICK OUT."},
         {"Space", "Up"}, 5, "Up", 2, 0, false, false},
        {"The full twist", "Land a single salto with a whole twist.",
         {"Take off with Space after three whips.", "Hold Shift: he wraps his arms in and twists.", "Let go after half a turn. He finishes the turn he is in. A half twist ends the pass."},
         {"Space", "Shift"}, 4, "", 1, 1, false, false},
        {"Twist in a double", "Land a double with at least one whole twist.",
         {"Take off with Space after four whips and hold Up.", "Add Shift while you hold Up: the twist comes on top of the double.", "Let go of Shift first, then Up as the KICK OUT bar closes."},
         {"Space", "Up", "Shift"}, 5, "Up", 2, 1, false, false},
        {"Out of a double, into the next", "Go on after a clean double and land another salto.",
         {"Do a double back after two whips.", "Let go in time and he keeps his speed. The whips go on.", "Take off again with Space before the mat."},
         {"Space", "Left"}, 3, "Left", 2, 0, true, false},
        {"A whole pass", "Eight skills, with a double onto the mat.",
         {"Round-off, six whips, and the double comes eighth.", "Eight skills count in full. The last one has to be a salto and land on the mat.", "No help this time."},
         {"Space", "Left"}, 7, "Left", 2, 0, false, true},
    };
    return all;
}

namespace {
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
            if (airborne && run.timeToTouchdown() < 0.32) return {"Space!", {"Space"}, true, false};
            return {"Ready: Space as his feet come down", {"Space"}, false, false};
        }
        if (l.twists > 0 && hold.empty()) return {"Hold Shift", {"Shift"}, true, false};
        if (!hold.empty()) return {"Hold " + hold, {hold}, true, false};
        return {"Hands off", {}, false, false};
    }
    if (cur == at) {
        const bool holds = hold == "Left" ? held.left : hold == "Up" ? held.up : false;
        const double turned = std::max(0.f, shown.twist);
        // somersaults he lands if he lets go now (0: he would fall)
        const int lands = shown.airSom < 0 || shown.airLands < 0 ? 0 : int(std::lround(tumble::skillSomersaults(SkillId(shown.airLands))));
        if (l.twists > 0 && turned < l.twists - 0.45) {
            std::vector<std::string> k;
            if (!hold.empty()) k.push_back(hold);
            k.push_back("Shift");
            return {held.shift ? "Keep holding" : "Hold Shift", k, !held.shift, false};
        }
        if (l.twists > 0 && held.shift) return {"Let go of Shift", {"Shift"}, true, true};
        if (hold.empty()) return {"He stretches out and lands", {}, false, false};
        // he has opened (let go, or held too long): nothing more to hold. A key
        // pressed now would tuck him again.
        if (airborne && shown.airSom < 0 && run.timeToTouchdown() < 0.6) return {"Stretched for the landing", {}, false, false};
        const bool enough = lands >= l.somersaults || shown.airSom > l.somersaults - 0.4;
        if (!holds) return enough ? Cue{"Stretched for the landing", {}, false, false} : Cue{"Hold " + hold, {hold}, true, false};
        if (enough && shown.airToBest < lead) return {"Let go!", {hold}, true, true};
        return {"Keep holding " + hold, {hold}, false, false};
    }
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
        if (o.crashed && std::fabs(near->kickOut) > 0.02) why = near->kickOut > 0 ? "You let go too late. Let go as the KICK OUT bar closes, not after." : "You let go too early. Hold on until the KICK OUT bar closes.";
        else if (o.crashed) why = "He fell. Try again, and follow the cue at the top.";
        else if (wrongTwist && !wrongCount) why = "The twist was not a whole turn. Hold Shift a little longer.";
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
    why = e.came < 0 ? "Landed, a little short. Let go later and he keeps his speed." : e.came > 0 ? "Landed, but over-rotated. Let go earlier and he keeps his speed." : "Clean landing.";
    return true;
}
