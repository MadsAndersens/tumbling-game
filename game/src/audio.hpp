#pragma once
// Minimal sound: short synthesized cues and recorded track impacts
// (game/sounds, cut by tools/cut_hits.py and cut_air_hits.py; synthesized where a kind has none) mixed on a miniaudio device.
// Without an audio device (headless) every call is a no-op.
#include <string>
#include <vector>

namespace audio {
enum class Cue { TwistTick, TwistRelease };
// Recorded hits: a running step, hands, whip or round-off feet, feet back on the
// track after a big salto, the landing mat; then hands, feet and a big landing on the air track.
enum class Impact { Step, Hand, Feet, Big, Mat, AirHand, AirFeet, AirBig };
struct Hit {
    Impact kind = Impact::Feet;
    float gain = 1;
    float rate = 1;       // playback speed (pitch)
    int variant = 0;      // which recording of this kind (wraps around)
};
bool init();
void shutdown();
void play(Cue c);
void play(const Hit& h);
void setMuted(bool on);
// Offline: the same sounds at given times, written as a mono 16-bit WAV
// (for captures: mux with the frames).
struct Timed { double t; Cue c; };
struct TimedHit { double t; Hit h; };
bool writeWav(const std::string& path, const std::vector<Timed>& cues, const std::vector<TimedHit>& hits, double duration);
}
