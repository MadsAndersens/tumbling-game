#include "audio.hpp"

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>

namespace audio {
namespace {
constexpr int kRate = 48000;

// A tick: a short wooden click (two decaying partials). The release cue is
// lower and a little longer, so the ear can tell "turning" from "opening".
std::vector<float> synth(Cue c) {
    const bool rel = c == Cue::TwistRelease;
    const double f0 = rel ? 660.0 : 1760.0, dur = rel ? 0.09 : 0.035, tau = rel ? 0.025 : 0.008;
    const int n = int(dur * kRate);
    std::vector<float> v(n);
    for (int i = 0; i < n; ++i) {
        const double t = double(i) / kRate, e = std::exp(-t / tau);
        const double atk = std::min(1.0, t / 0.0015);
        v[i] = float(0.45 * atk * e * (std::sin(2 * M_PI * f0 * t) + 0.35 * std::sin(2 * M_PI * f0 * 2.76 * t)));
    }
    return v;
}
const std::vector<float>& buffer(Cue c) {
    static const std::vector<float> tick = synth(Cue::TwistTick), rel = synth(Cue::TwistRelease);
    return c == Cue::TwistTick ? tick : rel;
}

struct Voice { const std::vector<float>* buf = nullptr; size_t pos = 0; };
ma_device gDev;
bool gOk = false;
std::mutex gMx;
Voice gVoices[8];

void callback(ma_device*, void* out, const void*, ma_uint32 frames) {
    float* o = static_cast<float*>(out);
    for (ma_uint32 i = 0; i < frames; ++i) o[i] = 0;
    std::lock_guard<std::mutex> lk(gMx);
    for (auto& v : gVoices) {
        if (!v.buf) continue;
        for (ma_uint32 i = 0; i < frames && v.pos < v.buf->size(); ++i) o[i] += (*v.buf)[v.pos++];
        if (v.pos >= v.buf->size()) v.buf = nullptr;
    }
}
}  // namespace

bool init() {
    if (std::getenv("TUMBLE_NO_AUDIO")) return false;
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = 1;
    cfg.sampleRate = kRate;
    cfg.dataCallback = callback;
    if (ma_device_init(nullptr, &cfg, &gDev) != MA_SUCCESS) return false;
    if (ma_device_start(&gDev) != MA_SUCCESS) { ma_device_uninit(&gDev); return false; }
    gOk = true;
    return true;
}

void shutdown() {
    if (gOk) ma_device_uninit(&gDev);
    gOk = false;
}

void play(Cue c) {
    if (!gOk) return;
    std::lock_guard<std::mutex> lk(gMx);
    for (auto& v : gVoices)
        if (!v.buf) { v.buf = &buffer(c); v.pos = 0; return; }
    gVoices[0] = {&buffer(c), 0};
}

bool writeWav(const std::string& path, const std::vector<Timed>& cues, double duration) {
    const size_t n = size_t(std::max(0.0, duration) * kRate);
    std::vector<float> mix(n, 0.f);
    for (auto& q : cues) {
        const auto& b = buffer(q.c);
        const long s0 = long(q.t * kRate);
        for (size_t i = 0; i < b.size(); ++i)
            if (s0 + long(i) >= 0 && size_t(s0 + long(i)) < n) mix[s0 + i] += b[i];
    }
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    auto u32 = [&](uint32_t x) { std::fwrite(&x, 4, 1, f); };
    auto u16 = [&](uint16_t x) { std::fwrite(&x, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(uint32_t(36 + n * 2)); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(kRate); u32(kRate * 2); u16(2); u16(16);
    std::fwrite("data", 1, 4, f); u32(uint32_t(n * 2));
    for (float x : mix) { const int16_t v = int16_t(std::lround(std::max(-1.f, std::min(1.f, x)) * 32767)); std::fwrite(&v, 2, 1, f); }
    std::fclose(f);
    return true;
}
}  // namespace audio
