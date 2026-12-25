#pragma once
// Which contact makes a sound: watches the samples on screen and reports each
// foot, hand or body touchdown with the recorded hit that fits and its level.
#include "audio.hpp"
#include "game.hpp"

class ImpactDetector {
public:
    // s: the next sample shown; trackEnd: x where the landing mat starts.
    // A jump in time (new pass, replay) starts over without a sound.
    std::vector<audio::Hit> step(const Sample& s, double trackEnd, bool airTrack = false);

private:
    enum Limb { FootLeft, FootRight, HandLeft, HandRight, Trunk, kLimbs };
    bool started_ = false;
    double t_ = 0, fall_ = 0;            // time and downward speed of the sample before
    std::array<bool, kLimbs> down_{};
    std::array<double, kLimbs> lastDown_{}, lastHit_{};
    int count_ = 0;
};
