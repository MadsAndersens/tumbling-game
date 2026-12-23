#include "crowd.hpp"
#include "hall.hpp"
#include "shaders.hpp"
#include <stb_image.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
#include <thread>

using namespace gfx;

namespace {
constexpr int kBones = 32, kRowTexels = kBones * 3, kBonesTexW = kRowTexels * 8;
constexpr float kPi = 3.14159265f;
enum { bPelvis = 0, bHead = 5, bHandL = 9, bHandR = 13, bFootL = 16, bToeL = 17, bFootR = 20, bToeR = 21 };

struct Rng {
    unsigned s;
    explicit Rng(unsigned seed) : s(seed) {}
    unsigned u() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float operator()() { return float(u() >> 8) / 16777216.f; }
    float in(float a, float b) { return a + (b - a) * (*this)(); }
    int pick(int n) { return int(u() % unsigned(n)); }
};
struct Q { float x, y, z, w; };
struct Mat34 { float m[12]; };      // rows
Mat34 mul(const Mat34& a, const Mat34& b) {
    Mat34 r;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) {
        float s = j == 3 ? a.m[i * 4 + 3] : 0.f;
        for (int k = 0; k < 3; ++k) s += a.m[i * 4 + k] * b.m[k * 4 + j];
        r.m[i * 4 + j] = s;
    }
    return r;
}
Mat34 rigid(const Q& q, float tx, float ty, float tz) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    return {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), tx,
             2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), ty,
             2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), tz}};
}
}  // namespace

#pragma pack(push, 1)
struct PeopleVertex { int16_t p[4]; int8_t n[4]; uint16_t uv[2]; uint8_t j[4], w[4]; };
#pragma pack(pop)

struct PeopleData {
    struct Avatar {
        std::string name;
        bool sharp = false;
        unsigned nv = 0, ni[2] = {0, 0};
        float grey[2], off[kBones][3], rest[kBones][4];
        Mat34 inv[kBones];
        std::vector<PeopleVertex> v;
        std::vector<uint16_t> f[2];
        const unsigned char *jpg = nullptr, *alpha = nullptr, *mask = nullptr;
        unsigned nJpg = 0, nAlpha = 0, nMask = 0;
        std::vector<unsigned char> rgba, m;      // decoded
        int w = 0, h = 0, mw = 0, mh = 0;
        bool female() const { return name.find("female") != std::string::npos; }
    };
    struct Clip { std::string name; int frames = 0; float fps = 15; std::vector<float> t; std::vector<int16_t> q; };
    std::vector<char> file;
    int parent[kBones];
    std::vector<Avatar> avatars;
    std::vector<Clip> clips;

    bool load(const std::string& path, std::string* err) {
        std::ifstream in(path, std::ios::binary);
        if (!in) { if (err) *err = "cannot read " + path; return false; }
        file.assign(std::istreambuf_iterator<char>(in), {});
        size_t o = 0;
        auto take = [&](size_t n) -> const char* {
            if (n > file.size() - o) throw std::runtime_error("people.bin is cut short");
            const char* p = file.data() + o; o += n; return p;
        };
        // copied out: the numbers in the file don't start on the addresses their types need
        auto copy = [&](auto& to, size_t n) {
            const size_t bytes = n * sizeof to[0];
            const char* p = take(bytes);
            to.resize(n);
            if (bytes) std::memcpy(to.data(), p, bytes);
        };
        auto u32 = [&]() { uint32_t v; std::memcpy(&v, take(4), 4); return v; };
        try {
            if (std::memcmp(take(4), "PPL1", 4) || u32() != kBones) throw std::runtime_error("people.bin has another format");
            avatars.resize(u32()); clips.resize(u32());
            std::memcpy(parent, take(sizeof parent), sizeof parent);
            for (auto& a : avatars) {
                a.name = std::string(take(32));
                a.sharp = u32() != 0; a.nv = u32(); a.ni[0] = u32(); a.ni[1] = u32(); a.nJpg = u32(); a.nAlpha = u32(); a.nMask = u32();
                std::memcpy(a.grey, take(8), 8);
                std::memcpy(a.off, take(sizeof a.off), sizeof a.off);
                std::memcpy(a.rest, take(sizeof a.rest), sizeof a.rest);
                std::memcpy(a.inv, take(sizeof a.inv), sizeof a.inv);
                copy(a.v, a.nv);
                for (int k = 0; k < 2; ++k) copy(a.f[k], a.ni[k]);
                a.jpg = reinterpret_cast<const unsigned char*>(take(a.nJpg));
                a.alpha = reinterpret_cast<const unsigned char*>(take(a.nAlpha));
                a.mask = reinterpret_cast<const unsigned char*>(take(a.nMask));
            }
            for (auto& c : clips) {
                c.name = std::string(take(32)); c.frames = int(u32()); std::memcpy(&c.fps, take(4), 4);
                copy(c.t, size_t(c.frames) * 3);
                copy(c.q, size_t(c.frames) * kBones * 4);
            }
        } catch (const std::exception& e) { if (err) *err = e.what(); return false; }
        return true;
    }
    static void decode(Avatar& a) {
        int n;
        unsigned char* p = stbi_load_from_memory(a.jpg, int(a.nJpg), &a.w, &a.h, &n, 4);
        if (p) { a.rgba.assign(p, p + size_t(a.w) * a.h * 4); stbi_image_free(p); }
        int aw = 0, ah = 0;
        unsigned char* q = stbi_load_from_memory(a.alpha, int(a.nAlpha), &aw, &ah, &n, 1);   // lower right corner: the hair cards
        if (p && q) for (int y = 0; y < ah; ++y) for (int x = 0; x < aw; ++x)
            a.rgba[(size_t(a.h - ah + y) * a.w + (a.w - aw) + x) * 4 + 3] = q[size_t(y) * aw + x];
        if (q) stbi_image_free(q);
        unsigned char* m = stbi_load_from_memory(a.mask, int(a.nMask), &a.mw, &a.mh, &n, 3);
        if (m) { a.m.assign(m, m + size_t(a.mw) * a.mh * 3); stbi_image_free(m); }
    }
    int avatar(const std::string& n) const {
        for (size_t i = 0; i < avatars.size(); ++i) if (avatars[i].name == n) return int(i);
        throw std::runtime_error("people.bin has no avatar " + n);
    }
    const Clip& clip(const std::string& n) const {
        for (const auto& c : clips) if (c.name == n) return c;
        throw std::runtime_error("people.bin has no clip " + n);
    }
};

namespace {
// ---------------------------------------------------------------- shaders
const char* kSkinCommon = R"GLSL(
layout(location = 0) in vec4 aPos;      // 0.1 mm
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec2 aUV;
layout(location = 3) in uvec4 aJ;
layout(location = 4) in vec4 aW;
uniform sampler2D uBones;
mat3x4 boneAt(int row, uint j) {
    int i = row * 96 + int(j) * 3, w = 768;
    return mat3x4(texelFetch(uBones, ivec2(i % w, i / w), 0), texelFetch(uBones, ivec2((i + 1) % w, (i + 1) / w), 0),
                  texelFetch(uBones, ivec2((i + 2) % w, (i + 2) / w), 0));
}
mat3x4 skinAt(int row) { return boneAt(row, aJ.x) * aW.x + boneAt(row, aJ.y) * aW.y + boneAt(row, aJ.z) * aW.z + boneAt(row, aJ.w) * aW.w; }
)GLSL";

const char* kFloorVS = R"GLSL(
layout(location = 5) in vec4 iPos;      // x, y, z, yaw
layout(location = 6) in vec4 iAnim;     // first row, frames, frame (with fraction), scale
layout(location = 7) in vec4 iUpper;
layout(location = 8) in vec4 iLower;
layout(location = 9) in vec4 iMisc;     // texture layer, lightness of the photographed garments, -
uniform mat4 uVP;
uniform vec3 uHallOff;
out vec3 vPos; out vec3 vNrm; out vec3 vUV; out float vH;
flat out vec4 vUpper; flat out vec4 vLower; flat out vec4 vMisc;
void main() {
    float f = mod(iAnim.z, iAnim.y); int f0 = int(f), n = int(iAnim.y);
    mat3x4 M = skinAt(int(iAnim.x) + f0) * (1.0 - fract(f)) + skinAt(int(iAnim.x) + (f0 + 1) % n) * fract(f);
    vec3 p = (vec4(aPos.xyz * 1e-4, 1.0) * M) * iAnim.w, q = vec4(aNrm, 0.0) * M;
    float c = cos(iPos.w), s = sin(iPos.w);
    vPos = vec3(c * p.x - s * p.y, s * p.x + c * p.y, p.z) + iPos.xyz + uHallOff;
    vNrm = vec3(c * q.x - s * q.y, s * q.x + c * q.y, q.z);
    vH = p.z; vUV = vec3(aUV, iMisc.x); vUpper = iUpper; vLower = iLower; vMisc = iMisc;
    gl_Position = uVP * vec4(vPos, 1.0);
}
)GLSL";

// New colour for a garment: the photo keeps its folds, seams and prints as light and dark.
const char* kDress = R"GLSL(
vec3 dress(vec3 photo, vec2 mask, vec4 upper, vec4 lower, vec2 grey) {
    float l = dot(photo, vec3(0.2126, 0.7152, 0.0722));
    vec2 k = 0.2 + 0.8 * min(vec2(l) / max(grey, vec2(0.012)), vec2(2.2));
    photo = mix(photo, upper.rgb * k.x, mask.x * upper.a);
    return mix(photo, lower.rgb * k.y, mask.y * lower.a);
}
)GLSL";

const char* kFloorFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vUV; in float vH;
flat in vec4 vUpper; flat in vec4 vLower; flat in vec4 vMisc;
uniform sampler2DArray uCol;
uniform sampler2DArray uMask;
out vec4 fragColor;
void main() {
    vec4 t = texture(uCol, vUV);
    float a = clamp((t.a - 0.45) / max(fwidth(t.a), 1e-3) + 0.5, 0.0, 1.0);
    if (a < 0.1) discard;
    vec2 m = texture(uMask, vUV).rg;
    vec3 N = normalize(vNrm);
    if (!gl_FrontFacing) N = -N;
    vec3 alb = dress(t.rgb, m, vUpper, vLower, vMisc.yz);
    float cloth = clamp(m.x + m.y, 0.0, 1.0);
    fragColor = vec4(hallLight(vPos, N, alb, mix(0.55, 0.85, cloth), mix(0.6, 1.0, smoothstep(0.0, 0.9, vH))), a);
}
)GLSL";
const char* kFloorDepthFS = R"GLSL(
in vec3 vUV;
uniform sampler2DArray uCol;
void main() { if (texture(uCol, vUV).a < 0.5) discard; }
)GLSL";

// Pictures for the stands: one posed avatar seen from one side, flat light.
const char* kBakeVS = R"GLSL(
uniform int uRow;
uniform vec3 uRight, uTo;               // picture axes (uTo points to the camera), up is z
uniform vec4 uRect;                     // centre x, bottom, width, height (m)
uniform float uLayer;
out vec3 vN; out vec3 vUV;
void main() {
    mat3x4 M = skinAt(uRow);
    vec3 p = vec4(aPos.xyz * 1e-4, 1.0) * M, n = vec4(aNrm, 0.0) * M;
    vN = vec3(dot(n, uRight), n.z, dot(n, uTo));
    vUV = vec3(aUV, uLayer);
    float d = dot(p, uTo);
    gl_Position = vec4((dot(p, uRight) - uRect.x) / uRect.z * 2.0, (p.z + d * 0.10 - uRect.y) / uRect.w * 2.0 - 1.0, -d * 0.5, 1.0);
}
)GLSL";
const char* kBakeFS = R"GLSL(
in vec3 vN; in vec3 vUV;
uniform sampler2DArray uCol;
uniform sampler2DArray uMask;
uniform vec4 uPlain;                    // a = 1: this colour instead of the photo (telephones)
layout(location = 0) out vec4 oCol;
layout(location = 1) out vec4 oNrm;
void main() {
    vec4 t = texture(uCol, vUV);
    if (t.a < 0.45) discard;
    vec3 n = normalize(vN); if (n.z < 0.0) n = -n;
    oCol = vec4(t.rgb, 1.0);
    oNrm = vec4(n.xy * 0.5 + 0.5, texture(uMask, vUV).rg);
    if (uPlain.a > 0.5) { oCol = uPlain; oNrm.zw = vec2(0.0); }
}
)GLSL";
const char* kCopyVS = "out vec2 vUV; void main() { vUV = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); gl_Position = vec4(vUV * 2.0 - 1.0, 0.0, 1.0); }\n";
const char* kCopyFS = R"GLSL(
in vec2 vUV;
uniform sampler2D uSrc;
uniform vec4 uCell;                     // origin and size in the big picture, texture coordinates
uniform vec2 uStep;                     // half a texel
uniform sampler2D uCover;               // colour picture: where there is somebody
uniform int uGrow;                      // normals and masks: spread them past the outline
out vec4 o;
void main() {
    if (uGrow == 1) {
        vec4 sum = vec4(0.0); float w = 0.0;
        for (int k = 0; k < 2 && w < 0.02; ++k) {
            float d = k == 0 ? 2.0 : 5.0; int r = k + 1;                 // four taps between texels, a wider ring outside
            for (int y = -r; y < r; ++y) for (int x = -r; x < r; ++x) {
                vec2 q = clamp(uCell.xy + vUV * uCell.zw + (vec2(x, y) + 0.5) * d * uStep, uCell.xy + uStep, uCell.xy + uCell.zw - uStep);
                float a = texture(uCover, q).a; sum += texture(uSrc, q) * a; w += a;
            }
        }
        o = w > 0.02 ? sum / w : vec4(0.5, 0.5, 0.0, 0.0);
        return;
    }
    o = texture(uSrc, uCell.xy + vUV * uCell.zw);      // twice as large: between four texels
}
)GLSL";

// Spectators. All the life is computed here from time, cheer and each person's seed.
constexpr int kPoses = 9, kViews = 5;   // sit, sit with folded arms or thinking, sit and film, 2 x clap, 2 x standing clap, 2 x arms up
constexpr float kViewStep = 35.f * kPi / 180.f;
const char* kStandVS = R"GLSL(
layout(location = 0) in vec4 iPos;      // seat centre on the row floor, yaw
layout(location = 1) in vec4 iWho;      // picture set, size, seed, mirrored
layout(location = 2) in vec4 iUpper;
layout(location = 3) in vec4 iLower;
layout(location = 4) in vec4 iMisc;     // lightness of the garments, cheer at which he gets up, light on him
layout(location = 5) in vec2 aCorner;
uniform mat4 uVP;
uniform vec3 uHallOff, uEyePos;
uniform float uTime, uCheer, uKeep;
out vec3 vPos; out vec3 vUV; out vec3 vRight; out vec3 vTo; out float vH;
flat out vec4 vUpper; flat out vec4 vLower; flat out vec4 vMisc;
float h1(float n) { return fract(sin(n * 91.3458) * 47453.5453); }
void main() {
    float seed = iWho.z, s1 = h1(seed), s2 = h1(seed + 1.7), s3 = h1(seed + 3.1), s4 = h1(seed + 5.3);
    vec3 base = iPos.xyz + uHallOff;
    vec2 face = vec2(cos(iPos.w), sin(iPos.w));
    vec2 to = normalize(uEyePos.xy - base.xy);
    vec3 right = vec3(-to.y, to.x, 0.0);
    // which picture side: angle of the camera from where he looks
    float rel = atan(face.x * to.y - face.y * to.x, dot(face, to));
    float mir = iWho.w > 0.5 ? -1.0 : 1.0;
    float view = clamp(floor(mir * rel / VIEW_STEP + 2.5 + (s4 - 0.5) * 0.5), 0.0, 4.0);
    // what he does
    float up = smoothstep(iMisc.z, iMisc.z + 0.10, uCheer);
    float rate = 2.6 + 1.7 * s2, beat = fract(uTime * rate + s3);
    float spell = floor(uTime / (5.0 + 4.0 * s1) + s3 * 7.0);              // now and then somebody claps
    float calm = step(h1(seed * 3.0 + spell), 0.05);
    float clap = max(calm, step(0.06 + 0.5 * s1 * iMisc.z, uCheer));
    float kind = h1(seed + 9.0), film = step(0.93 - 0.10 * uCheer, h1(seed + 21.0));
    float pose = film > 0.5 ? 2.0 : clap > 0.5 ? (beat < 0.45 ? 3.0 : 4.0) : (kind < 0.55 ? 0.0 : 1.0);
    float lift = up * 0.42;
    if (up > 0.5) {
        bool arms = h1(seed + 11.0 + floor(uTime / 3.0 + s2 * 5.0)) < 0.25 + 0.45 * uCheer;
        float wave = fract(uTime * (1.3 + s2) + s3);
        pose = arms ? (wave < 0.5 ? 7.0 : 8.0) : (beat < 0.45 ? 5.0 : 6.0);
        lift = (up - 1.0) * 0.35;
        lift += 0.05 * uCheer * s1 * abs(sin(uTime * (4.0 + 2.0 * s2) + s3 * 6.3));    // bouncing
    }
    bool standing = pose > 4.5;
    float W = standing ? STAND_W : SIT_W, H = standing ? STAND_H : SIT_H, z0 = -0.06;
    float size = iWho.y;
    vec2 c = aCorner;
    float h = z0 + c.y * H;                                                // height on the body
    // breathing and shifting his weight: the upper body moves, the seat does not
    float t = uTime * (0.35 + 0.4 * s1) + seed;
    float sway = (sin(t) + 0.5 * sin(t * 2.3 + s2 * 6.0)) * 0.012 * (1.0 + 2.0 * uCheer) * smoothstep(0.4, 1.4, h);
    vec3 centre = base + vec3(face * (standing ? 0.0 : SIT_FWD) * size, 0.0);
    vec3 p = centre + right * (((c.x - 0.5) * W) * size + sway) + vec3(0.0, 0.0, h * size * (1.0 + 0.004 * sin(uTime * (1.2 + s2) + seed)) + lift);
    if (s1 > uKeep) p = vec3(0.0, 0.0, -1000.0);
    vPos = p; vH = h; vRight = right; vTo = vec3(to, 0.0);
    vUV = vec3(mir > 0.0 ? c.x : 1.0 - c.x, c.y, iWho.x * float(POSES * 5) + pose * 5.0 + view);
    if (mir < 0.0) vRight = -right;
    vUpper = iUpper; vLower = iLower; vMisc = iMisc;
    gl_Position = uVP * vec4(p, 1.0);
    // the seat in front of his back must not cover his legs: depth of a point a little further
    // forward, but behind the board at the front of the stand
    vec4 q = uVP * vec4(p + normalize(uEyePos - p) * 0.08 + vec3(0.0, iPos.y < 0.0 ? 0.2 : -0.2, 0.0), 1.0);
    gl_Position.z = q.z / q.w * gl_Position.w;
}
)GLSL";
const char* kStandFS = R"GLSL(
in vec3 vPos; in vec3 vUV; in vec3 vRight; in vec3 vTo; in float vH;
flat in vec4 vUpper; flat in vec4 vLower; flat in vec4 vMisc;
uniform sampler2DArray uCol;
uniform sampler2DArray uNrm;
uniform int uDepthOnly;
out vec4 fragColor;
void main() {
    vec4 t = texture(uCol, vUV);
    if (uDepthOnly == 1) { if (t.a < 0.55) discard; fragColor = vec4(0.0); return; }
    float a = clamp((t.a - 0.5) * 1.25 + 0.5, 0.0, 1.0);
    if (a < 0.03) discard;
    vec4 g = texture(uNrm, vUV);
    vec2 n = clamp(g.xy * 2.0 - 1.0, -1.0, 1.0);
    vec3 N = normalize(vRight * n.x + vec3(0.0, 0.0, n.y) + vTo * sqrt(max(1.0 - dot(n, n), 0.03)));
    vec3 alb = dress(t.rgb / t.a, g.zw, vUpper, vLower, vMisc.xy) * vMisc.w;
    alb = mix(vec3(dot(alb, vec3(0.2126, 0.7152, 0.0722))), alb, 0.85);
    float ao = mix(0.35, 1.0, smoothstep(0.1, 1.05, vH));                  // deep between the rows
    fragColor = vec4(hallLight(vPos, N, alb * mix(0.6, 1.0, ao), 0.85, ao) * a, a);
}
)GLSL";

// Camera flashes: additive soft stars.
const char* kFlashVS = R"GLSL(
layout(location = 0) in vec4 iPos;      // position, brightness
uniform mat4 uVP;
uniform vec3 uHallOff, uEyePos;
out vec2 vQ; out float vB;
void main() {
    vQ = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0; vB = iPos.w;
    vec3 c = iPos.xyz + uHallOff, to = normalize(uEyePos - c), r = normalize(cross(vec3(0, 0, 1), to)), u = cross(to, r);
    float s = 0.25 + 0.022 * length(uEyePos - c);
    gl_Position = uVP * vec4(c + to * 1.3 + (r * vQ.x + u * vQ.y) * s, 1.0);
}
)GLSL";
const char* kFlashFS = R"GLSL(
in vec2 vQ; in float vB;
out vec4 fragColor;
void main() {
    float r = length(vQ); if (r > 1.0) discard;
    float core = 1.0 - smoothstep(0.05, 0.22, r), halo = pow(1.0 - r, 3.0);
    fragColor = vec4(vec3(0.88, 0.94, 1.0) * vB * (core * 40.0 + halo * 3.0), 0.0);
}
)GLSL";

// Soft contact shadow under everybody on the hall floor.
const char* kBlobVS = R"GLSL(
layout(location = 5) in vec4 iPos;
layout(location = 6) in vec4 iAnim;
uniform mat4 uVP;
uniform vec3 uHallOff;
out vec2 vQ;
void main() {
    vQ = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
    float c = cos(iPos.w), s = sin(iPos.w); vec2 q = vQ * vec2(0.42, 0.46) * iAnim.w;
    gl_Position = uVP * vec4(vec3(c * q.x - s * q.y, s * q.x + c * q.y, 0.012) + iPos.xyz + uHallOff, 1.0);
}
)GLSL";
const char* kBlobFS = "in vec2 vQ; out vec4 fragColor; void main() { float r = length(vQ); fragColor = vec4(0.0, 0.0, 0.0, 0.6 * pow(max(1.0 - r, 0.0), 1.3)); }\n";

// National flags held up in the stands.
const char* kFlagVS = R"GLSL(
layout(location = 0) in vec4 iPos;      // foot of the pole, yaw
layout(location = 1) in vec4 iWho;      // pattern, size, seed, -
layout(location = 2) in vec4 iA;
layout(location = 3) in vec4 iB;
layout(location = 4) in vec4 iC;
layout(location = 5) in vec3 aGrid;     // u, v, 1 = pole
uniform mat4 uVP;
uniform vec3 uHallOff;
uniform float uTime, uCheer;
out vec3 vPos; out vec3 vNrm; out vec2 vUV; flat out vec4 vA; flat out vec4 vB; flat out vec4 vC; flat out float vKind; flat out float vPole;
void main() {
    float t = uTime * (1.2 + 1.8 * uCheer) + iWho.z * 40.0;
    float tilt = sin(t * 1.3) * (0.10 + 0.30 * uCheer);                    // the pole swings from the hands
    vec2 r = vec2(cos(iPos.w), sin(iPos.w)), f = vec2(-r.y, r.x);          // along the cloth, away from it
    float S = iWho.y; vec2 q; float w = 0.0, wd = 0.0;
    if (aGrid.z > 0.5) q = vec2((aGrid.x - 0.5) * 0.02, aGrid.y * (0.55 + 0.68 * S));
    else {
        float u = aGrid.x;
        w = 0.10 * S * u * sin(6.0 * u - t * 4.0 + aGrid.y); wd = 0.10 * (sin(6.0 * u - t * 4.0 + aGrid.y) + 6.0 * u * cos(6.0 * u - t * 4.0 + aGrid.y));
        q = vec2(u * S * 0.96, 0.55 + 0.66 * S * aGrid.y - 0.12 * S * u * u + 0.02 * sin(t * 2.0 + u * 4.0));
    }
    q = mat2(cos(tilt), sin(tilt), -sin(tilt), cos(tilt)) * q;
    vPos = iPos.xyz + vec3(r * q.x + f * w, q.y) + uHallOff;
    vNrm = normalize(vec3(f - r * wd, 0.0));
    vUV = aGrid.xy; vPole = aGrid.z; vA = iA; vB = iB; vC = iC; vKind = iWho.x;
    gl_Position = uVP * vec4(vPos, 1.0);
}
)GLSL";
const char* kFlagFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec2 vUV; flat in vec4 vA; flat in vec4 vB; flat in vec4 vC; flat in float vKind; flat in float vPole;
out vec4 fragColor;
float bandAt(float x, float a, float b) { float w = fwidth(x); return smoothstep(a - w, a + w, x) * (1.0 - smoothstep(b - w, b + w, x)); }
void main() {
    vec3 c = vA.rgb; vec2 p = vUV;
    if (vPole > 0.5) c = vec3(0.35);
    else if (vKind < 0.5) c = mix(mix(vA.rgb, vB.rgb, bandAt(p.x, 0.333, 9.0)), vC.rgb, bandAt(p.x, 0.667, 9.0));        // upright bands
    else if (vKind < 1.5) c = mix(mix(vC.rgb, vB.rgb, bandAt(p.y, 0.333, 9.0)), vA.rgb, bandAt(p.y, 0.667, 9.0));        // level bands
    else if (vKind < 2.5) {                                                                                            // Nordic cross
        float o = max(bandAt(p.x, 0.27, 0.45), bandAt(p.y, 0.37, 0.63)), i = max(bandAt(p.x, 0.315, 0.405), bandAt(p.y, 0.435, 0.565));
        c = mix(mix(vA.rgb, vB.rgb, o), vC.rgb, i);
    } else { float d = length((p - 0.5) * vec2(1.5, 1.0)); c = mix(vA.rgb, vB.rgb, 1.0 - smoothstep(0.3 - fwidth(d), 0.3 + fwidth(d), d)); }   // disc
    vec3 N = normalize(vNrm); if (!gl_FrontFacing) N = -N;
    vec3 back = hallLight(vPos, -N, c, 0.8, 1.0);
    fragColor = vec4(hallLight(vPos, N, c, 0.8, 1.0) * 0.8 + back * 0.2, 1.0);                                          // light comes through
}
)GLSL";

const char* kPropVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec3 aCol;
uniform mat4 uVP;
uniform vec3 uHallOff;
out vec3 vPos; out vec3 vNrm; out vec3 vCol;
void main() { vPos = aPos + uHallOff; vNrm = aNrm; vCol = aCol; gl_Position = uVP * vec4(vPos, 1.0); }
)GLSL";
const char* kPropFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol;
out vec4 fragColor;
void main() { vec3 N = normalize(vNrm); if (!gl_FrontFacing) N = -N; fragColor = vec4(hallLight(vPos, N, vCol, 0.45, 1.0), 1.0); }
)GLSL";
const char* kDepthFS = "void main() {}\n";

// picture frames of the spectators (m)
constexpr float kSitH = 1.62f, kSitW = kSitH * 2 / 3, kSitFwd = 0.16f, kStandH = 2.34f, kStandW = kStandH * 2 / 3, kPicZ0 = -0.06f;

std::string standDefines() {
    char b[256];
    std::snprintf(b, sizeof b, "#define POSES %d\n#define VIEW_STEP %f\n#define SIT_W %f\n#define SIT_H %f\n#define SIT_FWD %f\n#define STAND_W %f\n#define STAND_H %f\n",
                  kPoses, kViewStep, kSitW, kSitH, kSitFwd, kStandW, kStandH);
    return b;
}
GLuint arrayTex(GLenum internal, int w, int h, int layers, GLenum wrap = GL_CLAMP_TO_EDGE) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D_ARRAY, t);
    int levels = 1;
    while ((std::max(w, h) >> levels) > 0) ++levels;
    for (int l = 0; l < levels; ++l)
        glTexImage3D(GL_TEXTURE_2D_ARRAY, l, GLint(internal), std::max(w >> l, 1), std::max(h >> l, 1), layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GLint(wrap));
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GLint(wrap));
    return t;
}
void bindAt(int unit, GLenum target, GLuint tex, GLuint prog, const char* name) {
    glActiveTexture(GLenum(GL_TEXTURE0 + unit));
    glBindTexture(target, tex);
    setI(prog, name, unit);
    glActiveTexture(GL_TEXTURE0);
}
constexpr int kUnitA = 12, kUnitB = 13, kUnitBones = 14;   // above everything setLighting uses

void addCylinder(MeshBuilder& b, V3 a, V3 c, float ra, float rc, V3 col, int n = 12) {
    const V3 ax = normalize(c - a), u = normalize(cross(ax, std::fabs(ax.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0})), w = cross(ax, u);
    for (int i = 0; i < n; ++i) {
        const float p = 2 * kPi * i / n, q = 2 * kPi * (i + 1) / n;
        const V3 d0 = u * std::cos(p) + w * std::sin(p), d1 = u * std::cos(q) + w * std::sin(q);
        b.quad(a + d0 * ra, a + d1 * ra, c + d1 * rc, c + d0 * rc, col);
        const unsigned at = unsigned(b.v.size());                       // front cap
        for (const V3& e : {c, c + d0 * rc, c + d1 * rc}) { Vertex v{}; v.p[0] = e.x; v.p[1] = e.y; v.p[2] = e.z; v.n[0] = ax.x; v.n[1] = ax.y; v.n[2] = ax.z; v.c[0] = col.x; v.c[1] = col.y; v.c[2] = col.z; b.v.push_back(v); }
        for (unsigned k = 0; k < 3; ++k) b.i.push_back(at + k);
    }
}
void addBox(MeshBuilder& b, V3 c, V3 fwd, float l, float w, float h, V3 col) {   // turned box
    const V3 f = normalize(fwd), s = normalize(cross(V3{0, 0, 1}, f)), u = cross(f, s);
    auto P = [&](float i, float j, float k) { return c + f * (i * l / 2) + s * (j * w / 2) + u * (k * h / 2); };
    b.quad(P(1, -1, -1), P(1, 1, -1), P(1, 1, 1), P(1, -1, 1), col); b.quad(P(-1, 1, -1), P(-1, -1, -1), P(-1, -1, 1), P(-1, 1, 1), col);
    b.quad(P(1, 1, -1), P(-1, 1, -1), P(-1, 1, 1), P(1, 1, 1), col); b.quad(P(-1, -1, -1), P(1, -1, -1), P(1, -1, 1), P(-1, -1, 1), col);
    b.quad(P(1, -1, 1), P(1, 1, 1), P(-1, 1, 1), P(-1, -1, 1), col); b.quad(P(1, 1, -1), P(1, -1, -1), P(-1, -1, -1), P(-1, 1, -1), col);
}
// Broadcast camera on a tripod, lens along dir.
void addTvCamera(MeshBuilder& b, V3 foot, V3 dir) {
    const V3 m = srgb(0.10f, 0.10f, 0.11f), k = srgb(0.05f, 0.05f, 0.06f), d = normalize(V3{dir.x, dir.y, 0});
    const V3 top = foot + V3{0, 0, 1.28f};
    for (int i = 0; i < 3; ++i) {
        const float a = std::atan2(d.y, d.x) + kPi / 3 + 2 * kPi / 3 * i;
        addCylinder(b, foot + V3{0.48f * std::cos(a), 0.48f * std::sin(a), 0}, top, 0.022f, 0.03f, m, 6);
    }
    addCylinder(b, top, top + V3{0, 0, 0.12f}, 0.07f, 0.09f, m, 10);
    const V3 c = top + V3{0, 0, 0.27f};
    addBox(b, c, d, 0.46f, 0.15f, 0.24f, k);
    addCylinder(b, c + d * 0.23f, c + d * 0.55f, 0.065f, 0.08f, m, 12);
    addBox(b, c + d * 0.58f, d, 0.10f, 0.22f, 0.17f, k);
    addBox(b, c + d * -0.30f + V3{0, 0, 0.02f}, d, 0.14f, 0.12f, 0.16f, m);
    addBox(b, c + d * -0.10f + V3{0, 0, 0.19f}, d, 0.16f, 0.24f, 0.13f, m);
    addCylinder(b, top + V3{0, 0, 0.1f}, top + d * -0.55f + V3{0, 0, -0.06f}, 0.012f, 0.012f, m, 6);
}
}  // namespace

Crowd::Crowd() = default;
Crowd::~Crowd() = default;

// ---------------------------------------------------------------- posing
int Crowd::poseRow(int av, const std::string& clipName, int* frames, float* fps) {
    const auto& a = data_->avatars[av];
    const std::string g = a.female() ? "f-" : "m-";
    std::string full = clipName.size() > 1 && clipName[1] == '-' ? clipName : g + clipName;
    const auto& c = data_->clip(full);
    if (frames) *frames = c.frames;
    if (fps) *fps = c.fps;
    const std::string key = a.name + "/" + full;
    for (const auto& r : rows_) if (r.first == key) return r.second;
    const int row = int(bones_.size() / (kRowTexels * 4));
    rows_.push_back({key, row});
    bones_.resize(bones_.size() + size_t(c.frames) * kRowTexels * 4);
    // the clip was captured on an adult: hip height in proportion to the legs
    const auto& ref = data_->avatars[data_->avatar(full[0] == 'f' ? "female-adult-01" : "male-adult-06")];
    const float legs = a.off[bPelvis][2] / ref.off[bPelvis][2];
    std::vector<Mat34> skin(size_t(c.frames) * kBones);
    float pelvis = 0, low = 0;
    std::vector<unsigned> feet;
    for (unsigned i = 0; i < a.nv; i += 2) { const int j = a.v[i].j[0]; if (j == bFootL || j == bFootR || j == bToeL || j == bToeR) feet.push_back(i); }
    const int probes = 5;
    for (int f = 0; f < c.frames; ++f) {
        Mat34 W[kBones];
        for (int b = 0; b < kBones; ++b) {
            const int16_t* q = c.q.data() + (size_t(f) * kBones + b) * 4;
            const Q r{q[0] / 32767.f, q[1] / 32767.f, q[2] / 32767.f, q[3] / 32767.f};
            const int p = data_->parent[b];
            W[b] = p < 0 ? rigid(r, c.t[f * 3] * legs, c.t[f * 3 + 1] * legs, c.t[f * 3 + 2] * legs) : mul(W[p], rigid(r, a.off[b][0], a.off[b][1], a.off[b][2]));
            skin[size_t(f) * kBones + b] = mul(W[b], a.inv[b]);
        }
        pelvis += W[bPelvis].m[11] / c.frames;
        if (f % std::max(1, c.frames / probes) == 0) {
            float lo = 1e9f;
            for (unsigned i : feet) {
                const auto& v = a.v[i];
                float z = 0;
                for (int k = 0; k < 4; ++k) if (v.w[k]) {
                    const float* m = skin[size_t(f) * kBones + v.j[k]].m + 8;
                    z += v.w[k] / 255.f * (m[0] * v.p[0] * 1e-4f + m[1] * v.p[1] * 1e-4f + m[2] * v.p[2] * 1e-4f + m[3]);
                }
                lo = std::min(lo, z);
            }
            low += lo / float((c.frames + std::max(1, c.frames / probes) - 1) / std::max(1, c.frames / probes));
        }
    }
    float dz = -low;                                         // soles on the ground
    const bool sits = full.find("-sit") != std::string::npos || full.find("-table") != std::string::npos || full.find("-think") != std::string::npos;
    if (sits) dz = std::max(dz, 0.565f - pelvis);            // a child: on the seat, feet in the air
    float* out = bones_.data() + size_t(row) * kRowTexels * 4;
    for (auto& m : skin) { m.m[11] += dz; std::memcpy(out, m.m, 48); out += 12; }
    return row;
}

// ---------------------------------------------------------------- placing
namespace {
struct Kit { V3 upper, lower; };
V3 mixV(V3 a, V3 b, float t) { return lerp(a, b, t); }
const V3 kRed = srgb(0.68f, 0.09f, 0.11f), kRoyal = srgb(0.13f, 0.26f, 0.60f), kNavy = srgb(0.07f, 0.10f, 0.24f), kWhite = srgb(0.88f, 0.88f, 0.88f),
         kBlack = srgb(0.09f, 0.09f, 0.10f), kGreen = srgb(0.03f, 0.40f, 0.22f), kSky = srgb(0.35f, 0.60f, 0.85f), kYellow = srgb(0.92f, 0.76f, 0.10f), kGreyC = srgb(0.45f, 0.46f, 0.48f);
void setCol(float* o, V3 c, float amount) { o[0] = c.x; o[1] = c.y; o[2] = c.z; o[3] = amount; }

const char* const kTrackSuit[] = {"male-adult-10", "male-adult-17", "female-adult-12", "male-adult-04", "male-adult-20", "female-adult-14", "male-adult-18", "male-adult-06", "male-adult-12", "male-adult-02"};
const char* const kAthlete[] = {"sports-male-04", "sports-female-02", "sports-male-02", "sports-male-03"};
const char* const kWaits[] = {"idle1", "look", "hips", "idle2", "fold", "talk1", "listen", "wait1", "clap1"};

// The people of a smaller venue. add(who, what he does, x, y, z, yaw, clothes, how much of their colour above and below).
// An evening at the club: one coach by the track and one at the mat, the group waiting for its turn.
template <class Add, class Cheers> void gymPeople(Add add, Cheers cheers) {
    const float fz = kFloorZ, up = kPi / 2;
    static const Kit coach{kRoyal, kBlack}, shirt[] = {{srgb(0.90f, 0.70f, 0.16f), kBlack}, {kRoyal, kNavy}, {kWhite, kBlack}, {kRed, kBlack}, {kGreyC, kNavy}};
    cheers(add("male-adult-17", "hips", -8.3f, -3.75f, fz, up + 0.25f, &coach, 0.95f, 0.9f), "clap2", 0.2f);
    cheers(add("female-adult-12", "fold", 3.9f, -3.9f, fz, up + 0.7f, &coach, 0.95f, 0.9f), "up1", 0.3f);
    // the queue behind the start
    cheers(add("sports-male-03", "idle1", -41.6f, -2.3f, fz, 0.10f, &shirt[1], 0.95f, 0.8f), "clap1", 0.25f);
    cheers(add("sports-female-02", "look", -42.4f, -2.9f, fz, 0.25f, &shirt[0], 0.95f, 0.8f), "clap2", 0.15f);
    add("sports-male-02", "talk1", -43.4f, -2.2f, fz, -0.5f, &shirt[2], 0.95f, 0.8f);
    add("male-adult-16", "listen", -43.0f, -3.3f, fz, 1.2f, &shirt[4], 0.95f, 0.8f);
    // on the bench
    static const char* sit[] = {"sit1", "sit3", "sitfold", "sit2"};
    static const char* who[] = {"sports-male-04", "female-adult-13", "male-adult-20", "female-adult-17"};
    for (int i = 0; i < 4; ++i) cheers(add(who[i], sit[i], -14.0f + 0.95f * float(i) + 0.12f * float(i % 2), -4.42f, fz, up - 0.12f + 0.1f * float(i), &shirt[(i + 2) % 5], 0.95f, i ? 0.8f : 0.f), "sitclap", 0.2f + 0.1f * float(i));
    // two talk over the next exercise on the sprung floor, one looks at the board
    add("male-adult-18", "talk2", -11.6f, -8.3f, fz + 0.10f, 0.3f, &shirt[3], 0.95f, 0.8f);
    add("sports-female-02", "listen", -10.7f, -8.0f, fz + 0.10f, kPi + 0.3f, &shirt[1], 0.95f, 0.8f);
    add("male-adult-06", "fold", 4.6f, -10.2f, fz, -2.2f, &shirt[4], 0.9f, 0.7f);
    // near side: someone changing, someone watching
    add("male-adult-12", "sit1", -30.8f, 8.68f, fz, -up + 0.2f, &shirt[2], 0.95f, 0.8f);
    cheers(add("female-adult-14", "look", -27.8f, 8.3f, fz, -up + 0.3f, &shirt[0], 0.95f, 0.8f), "clap1", 0.2f);
}

template <class Add> void judgesPeople(Add add, int venue, float z, Rng& r) {
    static const char* judge[] = {"business-female-04", "business-male-03", "business-female-01", "business-male-05", "business-male-02"};
    const JudgesRow j = judgesRow(venue);
    for (int i = 0; i < j.n; ++i) {
        auto& p = add(judge[i % 5], i % 2 ? "table2" : "table1", j.x0 + j.step * float(i), j.y - 0.02f, z, kPi / 2 + r.in(-0.12f, 0.12f), nullptr, 0, 0);
        p.shadow = false; p.scale = 1;
    }
}

// Groups in their club's colours: x, y, how many, colours, the way they look.
struct Group { float x, y; int n; Kit kit; float yaw; };
template <class Add, class Cheers> void groups(Add add, Cheers cheers, Rng& r, const std::vector<Group>& gs, const char* const* moves, int nMoves) {
    int n = 0;
    std::vector<V3> taken;
    for (const Group& g : gs) for (int i = 0; i < g.n; ++i, ++n) {
        float x = g.x, y = g.y;
        for (int t = 0; t < 40; ++t) {
            const float a = r() * 2 * kPi, q = std::sqrt(r()) * (0.35f + 0.17f * float(g.n));
            x = g.x + 1.2f * q * std::cos(a); y = g.y + 0.8f * q * std::sin(a);
            bool ok = true;
            for (const V3& o : taken) ok = ok && (o.x - x) * (o.x - x) + (o.y - y) * (o.y - y) > 0.34f;
            if (ok) break;
        }
        taken.push_back({x, y, 0});
        const bool athlete = r() < 0.45f;
        const char* what = moves[n % nMoves];
        const bool chat = std::strcmp(what, "talk1") == 0 || std::strcmp(what, "listen") == 0;
        const float yaw = chat && g.n > 1 ? std::atan2(g.y - y, g.x - x) : g.yaw + r.in(-0.35f, 0.35f);
        auto& p = add(athlete ? kAthlete[n % 4] : kTrackSuit[(n * 3 + 1) % 10], what, x, y, kFloorZ, yaw, &g.kit, 0.95f, athlete ? 0.6f : 0.9f);
        if (r() < 0.75f) cheers(p, r() < 0.4f ? "up1" : r() < 0.5f ? "clap1" : "clap2", r.in(0.1f, 0.7f));
    }
}

// The club cup: helpers, parents with their telephones, four clubs.
template <class Add, class Cheers> void townPeople(Add add, Cheers cheers, Rng& r) {
    const float fz = kFloorZ, up = kPi / 2;
    const Kit a{kRoyal, kNavy}, b{kRed, kBlack}, c{srgb(0.90f, 0.70f, 0.16f), kBlack}, d{kGreen, kBlack}, helper{srgb(0.90f, 0.42f, 0.12f), kNavy};
    judgesPeople(add, kTownHall, fz, r);
    groups(add, cheers, r, {{-43.6f, -4.6f, 4, a, 0.35f}, {-38.2f, -5.3f, 4, c, 0.9f}, {-31.0f, -5.8f, 3, b, 1.2f}, {-22.5f, -6.0f, 3, d, 1.5f}, {-44.4f, 5.4f, 3, b, -0.3f}, {13.6f, -3.4f, 2, a, 2.7f}, {11.6f, 7.6f, 3, c, -2.5f}}, kWaits, 9);
    cheers(add("male-adult-17", "hips", 3.2f, -4.4f, fz, up + 0.6f, &a, 0.95f, 0.9f), "up1", 0.2f);
    cheers(add("female-adult-12", "clap1", 4.1f, -4.8f, fz, up + 0.7f, &a, 0.95f, 0.9f), "clap2", 0.1f);
    add("male-adult-08", "note", -8.6f, -5.6f, fz, up, &helper, 0.95f, 0.f);
    add("female-adult-14", "fold", -13.8f, -5.5f, fz, up - 0.2f, &helper, 0.95f, 0.8f);
    add("female-adult-08", "photo", -17.0f, -5.7f, fz, up - 0.2f, nullptr, 0, 0);
    add("male-adult-11", "photo", 7.4f, -4.9f, fz, up + 0.7f, nullptr, 0, 0);
    static const char* sit[] = {"sit1", "sitfold", "sit3", "sit2"};
    for (int i = 0; i < 4; ++i) add(kAthlete[i], sit[i], 8.4f + 0.62f * float(i + (i > 1)), -6.2f, fz, up + 0.3f, i % 2 ? &c : &b, 0.95f, 0.7f);
    for (int i = 0; i < 3; ++i) add(kTrackSuit[i + 3], sit[3 - i], -43.9f + 1.2f * float(i), -6.66f, fz, up - 0.5f, &d, 0.95f, 0.8f);
    // coffee and cake
    add("female-adult-13", "listen", -15.9f, 12.6f, fz, -up, nullptr, 0, 0);
    add("male-adult-02", "talk1", -15.2f, 10.5f, fz, up + 0.2f, nullptr, 0, 0);
    add("business-male-07", "wait1", -14.2f, 10.3f, fz, up - 0.2f, nullptr, 0, 0);
    add("female-adult-17", "look", -26.f, 10.8f, fz, -up, nullptr, 0, 0);
}

template <class Add, class Cheers> void nationalPeople(Add add, Cheers cheers, Rng& r, MeshBuilder& mesh) {
    const float fz = kFloorZ, up = kPi / 2;
    const Kit a{kRed, kWhite}, b{kNavy, kNavy}, c{kWhite, kRed}, d{srgb(0.90f, 0.64f, 0.12f), kBlack}, e{kGreen, kNavy}, vest{srgb(0.05f, 0.05f, 0.06f), srgb(0.12f, 0.12f, 0.14f)};
    judgesPeople(add, kNational, fz + 0.16f, r);
    groups(add, cheers, r, {{-43.0f, -4.6f, 4, a, 0.2f}, {-43.6f, 4.2f, 5, b, -0.2f}, {-42.8f, 8.8f, 4, d, -0.3f}, {-37.f, -5.4f, 3, c, 1.2f}, {-27.f, -5.5f, 3, e, 1.4f}, {-12.6f, -5.6f, 2, b, 1.5f}, {13.2f, 7.6f, 3, a, -2.6f}, {-43.4f, -9.4f, 4, e, 0.5f}}, kWaits, 9);
    // warming up on the other track, a queue at its start
    add("sports-male-04", "look", -39.4f, -7.4f, fz + 0.22f, 0.f, &d, 0.95f, 0.f);
    add("sports-male-02", "hips", -40.8f, -7.8f, fz, 0.1f, &a, 0.95f, 0.f);
    add("male-adult-20", "note", -20.4f, -9.3f, fz, up - 0.4f, &b, 0.95f, 0.9f);
    cheers(add("male-adult-17", "hips", 3.4f, -5.2f, fz, up + 0.6f, &a, 0.95f, 0.9f), "up1", 0.2f);
    cheers(add("female-adult-12", "clap1", 4.3f, -5.7f, fz, up + 0.7f, &a, 0.95f, 0.9f), "clap2", 0.1f);
    static const char* sit[] = {"sit1", "sitfold", "sit3", "sit2"};
    for (int i = 0; i < 4; ++i) add(kAthlete[i], sit[i], 6.6f + 0.62f * float(i + (i > 1)), -9.6f, fz, up + 0.3f, i % 2 ? &d : &c, 0.95f, 0.7f);
    for (int i = 0; i < 5; ++i) cheers(add(kTrackSuit[i + 2], sit[i % 4], -38.6f + 1.05f * float(i) + (i > 2 ? 4.5f : 0.f), -10.27f, fz, up - 0.3f, i < 3 ? &c : &e, 0.95f, 0.9f), "sitclap", 0.3f);
    add("business-male-02", "fold", -12.8f, -9.4f, fz, up, nullptr, 0, 0);
    add("business-female-01", "talk2", -11.9f, -9.6f, fz, up + 0.7f, nullptr, 0, 0);
    add("business-male-06", "wait1", 4.6f, -8.2f, fz, up + 0.4f, nullptr, 0, 0);
    // television
    auto operates = [&](float x, float y, float yaw, const char* who) { add(who, "note", x - std::cos(yaw) * 0.72f, y - std::sin(yaw) * 0.72f, fz, yaw, &vest, 0.9f, 0.7f); };
    operates(14.2f, -2.4f, kPi, "male-adult-04"); operates(-20.f, 10.4f, -up, "male-adult-11"); operates(-43.2f, 6.2f, -0.15f, "male-adult-18");
    const float yaw = 2.2f;
    addTvCamera(mesh, {9.6f, -7.2f, fz}, {std::cos(yaw), std::sin(yaw), 0});
    operates(9.6f, -7.2f, yaw, "male-adult-16");
}
}  // namespace

void Crowd::placeFloor(int venue) {
    at_ = &places_[venue];
    Rng r(20251109u + 977u * unsigned(kWorlds - venue));
    const float fz = kFloorZ;
    const auto& d = *data_;
    auto add = [&](const std::string& who, const std::string& clip, float x, float y, float z, float yaw, const Kit* kit, float amountU, float amountL) -> Person& {
        Person p;
        p.avatar = d.avatar(who);
        p.row = poseRow(p.avatar, clip, &p.frames, &p.fps);
        p.phase = r() * p.frames;
        p.fps *= r.in(0.9f, 1.08f);
        p.x = x; p.y = y; p.z = z; p.yaw = yaw; p.scale = r.in(0.955f, 1.03f);
        if (kit) { setCol(p.upper, kit->upper, amountU); setCol(p.lower, kit->lower, amountL); }
        at_->people.push_back(p);
        return at_->people.back();
    };
    auto cheers = [&](Person& p, const char* clip, float at) { p.cheerRow = poseRow(p.avatar, clip, &p.cheerFrames, &p.cheerFps); p.cheerAt = at; };
    if (venue == kGym) { gymPeople(add, cheers); return; }
    if (venue == kTownHall) { townPeople(add, cheers, r); return; }
    if (venue == kNational) {
        MeshBuilder b;
        nationalPeople(add, cheers, r, b);
        at_->pieces.push_back({b.build(), MatPlain, 0.5f});
        return;
    }
    // The mixed zone in front of the stage wall: teams stand in clumps, everybody watches the
    // track, some talk. A clump is a country: one tracksuit colour, a coach or two among them.
    static const Kit teams[] = {{kRed, kBlack}, {kRoyal, kRoyal}, {kNavy, kNavy}, {kWhite, kRoyal}, {kBlack, kBlack}, {kRed, kWhite}, {kGreen, kBlack}, {kRoyal, kBlack}, {kWhite, kNavy}, {kNavy, kGreyC}};
    static const char* track[] = {"male-adult-10", "male-adult-17", "female-adult-12", "male-adult-04", "male-adult-20", "female-adult-14", "male-adult-18", "male-adult-06", "male-adult-12", "male-adult-02"};
    static const char* gym[] = {"sports-male-04", "sports-female-02", "sports-male-02", "male-adult-16", "female-adult-17", "male-adult-11", "female-adult-08", "sports-male-03", "female-adult-13"};
    static const char* staff[] = {"business-male-02", "business-female-01", "business-male-06", "business-male-05", "business-female-04", "business-male-03", "male-adult-08", "business-male-07"};
    static const char* calm[] = {"idle1", "idle2", "look", "wait1", "listen", "fold", "hips", "talk1", "fold", "clap1", "idle2", "hips"};
    struct Clump { float x, y; int n; int team; };
    static const Clump clumps[] = {{-43.5f, 1.9f, 3, 2}, {-44.2f, 3.3f, 5, 0}, {-43.4f, 4.6f, 4, 4}, {-44.3f, 5.6f, 5, 5}, {-43.4f, 7.3f, 5, 1}, {-44.4f, 8.2f, 5, 7}, {-43.3f, 9.1f, 5, 8}, {-44.3f, 10.1f, 5, 3}, {-43.5f, 11.2f, 5, 9}, {-44.2f, 11.9f, 3, 6}};
    int nTrack = 0, nGym = 0, nStaff = 0, nCalm = 0;
    std::vector<V3> taken = {{-43.3f, 6.4f, 0}, {-43.9f, 6.5f, 0}};       // the television camera there and its operator
    for (const auto& c : clumps) for (int i = 0; i < c.n; ++i) {
        float x = 0, y = 0;
        for (int t = 0; t < 40; ++t) {              // half a metre between two people
            const float a = r() * 2 * kPi, q = std::sqrt(r()) * (0.45f + 0.13f * c.n);
            x = std::clamp(c.x + q * std::cos(a) * 0.9f, -44.85f, -42.6f); y = std::clamp(c.y + q * std::sin(a) * 1.05f, 1.2f, 12.1f);
            bool ok = true;
            for (const V3& o : taken) ok = ok && (o.x - x) * (o.x - x) + (o.y - y) * (o.y - y) > (t < 30 ? 0.27f : 0.15f);
            if (ok) break;
        }
        taken.push_back({x, y, 0});
        const float look = std::atan2(-y * 0.7f, 30.f - x) + r.in(-0.45f, 0.45f);
        Kit k = teams[c.team];
        if (r() < 0.22f) k = teams[r.pick(10)];           // guests
        k.upper = k.upper * r.in(0.8f, 1.1f);
        const float who = r();
        const char* clip = calm[nCalm++ % 12];
        const bool chat = std::strcmp(clip, "talk1") == 0 || r() < 0.18f;
        const float yaw = chat ? std::atan2(c.y - y, c.x - x) + r.in(-0.3f, 0.3f) : look;
        if (chat) clip = r() < 0.5f ? "talk1" : r() < 0.5f ? "talk2" : "listen";
        Person* p;
        if (who < 0.50f) p = &add(track[nTrack++ % 10], clip, x, y, fz, yaw, &k, 0.95f, 0.9f);
        else if (who < 0.80f) { if (r() < 0.6f) k.lower = r() < 0.5f ? k.upper : kBlack; p = &add(gym[nGym++ % 9], clip, x, y, fz, yaw, &k, 0.95f, 0.85f); }
        else p = &add(staff[nStaff++ % 8], clip, x, y, fz, yaw, nullptr, 0, 0);
        if (r() < 0.75f) cheers(*p, r() < 0.45f ? "up1" : r() < 0.6f ? "clap1" : "clap2", r.in(0.08f, 0.8f));
    }
    // two photographers low in front of them, one standing
    MeshBuilder b;
    auto photographer = [&](const char* who, const char* clip, float x, float y, float yaw, const Kit* kit) {
        Person& p = add(who, clip, x, y, fz, yaw, kit, 0.9f, 0.6f);
        p.fps = 6;
        // the camera in his hands: where the clip holds them
        const int f = int(p.phase) % p.frames;
        auto hand = [&](int bone) {
            const float* m = bones_.data() + (size_t(p.row + f) * kRowTexels + bone * 3) * 4;
            const Mat34 inv = d.avatars[p.avatar].inv[bone];       // joint in the bind pose = -R^T t of the inverse
            float j[3];
            for (int k = 0; k < 3; ++k) j[k] = -(inv.m[k] * inv.m[3] + inv.m[4 + k] * inv.m[7] + inv.m[8 + k] * inv.m[11]);
            return V3{m[0] * j[0] + m[1] * j[1] + m[2] * j[2] + m[3], m[4] * j[0] + m[5] * j[1] + m[6] * j[2] + m[7], m[8] * j[0] + m[9] * j[1] + m[10] * j[2] + m[11]};
        };
        const V3 l = hand(bHandL), rr = hand(bHandR), m = (l + rr) * 0.5f;
        const float cy = std::cos(p.yaw), sy = std::sin(p.yaw);
        const V3 dir{cy, sy, 0}, c = V3{x + (cy * m.x - sy * m.y) * p.scale, y + (sy * m.x + cy * m.y) * p.scale, fz + (m.z + 0.05f) * p.scale} + dir * 0.06f;
        const V3 k = srgb(0.05f, 0.05f, 0.055f);
        addBox(b, c, dir, 0.075f, 0.145f, 0.10f, k); addBox(b, c + V3{0, 0, 0.06f}, dir, 0.06f, 0.06f, 0.04f, k);
        addCylinder(b, c + dir * 0.03f, c + dir * 0.24f, 0.038f, 0.047f, srgb(0.10f, 0.10f, 0.11f), 12);
    };
    const Kit vest{srgb(0.05f, 0.05f, 0.06f), srgb(0.12f, 0.12f, 0.14f)}, vest2{srgb(0.55f, 0.57f, 0.60f), srgb(0.10f, 0.12f, 0.18f)};
    photographer("male-adult-11", "m-crouchphoto", -42.5f, 4.6f, -0.10f, &vest);
    photographer("male-adult-06", "m-crouchphoto", -42.6f, 8.1f, -0.15f, &vest2);
    photographer("female-adult-08", "photo", -42.4f, 11.4f, -0.2f, &vest);
    // television cameras with their operators: end of the hall, behind the mat, and the far side
    auto television = [&](float x, float y, float yaw, const char* who, const Kit* kit) {
        const V3 dir{std::cos(yaw), std::sin(yaw), 0};
        addTvCamera(b, {x, y, fz}, dir);
        add(who, "note", x - dir.x * 0.62f, y - dir.y * 0.62f, fz, yaw, kit, 0.9f, 0.7f);
    };
    auto operates = [&](float x, float y, float yaw, const char* who, const Kit* kit) {     // at one of the hall's cameras
        add(who, "note", x - std::cos(yaw) * 0.72f, y - std::sin(yaw) * 0.72f, fz, yaw, kit, 0.9f, 0.7f);
    };
    operates(-43.3f, 6.4f, -0.15f, "male-adult-18", &vest);
    operates(-43.4f, -4.0f, 0.12f, "male-adult-04", &vest);
    operates(8.4f, -9.6f, 2.4f, "male-adult-11", &vest);
    television(-20.0f, -11.3f, 1.35f, "male-adult-16", &vest2);
    // a few on the edge of the stage behind everybody
    static const char* onStage[] = {"business-male-03", "male-adult-20", "female-adult-14", "male-adult-08", "female-adult-13", "business-male-06"};
    static const float stageY[] = {2.9f, 5.0f, 5.7f, 8.8f, 9.4f, 11.0f};
    for (int i = 0; i < 6; ++i) add(onStage[i], calm[i * 5 % 12], -45.75f + 0.25f * (i % 2), stageY[i], fz + 0.3f, r.in(-0.4f, 0.1f), i % 2 ? &teams[(i * 3) % 10] : nullptr, 0.95f, 0.9f);
    // coaches at the start and by the mat, officials on the far side between the apparatus
    const Kit coachR{kRed, kBlack}, coachB{kRoyal, kNavy}, coachN{kNavy, kNavy}, coachG{kGreen, kBlack}, coachW{kWhite, kBlack};
    cheers(add("male-adult-10", "hips", -40.9f, 8.0f, fz, -1.0f, &coachR, 0.95f, 0.9f), "clap2", 0.15f);
    cheers(add("female-adult-12", "listen", -40.3f, 8.6f, fz, -1.2f, &coachR, 0.95f, 0.9f), "up1", 0.35f);
    cheers(add("male-adult-17", "fold", 4.3f, -8.6f, fz, 2.0f, &coachB, 0.95f, 0.9f), "up1", 0.2f);
    cheers(add("male-adult-06", "clap1", 5.0f, -9.1f, fz, 2.0f, &coachB, 0.95f, 0.9f), "clap2", 0.1f);
    add("business-male-02", "fold", -26.6f, -11.0f, fz, kPi / 2 - 0.15f, nullptr, 0, 0);
    add("business-female-01", "talk2", -25.9f, -11.3f, fz, kPi / 2 + 0.7f, nullptr, 0, 0);
    add("business-male-05", "idle2", -15.2f, -11.1f, fz, kPi / 2 + 0.1f, nullptr, 0, 0);
    add("male-adult-08", "hips", -11.0f, -11.2f, fz, kPi / 2, &coachN, 0.9f, 0.8f);
    add("female-adult-14", "note", -10.3f, -11.0f, fz, kPi / 2 + 0.3f, &coachN, 0.9f, 0.8f);
    add("business-male-06", "wait1", -32.8f, -11.2f, fz, kPi / 2 - 0.3f, nullptr, 0, 0);
    add("male-adult-04", "fold", -33.7f, -11.0f, fz, kPi / 2 - 0.4f, &coachG, 0.95f, 0.9f);
    add("sports-female-02", "look", -34.3f, -11.4f, fz, kPi / 2 - 0.2f, &coachG, 0.95f, 0.9f);
    // athletes on the chairs by the mat
    add("sports-male-04", "sit1", 5.2f, -11.4f, fz, kPi / 2 + 0.25f, &coachR, 0.95f, 0.f);
    add("sports-female-02", "sit3", 5.82f, -11.4f, fz, kPi / 2 + 0.1f, &coachB, 0.95f, 0.9f);
    add("male-adult-10", "sitfold", 7.06f, -11.4f, fz, kPi / 2 + 0.4f, &coachW, 0.95f, 0.9f);
    // the judges' panel
    static const char* judge[kJudges] = {"business-female-04", "business-male-03", "business-female-01", "business-male-05", "business-male-02"};
    for (int i = 0; i < kJudges; ++i) {
        Person& p = add(judge[i], i % 2 ? "table2" : "table1", kJudgeX[i], kJudgeY - 0.02f, kDaisZ, kPi / 2 + r.in(-0.12f, 0.12f), nullptr, 0, 0);
        p.shadow = false; p.scale = 1;
    }
    at_->pieces.push_back({b.build(), MatPlain, 0.5f});
}

namespace {
struct StandInst { float pos[4], who[4], upper[4], lower[4], misc[4]; };
struct FlagInst { float pos[4], who[4], a[4], b[4], c[4]; };
}

// The strip a spectator is drawn on and the cloth of a flag: the same in every venue.
void Crowd::makeStandShapes() {
    glBindVertexArray(0);
    std::vector<float> q;                         // strip of four pieces, so that the body can bend
    for (int i = 0; i <= 4; ++i) for (int s = 0; s < 2; ++s) { q.push_back(float(s)); q.push_back(i / 4.f); }
    glGenBuffers(1, &standQuad_);
    glBindBuffer(GL_ARRAY_BUFFER, standQuad_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(q.size() * 4), q.data(), GL_STATIC_DRAW);
    std::vector<float> g;
    std::vector<uint16_t> gi;
    const int nx = 12, ny = 4;
    for (int y = 0; y <= ny; ++y) for (int x = 0; x <= nx; ++x) { g.push_back(float(x) / nx); g.push_back(float(y) / ny); g.push_back(0); }
    for (int y = 0; y < ny; ++y) for (int x = 0; x < nx; ++x) { const int a = y * (nx + 1) + x; for (int k : {a, a + 1, a + nx + 2, a, a + nx + 2, a + nx + 1}) gi.push_back(uint16_t(k)); }
    const uint16_t pb = uint16_t(g.size() / 3);
    for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x) { g.push_back(float(x)); g.push_back(float(y)); g.push_back(1); }
    for (int k : {0, 1, 3, 0, 3, 2}) gi.push_back(uint16_t(pb + k));
    glGenBuffers(1, &flagGrid_);
    glBindBuffer(GL_ARRAY_BUFFER, flagGrid_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(g.size() * 4), g.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &flagEbo_);
    glBindBuffer(GL_ARRAY_BUFFER, flagEbo_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(gi.size() * 2), gi.data(), GL_STATIC_DRAW);
    flagIndices_ = int(gi.size());
}

void Crowd::placeStands(int venue) {
    at_ = &places_[venue];
    Rng r(77u + 131u * unsigned(kWorlds - venue));
    const auto& d = *data_;
    std::vector<StandInst> v;
    std::vector<FlagInst> fl;
    // everyday clothes: mostly dark and grey, some denim, white and colour
    auto wear = [&]() -> V3 {
        const float p = r();
        V3 c;
        if (p < 0.27f) c = mixV(kBlack, srgb(0.22f, 0.22f, 0.24f), r());
        else if (p < 0.42f) c = mixV(srgb(0.30f, 0.31f, 0.33f), srgb(0.62f, 0.62f, 0.63f), r());
        else if (p < 0.55f) c = mixV(srgb(0.70f, 0.69f, 0.67f), srgb(0.90f, 0.90f, 0.89f), r());
        else if (p < 0.70f) c = mixV(kNavy, srgb(0.25f, 0.34f, 0.50f), r());
        else if (p < 0.78f) c = mixV(srgb(0.52f, 0.44f, 0.34f), srgb(0.30f, 0.24f, 0.19f), r());
        else if (p < 0.86f) c = mixV(srgb(0.62f, 0.12f, 0.13f), srgb(0.38f, 0.08f, 0.12f), r());
        else if (p < 0.91f) c = mixV(srgb(0.20f, 0.33f, 0.26f), srgb(0.35f, 0.38f, 0.24f), r());
        else if (p < 0.95f) c = mixV(srgb(0.25f, 0.42f, 0.70f), srgb(0.50f, 0.68f, 0.82f), r());
        else if (p < 0.975f) c = mixV(srgb(0.85f, 0.62f, 0.20f), srgb(0.80f, 0.40f, 0.18f), r());
        else c = mixV(srgb(0.72f, 0.40f, 0.52f), srgb(0.45f, 0.30f, 0.50f), r());
        const float g = dot(c, V3{0.21f, 0.72f, 0.07f});
        return mixV(c, V3{g, g, g}, 0.25f) * 0.85f;
    };
    auto trousers = [&]() -> V3 { const float p = r(); return p < 0.45f ? mixV(srgb(0.12f, 0.16f, 0.25f), srgb(0.30f, 0.38f, 0.50f), r()) : p < 0.85f ? mixV(kBlack, srgb(0.2f, 0.2f, 0.22f), r()) : srgb(0.48f, 0.43f, 0.36f); };
    // supporters of one country sit together
    struct Block { int side; float x, w; int row, rows; V3 a, b; int kind; V3 f0, f1, f2; };
    const V3 W = kWhite;
    static const Block blocks[] = {
        {-1, -4.5f, 5.0f, 1, 5, kRed, W, 2, kRed, W, W}, {-1, -17.0f, 4.5f, 3, 6, kRoyal, W, 0, kRoyal, W, kRed}, {-1, -28.0f, 4.5f, 2, 5, kGreen, W, 0, kGreen, W, kRed},
        {-1, -40.0f, 4.0f, 4, 6, kRed, kYellow, 1, kRed, kYellow, kRed}, {-1, 8.0f, 4.0f, 2, 6, W, kRed, 3, W, kRed, W}, {-1, -12.5f, 3.0f, 8, 5, kSky, kYellow, 1, kRoyal, kYellow, kYellow},
        {1, -6.0f, 5.0f, 2, 6, kRed, W, 1, kRed, W, kRoyal}, {1, -19.0f, 5.0f, 1, 5, kNavy, W, 0, kNavy, W, kRed}, {1, -30.0f, 4.5f, 3, 6, kRed, W, 2, kRed, W, W}, {1, 8.0f, 4.0f, 3, 5, kGreen, kYellow, 1, kGreen, kYellow, kRoyal}};
    // the rows of seats, far ones first: drawn back to front
    struct Row { int side, row; float y, z; std::vector<std::pair<int, float>> seats; };   // number along the row, x
    std::vector<Row> rows;
    const bool arena = venue == kWorlds;
    if (arena) {
        for (int side : {-1, 1}) for (int row = kStandRows - 1; row >= 0; --row) {
            Row q{side, row, seatY(side, row), standRowZ(row), {}};
            int col = 0;
            for (int k = 0; k <= kStandAisles; ++k) for (int i = 0; i < seatsIn(k); ++i, ++col) if (!seatFree(k, i, row)) q.seats.push_back({col, seatX(k, i)});
            rows.push_back(std::move(q));
        }
    } else for (const Bleacher& b : bleachers(venue)) for (int row = b.rows - 1; row >= 0; --row) {
        Row q{b.side, row, b.rowY(row) + float(b.side) * kSeatBack, b.rowZ(row), {}};
        const auto x = b.places();
        for (size_t i = 0; i < x.size(); ++i) q.seats.push_back({int(i), x[i]});
        rows.push_back(std::move(q));
    }
    at_->flashes = arena ? 48 : venue == kNational ? 20 : 0;
    std::vector<int> prev(size_t(kStandRows) * 200, -1);
    const int nCast = int(castStand_.size());
    for (const Row& rw : rows) {
        const int side = rw.side, row = rw.row;
        int lastWho = -1, last2 = -1, party = 0;
        float partyThr = 0;
        for (const auto& seat : rw.seats) {
            const int col = seat.first;
            const float x = seat.second;
            // fuller low and in the middle, thin at the ends of the top rows; families leave gaps
            float full = (arena ? 0.95f : bleachers(venue)[side < 0 || bleachers(venue).size() < 2 ? 0 : 1].full) - 0.012f * row - 0.15f * std::max(0.f, (std::fabs(x + 14.f) - 18.f) / 14.f);
            full -= 0.25f * (std::sin(x * 0.9f + row * 1.7f) * std::sin(x * 0.37f - row * 0.8f) > 0.62f);
            if (r() > full) continue;
            int who = 0;
            for (int t = 0; t < 12; ++t) {
                who = r.pick(nCast);
                const std::string& nm = d.avatars[castStand_[who]].name;
                if (r() < (nm == "female-adult-06" ? 0.8f : nm.find("child") != std::string::npos ? (arena ? 0.5f : 0.f) : 0.f)) continue;   // easy to recognise: rarer
                if (who != lastWho && who != last2 && prev[row * 200 + col] != who && (row + 1 >= kStandRows || (prev[(row + 1) * 200 + col] != who && (col == 0 || prev[(row + 1) * 200 + col - 1] != who) && prev[(row + 1) * 200 + col + 1] != who))) break;
            }
            prev[row * 200 + col] = who; last2 = lastWho; lastWho = who;
            const auto& a = d.avatars[castStand_[who]];
            StandInst s{};
            const float toTrack = std::atan2(-float(side) * 18.f, std::clamp(-8.f - x, -14.f, 14.f) * 0.55f);   // they look at the track's middle
            s.pos[0] = x + r.in(-0.05f, 0.05f); s.pos[1] = rw.y + r.in(-0.05f, 0.05f); s.pos[2] = rw.z;
            s.pos[3] = toTrack + r.in(-0.35f, 0.35f) + (r() < 0.08f ? r.in(-0.7f, 0.7f) : 0.f);
            s.who[0] = float(who); s.who[1] = r.in(0.93f, 1.05f); s.who[2] = r() * 100.f; s.who[3] = r() < 0.5f ? 1.f : 0.f;
            const Block* bl = nullptr;
            if (arena) for (const Block& b : blocks)
                if (b.side == side && row >= b.row && row < b.row + b.rows && std::fabs(x - b.x) < b.w * (0.75f + 0.35f * std::sin(row * 2.1f + b.x)) && r() < 0.78f) bl = &b;
            if (bl) { const V3 c = r() < 0.72f ? bl->a : bl->b; const float g = dot(c, V3{0.21f, 0.72f, 0.07f}); setCol(s.upper, mixV(c, V3{g, g, g}, r.in(0.05f, 0.35f)) * r.in(0.45f, 1.0f), 0.92f); setCol(s.lower, trousers(), r() < 0.5f ? 0.8f : 0.f); }
            else {
                setCol(s.upper, wear(), r() < 0.72f ? 0.9f : 0.f);
                setCol(s.lower, trousers(), r() < 0.6f ? 0.85f : 0.f);
            }
            s.misc[0] = a.grey[0]; s.misc[1] = a.grey[1];
            if (party-- <= 0) { party = 1 + r.pick(4); partyThr = r.in(0.12f, 1.05f); }        // friends get up together
            s.misc[2] = std::clamp(partyThr + r.in(-0.08f, 0.08f) - (bl ? 0.2f : 0.f), 0.05f, 1.2f);
            s.misc[3] = r.in(0.80f, 1.08f);
            v.push_back(s);
            at_->seats.push_back({s.pos[0], s.pos[1], s.pos[2] + 1.05f});
            if (bl && r() < 0.055f) {
                FlagInst f{};
                f.pos[0] = s.pos[0] + 0.2f; f.pos[1] = s.pos[1] - side * 0.25f; f.pos[2] = s.pos[2] + 0.85f; f.pos[3] = (side < 0 ? kPi : 0.f) + (r() < 0.5f ? kPi : 0.f) + r.in(-0.4f, 0.4f);
                f.who[0] = float(bl->kind); f.who[1] = r.in(0.55f, 0.95f); f.who[2] = r();
                setCol(f.a, bl->f0, 1); setCol(f.b, bl->f1, 1); setCol(f.c, bl->f2, 1);
                fl.push_back(f);
            }
        }
    }
    at_->spectators = int(v.size()); at_->flags = int(fl.size());
    glGenVertexArrays(1, &at_->standVao);
    glBindVertexArray(at_->standVao);
    GLuint places, held;
    glGenBuffers(1, &places);
    glBindBuffer(GL_ARRAY_BUFFER, places);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * sizeof(StandInst)), v.data(), GL_STATIC_DRAW);
    for (GLuint i = 0; i < 5; ++i) { glEnableVertexAttribArray(i); glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(StandInst), reinterpret_cast<void*>(size_t(i) * 16)); glVertexAttribDivisor(i, 1); }
    glBindBuffer(GL_ARRAY_BUFFER, standQuad_);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    // flags
    glGenVertexArrays(1, &at_->flagVao);
    glBindVertexArray(at_->flagVao);
    glGenBuffers(1, &held);
    glBindBuffer(GL_ARRAY_BUFFER, held);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(fl.size() * sizeof(FlagInst)), fl.data(), GL_STATIC_DRAW);
    for (GLuint i = 0; i < 5; ++i) { glEnableVertexAttribArray(i); glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(FlagInst), reinterpret_cast<void*>(size_t(i) * 16)); glVertexAttribDivisor(i, 1); }
    glBindBuffer(GL_ARRAY_BUFFER, flagGrid_);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, flagEbo_);
    glBindVertexArray(0);
}

// ---------------------------------------------------------------- pictures of the spectators
void Crowd::bakeImpostors() {
    const int pw = 128, ph = 192, ss = std::getenv("CROWD_QUICK") ? 1 : 2;   // one picture; drawn twice as large first
    const int nCast = int(castStand_.size()), layers = nCast * kPoses * kViews;
    const int bw = pw * ss * kViews, bh = ph * ss * kPoses;
    GLint oldFbo, oldVp[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);
    glGetIntegerv(GL_VIEWPORT, oldVp);
    const GLuint bake = compileProgram(std::string(kSkinCommon) + kBakeVS, kBakeFS), copy = compileProgram(kCopyVS, kCopyFS);
    GLuint big[2], depth, fbo[2], emptyVao;
    glGenTextures(2, big); glGenRenderbuffers(1, &depth); glGenFramebuffers(2, fbo); glGenVertexArrays(1, &emptyVao);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
    for (int i = 0; i < 2; ++i) {
        glBindTexture(GL_TEXTURE_2D, big[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, i ? GL_RGBA8 : GL_SRGB8_ALPHA8, bw, bh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GLenum(GL_COLOR_ATTACHMENT0 + i), GL_TEXTURE_2D, big[i], 0);
    }
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, bw, bh);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    impCol_ = arrayTex(GL_SRGB8_ALPHA8, pw, ph, layers);
    impNrm_ = arrayTex(GL_RGBA8, pw / 2, ph / 2, layers);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
    const auto t0 = std::chrono::steady_clock::now();
    auto lap2 = [&](const char* w) { if (std::getenv("CROWD_STATS")) { glFinish(); std::fprintf(stderr, "  bake %.2f s %s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), w); } };
    int still = 0;
    for (const auto& k : rows_) if (k.first == "still") still = k.second;
    GLuint box, boxV, boxI;
    glGenVertexArrays(1, &box); glGenBuffers(1, &boxV); glGenBuffers(1, &boxI);
    glBindVertexArray(box);
    glBindBuffer(GL_ARRAY_BUFFER, boxV);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_SHORT, GL_FALSE, 0, nullptr);
    static const uint8_t cube[36] = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, boxI);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof cube, cube, GL_STATIC_DRAW);
    static const char* pose[kPoses] = {"sit1", "sitfold", "sitfilm", "sitclap", "sitclap", "clap1", "clap1", "up1", "up2"};
    static const char* alt[kPoses] = {"sit2", "think", "sitfilm", "sitclap", "sitclap", "clap2", "clap2", "up1", "up2"};
    for (int c = 0; c < nCast; ++c) {
        const int av = castStand_[c];
        const auto& a = data_->avatars[av];
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
        glDrawBuffers(2, both);
        glClearColor(0, 0, 0, 0);
        glViewport(0, 0, bw, bh);
        glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glUseProgram(bake);
        bindAt(kUnitA, GL_TEXTURE_2D_ARRAY, texCol_[a.sharp ? 0 : 1], bake, "uCol");
        bindAt(kUnitB, GL_TEXTURE_2D_ARRAY, texMask_[a.sharp ? 0 : 1], bake, "uMask");
        bindAt(kUnitBones, GL_TEXTURE_2D, bonesTex_, bake, "uBones");
        setF(bake, "uLayer", float(layer_[av]));
        glUniform4f(glGetUniformLocation(bake, "uPlain"), 0, 0, 0, 0);
        glBindVertexArray(vao_);
        auto wrist = [&](int row, int bone) {
            const float* m = bones_.data() + (size_t(row) * kRowTexels + bone * 3) * 4;
            const Mat34& i = a.inv[bone];
            V3 j;
            j.x = -(i.m[0] * i.m[3] + i.m[4] * i.m[7] + i.m[8] * i.m[11]); j.y = -(i.m[1] * i.m[3] + i.m[5] * i.m[7] + i.m[9] * i.m[11]); j.z = -(i.m[2] * i.m[3] + i.m[6] * i.m[7] + i.m[10] * i.m[11]);
            return V3{m[0] * j.x + m[1] * j.y + m[2] * j.z + m[3], m[4] * j.x + m[5] * j.y + m[6] * j.z + m[7], m[8] * j.x + m[9] * j.y + m[10] * j.z + m[11]};
        };
        for (int p = 0; p < kPoses; ++p) {
            const std::string clip = c % 2 ? alt[p] : pose[p];
            int n = 1;
            int row = poseRow(av, clip, &n, nullptr);
            if (clip.find("clap") != std::string::npos) {     // hands together and hands apart
                int lo = 0, hi = 0; float dl = 1e9f, dh = -1;
                for (int f = 0; f < n; ++f) {
                    const V3 d = wrist(row + f, bHandL) - wrist(row + f, bHandR);
                    const float e = dot(d, d);
                    if (e < dl) { dl = e; lo = f; }
                    if (e > dh) { dh = e; hi = f; }
                }
                row += (p % 2) == (p < 5) ? lo : hi;
            } else row += (p * 7 + c * 5) % n;
            const bool standing = p >= 5;
            const float W = standing ? kStandW : kSitW, H = standing ? kStandH : kSitH, fwd = standing ? 0.f : kSitFwd;
            setI(bake, "uRow", row);
            for (int v = 0; v < kViews; ++v) {
                const float th = (v - kViews / 2) * kViewStep;
                const V3 to{std::cos(th), std::sin(th), 0}, right{-to.y, to.x, 0};
                setV3(bake, "uTo", to); setV3(bake, "uRight", right);
                glUniform4f(glGetUniformLocation(bake, "uRect"), right.x * fwd, kPicZ0, W, H);
                glViewport(v * pw * ss, p * ph * ss, pw * ss, ph * ss);
                glDrawElements(GL_TRIANGLES, lod_[0][av].count, GL_UNSIGNED_INT, reinterpret_cast<void*>(size_t(lod_[0][av].first) * 4));
                if (p != 2) continue;
                // the telephone he films with
                const V3 c = (wrist(row, bHandL) + wrist(row, bHandR)) * 0.5f + V3{0.07f, 0, 0.055f};
                glUniform4f(glGetUniformLocation(bake, "uPlain"), 0.012f, 0.012f, 0.014f, 1);
                setI(bake, "uRow", still);
                glBindVertexArray(box);
                glVertexAttrib4f(4, 1, 0, 0, 0); glVertexAttribI4ui(3, 0, 0, 0, 0);
                glVertexAttrib2f(2, 0, 0); glVertexAttrib3f(1, 1, 0, 0);
                std::vector<int16_t> q;
                const float h[3] = {0.005f, 0.078f, 0.038f};
                for (int k = 0; k < 8; ++k) for (int m = 0; m < 4; ++m) q.push_back(m == 3 ? int16_t(0) : int16_t((((k >> m) & 1 ? 1 : -1) * h[m] + (m == 0 ? c.x : m == 1 ? c.y : c.z)) * 1e4f));
                glBindBuffer(GL_ARRAY_BUFFER, boxV);
                glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(q.size() * 2), q.data(), GL_STREAM_DRAW);
                glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_BYTE, nullptr);
                glBindVertexArray(vao_);
                glUniform4f(glGetUniformLocation(bake, "uPlain"), 0, 0, 0, 0);
                setI(bake, "uRow", row);
            }
        }
        if (c == nCast - 1) lap2("avatars drawn");
        // smooth copies into the layers (transparent black outside: premultiplied edges)
        glDisable(GL_DEPTH_TEST);
        glUseProgram(copy);
        glBindVertexArray(emptyVao);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        for (int i = 0; i < 2; ++i) {
            bindAt(kUnitA, GL_TEXTURE_2D, big[i], copy, "uSrc");
            bindAt(kUnitB, GL_TEXTURE_2D, big[0], copy, "uCover");
            setI(copy, "uGrow", i);
            const int w = i ? pw / 2 : pw, h = i ? ph / 2 : ph;
            glViewport(0, 0, w, h);
            glUniform2f(glGetUniformLocation(copy, "uStep"), 0.5f / bw, 0.5f / bh);
            const GLint loc = glGetUniformLocation(copy, "uCell");
            for (int p = 0; p < kPoses; ++p) for (int v = 0; v < kViews; ++v) {
                glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, i ? impNrm_ : impCol_, 0, (c * kPoses + p) * kViews + v);
                glUniform4f(loc, float(v) / kViews, float(p) / kPoses, 1.f / kViews, 1.f / kPoses);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }
        }
    }
    glDisable(GL_FRAMEBUFFER_SRGB);
    lap2("copied");
    for (GLuint t : {impCol_, impNrm_}) { glBindTexture(GL_TEXTURE_2D_ARRAY, t); glGenerateMipmap(GL_TEXTURE_2D_ARRAY); }
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    glDeleteTextures(2, big); glDeleteRenderbuffers(1, &depth); glDeleteFramebuffers(2, fbo); glDeleteVertexArrays(1, &emptyVao);
    glDeleteVertexArrays(1, &box); glDeleteBuffers(1, &boxV); glDeleteBuffers(1, &boxI);
    glDeleteProgram(bake); glDeleteProgram(copy);
    glBindFramebuffer(GL_FRAMEBUFFER, GLuint(oldFbo));
    glViewport(oldVp[0], oldVp[1], oldVp[2], oldVp[3]);
    glEnable(GL_DEPTH_TEST);
}

// ---------------------------------------------------------------- start-up
bool Crowd::init(std::string* err) {
    const auto t0 = std::chrono::steady_clock::now();
    auto lap = [&](const char* what) {
        static const bool on = std::getenv("CROWD_STATS") != nullptr;
        if (on) { glFinish(); std::fprintf(stderr, "crowd start: %.2f s %s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), what); }
    };
    try {
        data_ = std::make_unique<PeopleData>();
        const std::string glb = FIGURE_GLB;
        if (!data_->load(glb.substr(0, glb.find_last_of('/') + 1) + "props/people.bin", err)) return false;
        auto& av = data_->avatars;
        {   // read the pictures on all cores
            std::vector<std::thread> th;
            const unsigned n = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
            for (unsigned k = 0; k < n; ++k) th.emplace_back([&av, k, n] { for (size_t i = k; i < av.size(); i += n) PeopleData::decode(av[i]); });
            for (auto& t : th) t.join();
        }
        lap("file and pictures read");
        const std::string sk = kSkinCommon, common = std::string(kCommon) + kDress;
        prog_ = compileProgram(sk + kFloorVS, common + kFloorFS);
        depthProg_ = compileProgram(sk + kFloorVS, kFloorDepthFS);
        standProg_ = compileProgram(standDefines() + kStandVS, common + kStandFS);
        flashProg_ = compileProgram(kFlashVS, kFlashFS);
        blobProg_ = compileProgram(kBlobVS, kBlobFS);
        flagProg_ = compileProgram(kFlagVS, std::string(kCommon) + kFlagFS);
        propProg_ = compileProgram(kPropVS, std::string(kCommon) + kPropFS);
        propDepthProg_ = compileProgram(kPropVS, kDepthFS);

        // textures: one array for the people of the floor, a smaller one for the stands
        layer_.assign(av.size(), 0);
        int count[2] = {0, 0};
        for (size_t i = 0; i < av.size(); ++i) layer_[i] = count[av[i].sharp ? 0 : 1]++;
        for (int s = 0; s < 2; ++s) {
            const int H = s ? 256 : 512;
            texCol_[s] = arrayTex(GL_SRGB8_ALPHA8, 2 * H, H, count[s]);
            for (size_t i = 0; i < av.size(); ++i) if (av[i].sharp == !s && av[i].w == 2 * H && av[i].h == H) glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer_[i], 2 * H, H, 1, GL_RGBA, GL_UNSIGNED_BYTE, av[i].rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
            texMask_[s] = arrayTex(GL_RG8, H, H / 2, count[s]);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            for (size_t i = 0; i < av.size(); ++i) if (av[i].sharp == !s && av[i].mw == H && av[i].mh == H / 2) glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer_[i], H, H / 2, 1, GL_RGB, GL_UNSIGNED_BYTE, av[i].m.data());
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        }
        lap("textures");
        // meshes: all avatars in one buffer
        std::vector<PeopleVertex> v;
        std::vector<unsigned> idx;
        for (int k = 0; k < 2; ++k) lod_[k].resize(av.size());
        for (size_t i = 0; i < av.size(); ++i) {
            const unsigned base = unsigned(v.size());
            v.insert(v.end(), av[i].v.begin(), av[i].v.end());
            for (int k = 0; k < 2; ++k) {
                lod_[k][i] = {int(idx.size()), int(av[i].ni[k])};
                for (unsigned t = 0; t < av[i].ni[k]; ++t) idx.push_back(base + av[i].f[k][t]);
            }
        }
        glGenVertexArrays(1, &vao_); glGenBuffers(1, &vbo_); glGenBuffers(1, &ebo_); glGenBuffers(1, &inst_);
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * sizeof(PeopleVertex)), v.data(), GL_STATIC_DRAW);
        const GLsizei st = sizeof(PeopleVertex);
        glVertexAttribPointer(0, 4, GL_SHORT, GL_FALSE, st, reinterpret_cast<void*>(offsetof(PeopleVertex, p)));
        glVertexAttribPointer(1, 4, GL_BYTE, GL_TRUE, st, reinterpret_cast<void*>(offsetof(PeopleVertex, n)));
        glVertexAttribPointer(2, 2, GL_UNSIGNED_SHORT, GL_TRUE, st, reinterpret_cast<void*>(offsetof(PeopleVertex, uv)));
        glVertexAttribIPointer(3, 4, GL_UNSIGNED_BYTE, st, reinterpret_cast<void*>(offsetof(PeopleVertex, j)));
        glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, reinterpret_cast<void*>(offsetof(PeopleVertex, w)));
        for (GLuint i = 0; i < 5; ++i) glEnableVertexAttribArray(i);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(idx.size() * 4), idx.data(), GL_STATIC_DRAW);

        for (const char* n : {"female-adult-01", "male-adult-02", "female-adult-08", "male-adult-12", "business-male-07", "female-adult-05", "male-adult-09", "female-adult-13", "male-adult-14", "female-child-01",
                              "male-adult-16", "female-adult-17", "male-adult-04", "female-adult-07", "male-adult-11", "female-adult-04", "female-adult-09", "male-adult-01", "female-adult-15", "male-adult-08",
                              "male-child-01", "female-adult-06", "male-adult-07", "female-adult-03"})
            castStand_.push_back(data_->avatar(n));
        GLint maxLayers = 256;
        glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &maxLayers);
        if (int(castStand_.size()) * kPoses * kViews > maxLayers) castStand_.resize(size_t(maxLayers / (kPoses * kViews)));

        for (int v = 0; v < kVenues; ++v) placeFloor(v);
        static const char* poses[] = {"sit1", "sit2", "sitfold", "think", "sitfilm", "sitclap", "clap1", "clap2", "up1", "up2"};
        for (size_t c = 0; c < castStand_.size(); ++c) for (const char* p : poses) poseRow(castStand_[c], p, nullptr, nullptr);
        {   // one row that moves nothing
            const size_t o = bones_.size();
            rows_.push_back({"still", int(o / (kRowTexels * 4))});
            bones_.resize(o + kRowTexels * 4, 0.f);
            for (int b = 0; b < kBones * 3; ++b) bones_[o + size_t(b) * 4 + b % 3] = 1.f;
        }
        const int texels = int(bones_.size() / 4), h = (texels + kBonesTexW - 1) / kBonesTexW;
        bones_.resize(size_t(h) * kBonesTexW * 4);
        glGenTextures(1, &bonesTex_);
        glBindTexture(GL_TEXTURE_2D, bonesTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, kBonesTexW, h, 0, GL_RGBA, GL_FLOAT, bones_.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        makeStandShapes();
        for (int v = 0; v < kVenues; ++v) placeStands(v);
        at_ = &places_[kWorlds];
        lap("everybody placed");
        bakeImpostors();
        lap("spectators photographed");
        glDeleteTextures(1, &texCol_[1]); glDeleteTextures(1, &texMask_[1]);     // only the pictures needed them
        texCol_[1] = texMask_[1] = 0;
        glGenVertexArrays(1, &flashVao_); glGenBuffers(1, &flashVbo_);
        glBindVertexArray(flashVao_);
        glBindBuffer(GL_ARRAY_BUFFER, flashVbo_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        glVertexAttribDivisor(0, 1);
        glBindVertexArray(0);
        // the file is not needed any more, except for the numbers of the avatars
        for (auto& a : av) { a.rgba = {}; a.m = {}; a.v = {}; a.f[0] = a.f[1] = {}; a.jpg = a.alpha = a.mask = nullptr; }
        data_->clips.clear(); data_->file = {}; bones_ = {};
    } catch (const std::exception& e) {
        if (err) *err = std::string("crowd: ") + e.what();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- drawing
namespace { struct FloorInst { float pos[4], anim[4], upper[4], lower[4], misc[4]; }; }

void Crowd::drawFloor(const FrameCtx* f, const M4& vp, const V3& off, bool depthOnly) {
    // everybody in view, by avatar and level of detail
    std::vector<std::vector<FloorInst>> bin(data_->avatars.size() * 2);
    const float t = f ? float(std::fmod(f->time, 3600.0)) : 0.f, cheer = f ? f->cheer : 0.f;
    std::vector<FloorInst> shadows;
    struct Seen { float dist; int avatar; FloorInst inst; };
    std::vector<Seen> seen;
    for (const Person& p : at_->people) {
        const V3 c = V3{p.x, p.y, p.z + 0.9f} + off;
        float dist = 0;
        if (!depthOnly) {
            const float* m = vp.data();
            const float w = m[3] * c.x + m[7] * c.y + m[11] * c.z + m[15], x = m[0] * c.x + m[4] * c.y + m[8] * c.z + m[12], y = m[1] * c.x + m[5] * c.y + m[9] * c.z + m[13];
            const float rx = 1.2f * std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]), ry = 1.2f * std::sqrt(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]);
            if (w < -1.2f || std::fabs(x) > w + rx + 1.2f || std::fabs(y) > w + ry + 1.2f) continue;
            dist = 3.4f * std::max(w, 0.f) / ry;                 // as seen with a 40 degree lens
        }
        FloorInst i{};
        const bool up = p.cheerRow >= 0 && cheer > p.cheerAt;
        i.pos[0] = p.x; i.pos[1] = p.y; i.pos[2] = p.z; i.pos[3] = p.yaw;
        i.anim[0] = float(up ? p.cheerRow : p.row); i.anim[1] = float(up ? p.cheerFrames : p.frames);
        i.anim[2] = std::fmod(p.phase + t * (up ? p.cheerFps : p.fps), i.anim[1]); i.anim[3] = p.scale;
        std::memcpy(i.upper, p.upper, 16); std::memcpy(i.lower, p.lower, 16);
        i.misc[0] = float(layer_[p.avatar]); i.misc[1] = data_->avatars[p.avatar].grey[0]; i.misc[2] = data_->avatars[p.avatar].grey[1];
        seen.push_back({dist, p.avatar, i});
        if (p.shadow) shadows.push_back(i);
    }
    // the nearest ones in full detail, never more than 36: keeps the frame under 300 000 triangles
    std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.dist < b.dist; });
    const float near = !f || depthOnly ? -1.f : f->quality == 0 ? 5.f : f->quality == 1 ? 9.f : 14.f;
    for (size_t k = 0; k < seen.size(); ++k) bin[size_t(seen[k].avatar) * 2 + (seen[k].dist < near && k < 36 ? 0 : 1)].push_back(seen[k].inst);
    std::vector<FloorInst> all;
    struct Batch { int av, lod, first, n; };
    std::vector<Batch> batches;
    for (size_t b = 0; b < bin.size(); ++b) if (!bin[b].empty()) {
        batches.push_back({int(b / 2), int(b % 2), int(all.size()), int(bin[b].size())});
        all.insert(all.end(), bin[b].begin(), bin[b].end());
    }
    if (all.empty()) return;
    const int shadowFirst = int(all.size());
    if (!depthOnly) all.insert(all.end(), shadows.begin(), shadows.end());
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, inst_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(all.size() * sizeof(FloorInst)), all.data(), GL_STREAM_DRAW);
    auto from = [&](int first) {
        for (GLuint k = 0; k < 5; ++k) {
            glEnableVertexAttribArray(5 + k);
            glVertexAttribPointer(5 + k, 4, GL_FLOAT, GL_FALSE, sizeof(FloorInst), reinterpret_cast<void*>(size_t(first) * sizeof(FloorInst) + k * 16));
            glVertexAttribDivisor(5 + k, 1);
        }
    };
    if (!depthOnly) {
        glUseProgram(blobProg_);
        setM4(blobProg_, "uVP", vp); setV3(blobProg_, "uHallOff", off);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
        from(shadowFirst);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(shadows.size()));
        glDisable(GL_BLEND); glDepthMask(GL_TRUE);
        ++drawCalls; triangles += 2 * int(shadows.size());
    }
    const GLuint prog = depthOnly ? depthProg_ : prog_;
    glUseProgram(prog);
    if (f) f->setLighting(prog);
    setM4(prog, "uVP", vp); setV3(prog, "uHallOff", off);
    bindAt(kUnitA, GL_TEXTURE_2D_ARRAY, texCol_[0], prog, "uCol");
    if (!depthOnly) bindAt(kUnitB, GL_TEXTURE_2D_ARRAY, texMask_[0], prog, "uMask");
    bindAt(kUnitBones, GL_TEXTURE_2D, bonesTex_, prog, "uBones");
    if (!depthOnly) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    for (const Batch& b : batches) {
        from(b.first);
        const Range& r = lod_[b.lod][size_t(b.av)];
        glDrawElementsInstanced(GL_TRIANGLES, r.count, GL_UNSIGNED_INT, reinterpret_cast<void*>(size_t(r.first) * 4), b.n);
        ++drawCalls; triangles += r.count / 3 * b.n;
    }
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
}

void Crowd::draw(const FrameCtx& ctx) {
    FrameCtx f = ctx;
    static const char *testT = std::getenv("CROWD_TIME"), *testC = std::getenv("CROWD_CHEER"), *testQ = std::getenv("CROWD_QUALITY");   // tests
    if (testT) f.time += std::atof(testT);
    if (testC) f.cheer = float(std::atof(testC));
    if (testQ) f.quality = std::atoi(testQ);
    triangles = drawCalls = 0;
    const float t = float(std::fmod(f.time, 3600.0));
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    // cameras
    glUseProgram(propProg_);
    f.setLighting(propProg_);
    setM4(propProg_, "uVP", f.vp); setV3(propProg_, "uHallOff", f.hallOff);
    for (const auto& p : at_->pieces) { p.mesh.draw(); ++drawCalls; triangles += p.mesh.count / 3; }
    // spectators, far rows first, edges blended
    glUseProgram(standProg_);
    f.setLighting(standProg_);
    setM4(standProg_, "uVP", f.vp); setV3(standProg_, "uHallOff", f.hallOff); setV3(standProg_, "uEyePos", f.eye);
    setF(standProg_, "uTime", t); setF(standProg_, "uCheer", f.cheer); setF(standProg_, "uKeep", f.quality == 0 ? 0.6f : 2.f);
    bindAt(kUnitA, GL_TEXTURE_2D_ARRAY, impCol_, standProg_, "uCol");
    bindAt(kUnitB, GL_TEXTURE_2D_ARRAY, impNrm_, standProg_, "uNrm");
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(at_->standVao);
    // colour from the far rows to the near ones without depth, so that soft edges never cut a
    // neighbour; then their depth, for what the picture still gets (haze, depth of field)
    setI(standProg_, "uDepthOnly", 0);
    glDepthMask(GL_FALSE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 10, at_->spectators);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    setI(standProg_, "uDepthOnly", 1);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 10, at_->spectators);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    drawCalls += 2; triangles += 16 * at_->spectators;
    if (at_->flags) {
        glUseProgram(flagProg_);
        f.setLighting(flagProg_);
        setM4(flagProg_, "uVP", f.vp); setV3(flagProg_, "uHallOff", f.hallOff); setF(flagProg_, "uTime", t); setF(flagProg_, "uCheer", f.cheer);
        glBindVertexArray(at_->flagVao);
        glDrawElementsInstanced(GL_TRIANGLES, flagIndices_, GL_UNSIGNED_SHORT, nullptr, at_->flags);
        ++drawCalls; triangles += flagIndices_ / 3 * at_->flags;
    }
    drawFloor(&f, f.vp, f.hallOff, false);
    // flashes: each of 48 cameras fires at most once in its own period
    float fl[48 * 4];
    int n = 0;
    for (int k = 0; k < at_->flashes && !at_->seats.empty(); ++k) {
        Rng r(unsigned(k) * 7919u + 13u); r.u(); r.u();
        const float period = r.in(1.1f, 2.3f), ph = t / period + r();
        const unsigned epoch = unsigned(ph);
        Rng q(epoch * 2654435761u ^ (unsigned(k) * 40503u + 977u)); q.u(); q.u(); q.u();
        if (q() > 0.012f + 0.55f * f.cheer) continue;
        const float s = (ph - float(epoch)) * period - q() * (period - 0.15f);
        if (s < 0 || s > 0.13f) continue;
        const V3& p = at_->seats[q.u() % at_->seats.size()];
        fl[n * 4] = p.x; fl[n * 4 + 1] = p.y; fl[n * 4 + 2] = p.z + 0.15f; fl[n * 4 + 3] = std::exp(-s * 26.f) * q.in(0.6f, 1.2f);
        ++n;
    }
    static const bool stats = std::getenv("CROWD_STATS") != nullptr;
    if (stats) for (int k = 0; k < n; ++k) std::fprintf(stderr, "flash at %.1f %.1f %.1f, %.2f\n", fl[k * 4], fl[k * 4 + 1], fl[k * 4 + 2], fl[k * 4 + 3]);
    if (n) {
        glUseProgram(flashProg_);
        setM4(flashProg_, "uVP", f.vp); setV3(flashProg_, "uHallOff", f.hallOff); setV3(flashProg_, "uEyePos", f.eye);
        glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glDepthMask(GL_FALSE);
        glBindVertexArray(flashVao_);
        glBindBuffer(GL_ARRAY_BUFFER, flashVbo_);
        glBufferData(GL_ARRAY_BUFFER, n * 16, fl, GL_STREAM_DRAW);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, n);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
        ++drawCalls; triangles += 2 * n;
    }
    glBindVertexArray(0);
    if (stats) if (const GLenum e = glGetError()) std::fprintf(stderr, "crowd: GL error 0x%x\n", e);
    if (stats) std::fprintf(stderr, "crowd: %d triangles, %d draw calls, %d spectators, %zu on the floor, hall at x %.2f\n", triangles, drawCalls, at_->spectators, at_->people.size(), f.hallOff.x);
}

void Crowd::drawDepth(const M4& vp, const V3& hallOff) {
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(propDepthProg_);
    setM4(propDepthProg_, "uVP", vp); setV3(propDepthProg_, "uHallOff", hallOff);
    for (const auto& p : at_->pieces) p.mesh.draw();
    drawFloor(nullptr, vp, hallOff, true);
    glBindVertexArray(0);
}
