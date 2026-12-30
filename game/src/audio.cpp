#include "audio.hpp"
#include "platform.hpp"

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
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <random>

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

// Mono 16-bit WAV at kRate, as tools/cut_hits.py writes them. Empty if missing.
std::vector<float> readWav(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<float> v;
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4)) return v;
    for (size_t p = 12; p + 8 <= d.size();) {
        uint32_t n;
        std::memcpy(&n, &d[p + 4], 4);
        if (!std::memcmp(&d[p], "data", 4)) {
            for (size_t i = p + 8; i + 2 <= std::min(d.size(), p + 8 + size_t(n)); i += 2) {
                int16_t x;
                std::memcpy(&x, &d[i], 2);
                v.push_back(float(x) / 32768.f);
            }
            break;
        }
        p += 8 + size_t(n) + (n & 1);
    }
    return v;
}

constexpr int kImpacts = 8;
using Bank = std::vector<std::vector<float>>;

// Stands in for a kind of hit without recordings: a falling low tone (the track
// giving way), its overtone, and a short burst of low-passed noise (skin or feet
// on the carpet). Levels and tone follow the measured recordings: most of the
// sound at 80-320 Hz on the track, a deeper and rougher thud on the mat.
std::vector<float> thud(Impact k, int variant) {
    struct Form { double hz, drop, ring, noise, noiseTau, cut, peak, len; };
    static const Form forms[kImpacts] = {
        {125, 0.25, 0.022, 0.50, 0.010, 900, 0.53, 0.16},    // step
        {118, 0.20, 0.026, 0.35, 0.008, 700, 0.60, 0.16},    // hand
        {112, 0.45, 0.050, 0.45, 0.016, 800, 0.66, 0.42},    // feet
        {102, 0.55, 0.075, 0.45, 0.022, 900, 0.76, 0.60},    // big
        {58, 0.60, 0.050, 0.95, 0.045, 1600, 0.80, 0.45},    // mat
        {110, 0.35, 0.022, 0.80, 0.007, 2200, 0.75, 0.20},   // hand on the air track: tighter, more slap
        {88, 0.45, 0.035, 0.80, 0.010, 2200, 0.80, 0.32},    // feet there
        {72, 0.50, 0.050, 0.80, 0.014, 2200, 0.85, 0.45},    // big there
    };
    const Form& f = forms[int(k)];
    std::mt19937 rng(unsigned(int(k) * 16 + variant));
    auto vary = [&](double by) { return 1 + by * (double(rng()) / 4294967295.0 * 2 - 1); };   // the same on every system
    const double hz = f.hz * vary(0.07), ring = f.ring * vary(0.12), noise = f.noise * vary(0.2), over = 2.1 * vary(0.05);
    const double a = 1 - std::exp(-2 * M_PI * f.cut / kRate);
    std::vector<float> v(size_t(f.len * kRate));
    double phase = 0, lp1 = 0, lp2 = 0, top = 1e-9;
    for (size_t i = 0; i < v.size(); ++i) {
        const double t = double(i) / kRate;
        phase += 2 * M_PI * hz * (1 + f.drop * std::exp(-t / 0.018)) / kRate;
        lp1 += a * (double(rng()) / 2147483647.5 - 1 - lp1);
        lp2 += a * (lp1 - lp2);
        const double tone = std::sin(phase) * std::exp(-t / ring) + 0.8 * std::sin(over * phase) * std::exp(-t / (0.75 * ring));
        const double x = std::min(1.0, t / 0.002) * std::min(1.0, (f.len - t) / 0.02) * (tone + 4 * noise * lp2 * std::exp(-t / f.noiseTau));
        v[i] = float(x);
        top = std::max(top, std::fabs(x));
    }
    for (float& x : v) x *= float(f.peak / top);
    return v;
}
const Bank& bank(Impact k) {
    static const std::vector<Bank> all = [] {
        static const char* names[kImpacts] = {"step", "hand", "feet", "big", "mat", "airhand", "airfeet", "airbig"};
        std::vector<Bank> b(kImpacts);
        for (int i = 0; i < kImpacts; ++i)
            for (int n = 1;; ++n) {
                auto v = readWav(platform::gameFile(std::string("sounds/") + names[i] + "_" + std::to_string(n) + ".wav"));
                if (v.empty()) break;
                b[i].push_back(std::move(v));
            }
        for (int i = 0; i < kImpacts; ++i)
            if (b[i].empty()) for (int n = 0; n < 4; ++n) b[i].push_back(thud(Impact(i), n));
        return b;
    }();
    return all[int(k)];
}

struct Voice { const std::vector<float>* buf = nullptr; double pos = 0; float gain = 1, rate = 1; };
// Adds up to n samples of the voice to out; false once it has ended.
bool mixVoice(Voice& v, float* out, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        const size_t k = size_t(v.pos);
        if (k + 1 >= v.buf->size()) return false;
        const float u = float(v.pos - double(k));
        out[i] += v.gain * ((*v.buf)[k] * (1 - u) + (*v.buf)[k + 1] * u);
        v.pos += v.rate;
    }
    return true;
}
// Straight through up to 0.7, then rounded off, so overlapping hits don't crackle.
float limit(float x) {
    const float a = std::fabs(x);
    return a <= 0.7f ? x : std::copysign(0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f), x);
}
Voice voiceOf(const Hit& h) {
    const Bank& b = bank(h.kind);
    if (b.empty()) return {};
    return {&b[size_t(std::max(0, h.variant)) % b.size()], 0, h.gain, h.rate};
}

ma_device gDev;
bool gOk = false;
std::atomic<bool> gMuted{false};
std::mutex gMx;
Voice gVoices[16];

void callback(ma_device*, void* out, const void*, ma_uint32 frames) {
    float* o = static_cast<float*>(out);
    for (ma_uint32 i = 0; i < frames; ++i) o[i] = 0;
    std::lock_guard<std::mutex> lk(gMx);
    for (auto& v : gVoices)
        if (v.buf && !mixVoice(v, o, frames)) v.buf = nullptr;
    for (ma_uint32 i = 0; i < frames; ++i) o[i] = gMuted ? 0.f : limit(o[i]);
}

void start(const Voice& n) {
    if (!gOk || !n.buf) return;
    std::lock_guard<std::mutex> lk(gMx);
    Voice* slot = &gVoices[0];
    for (auto& v : gVoices) {
        if (!v.buf) { slot = &v; break; }
        if (v.pos > slot->pos) slot = &v;   // all busy: the one that has played longest
    }
    *slot = n;
}
}  // namespace

bool init() {
    if (std::getenv("TUMBLE_NO_AUDIO")) return false;
    bank(Impact::Step);   // read the recordings now, not at the first hit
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

void play(Cue c) { start({&buffer(c)}); }
void play(const Hit& h) { start(voiceOf(h)); }
void setMuted(bool on) { gMuted = on; }

bool writeWav(const std::string& path, const std::vector<Timed>& cues, const std::vector<TimedHit>& hits, double duration) {
    const size_t n = size_t(std::max(0.0, duration) * kRate);
    std::vector<float> mix(n, 0.f);
    auto add = [&](double t, Voice v) {
        const size_t s0 = size_t(std::max(0.0, t) * kRate);
        if (v.buf && s0 < n) mixVoice(v, mix.data() + s0, n - s0);
    };
    for (auto& q : cues) add(q.t, {&buffer(q.c)});
    for (auto& q : hits) add(q.t, voiceOf(q.h));
    for (float& x : mix) x = limit(x);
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
