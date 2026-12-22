#pragma once
// Minimal sound: short synthesized cues mixed on a miniaudio device.
// Without an audio device (headless) every call is a no-op.
#include <string>
#include <vector>

namespace audio {
enum class Cue { TwistTick, TwistRelease };
bool init();
void shutdown();
void play(Cue c);
// Offline: the same cues at given times, written as a mono 16-bit WAV
// (for captures: mux with the frames).
struct Timed { double t; Cue c; };
bool writeWav(const std::string& path, const std::vector<Timed>& cues, double duration);
}
