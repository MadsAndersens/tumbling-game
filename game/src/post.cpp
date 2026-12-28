#include "post.hpp"
#include <algorithm>
#include <stdexcept>
#include "env.hpp"

using namespace gfx;

namespace {
const char* kVS = R"GLSL(
out vec2 vUV;
void main() {
    vUV = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(vUV * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
const char* kDepthLib = R"GLSL(
in vec2 vUV;
uniform sampler2D uDepth;
uniform vec2 uNearFar;
float linZ(float d) { float z = d * 2.0 - 1.0; return 2.0 * uNearFar.x * uNearFar.y / (uNearFar.y + uNearFar.x - z * (uNearFar.y - uNearFar.x)); }
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
)GLSL";

// Contact shade from the depth picture: darkens corners, under pads, between seats.
const char* kAO = R"GLSL(
uniform vec2 uTan;                     // tan of the half angles of view
out vec4 o;
vec3 pos(vec2 uv) { float z = linZ(texture(uDepth, uv).r); return vec3((uv * 2.0 - 1.0) * uTan * z, z); }
void main() {
    vec3 P = pos(vUV);
    vec2 px = 1.0 / vec2(textureSize(uDepth, 0));
    if (P.z > 45.0) { o = vec4(1.0, P.z, 0.0, 1.0); return; }
    vec3 r = pos(vUV + vec2(px.x * 2.0, 0)) - P, l = P - pos(vUV - vec2(px.x * 2.0, 0));
    vec3 u = pos(vUV + vec2(0, px.y * 2.0)) - P, d = P - pos(vUV - vec2(0, px.y * 2.0));
    vec3 dx = abs(r.z) < abs(l.z) ? r : l, dy = abs(u.z) < abs(d.z) ? u : d;
    vec3 N = normalize(cross(dx, dy));
    if (dot(N, P) > 0.0) N = -N;
    float R = 0.45;
    vec2 rad = min(R / (P.z * uTan * 2.0), vec2(0.12));
    float a0 = ign(gl_FragCoord.xy) * 6.2832, occ = 0.0;
    for (int i = 0; i < TAPS; ++i) {
        float f = (float(i) + 0.5) / float(TAPS), a = a0 + f * 6.2832 * 3.0;
        vec3 v = pos(vUV + vec2(cos(a), sin(a)) * rad * f) - P;
        float d2 = dot(v, v), n = dot(v, N);
        occ += max(n - 0.015 - 0.0018 * P.z, 0.0) / sqrt(d2 + 1e-4) * clamp(1.0 - d2 / (R * R), 0.0, 1.0);
    }
    o = vec4(clamp(1.0 - occ * 2.4 / float(TAPS), 0.0, 1.0), P.z, 0.0, 1.0);
}
)GLSL";
const char* kAOBlur = R"GLSL(
in vec2 vUV;
uniform sampler2D uSrc;
uniform float uFocus, uMaxCoc;
out vec4 o;
void main() {
    vec2 px = 1.0 / vec2(textureSize(uSrc, 0));
    vec2 c = texture(uSrc, vUV).rg;
    float s = 0.0, w = 0.0;
    for (int y = -2; y < 2; ++y) for (int x = -2; x < 2; ++x) {
        vec2 q = texture(uSrc, vUV + (vec2(x, y) + 0.5) * px).rg;
        float k = max(0.0, 1.0 - abs(q.g - c.g) / (0.03 * c.g + 0.05)) + 1e-3;
        s += q.r * k; w += k;
    }
    o = vec4(s / w, c.g, clamp((abs(c.g - uFocus) - 1.0) / c.g * 1.4, 0.0, 1.0) * uMaxCoc, 1.0);
}
)GLSL";

// Movement of every pixel (uv, with the shutter) and its distance.
const char* kField = R"GLSL(
uniform sampler2D uVel;
uniform mat4 uReproject;
uniform float uShutter;
out vec4 o;
void main() {
    float d = texture(uDepth, vUV).r;
    vec4 f = texture(uVel, vUV), q = uReproject * vec4(vUV * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    o = vec4((f.w > 0.5 ? f.xy : vUV - (q.xy / q.w * 0.5 + 0.5)) * uShutter, linZ(d), 1.0);
}
)GLSL";
// Largest movement per tile, then of the neighbouring tiles.
const char* kVelTile = R"GLSL(
in vec2 vUV;
uniform sampler2D uField;
uniform vec2 uTile;
out vec4 o;
void main() {
    vec2 best = vec2(0.0); float m = 0.0;
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
        vec2 v = texture(uField, vUV + ((vec2(x, y) + 0.5) / 4.0 - 0.5) * uTile).xy;
        float l = dot(v, v); if (l > m) { m = l; best = v; }
    }
    o = vec4(best, 0.0, 1.0);
}
)GLSL";
const char* kVelMax = R"GLSL(
in vec2 vUV;
uniform sampler2D uSrc;
out vec4 o;
void main() {
    vec2 px = 1.0 / vec2(textureSize(uSrc, 0)), best = vec2(0.0); float m = -1.0;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        vec2 v = texture(uSrc, vUV + vec2(x, y) * px).xy; float l = dot(v, v);
        if (l > m) { m = l; best = v; }
    }
    o = vec4(best, 0.0, 1.0);
}
)GLSL";

// Contact shade, then motion blur (McGuire et al. 2012), then a mild depth of field.
const char* kLens = R"GLSL(
in vec2 vUV;
uniform sampler2D uTex, uAO, uField, uVelMax;
uniform float uAOAmount, uFocus, uMaxCoc;
out vec4 o;
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
vec4 lit(vec2 uv) {                    // colour with contact shade, w = blur circle
    vec3 c = texture(uTex, uv).rgb;
    vec3 a = texture(uAO, uv).rgb;
    float glow = smoothstep(1.5, 3.0, max(c.r, max(c.g, c.b)));       // lamps and screens do not get darker
    return vec4(min(c * mix(mix(1.0, a.r, uAOAmount), 1.0, glow), vec3(40.0)), a.b);
}
void main() {
    vec2 size = vec2(textureSize(uTex, 0)), px0 = 1.0 / size;
    vec4 here = lit(vUV);
    vec3 c = here.rgb;
    float j = ign(gl_FragCoord.xy) - 0.5;
    vec2 vm = texture(uVelMax, vUV + (vec2(ign(gl_FragCoord.yx + 7.0), ign(gl_FragCoord.xy + 31.0)) - 0.5) * 0.4 / vec2(textureSize(uVelMax, 0))).xy;
    float lm = length(vm * size);
    if (lm > 1.5) {
        if (lm > size.y * 0.045) { vm *= size.y * 0.045 / lm; lm = size.y * 0.045; }
        vec3 f0 = texture(uField, vUV).xyz;
        vec2 v0 = f0.xy;
        float l0 = max(length(v0 * size), 0.5);
        float w = 1.0 / l0 * 1.5; vec3 sum = c * w;
        // the floor beside a fast foot: floor samples off the floor's own way would wash out thin lines
        float apart = smoothstep(0.1, 0.3, length((vm - v0) * size) / lm);
        for (int i = 0; i < BLUR; ++i) {
            float t = ((float(i) + 0.5 + j) / float(BLUR) - 0.5);       // half before, half after
            // every second sample goes along this pixel's own way (Guertin et al. 2014):
            // the floor next to a fast foot smears with the camera, not with the foot
            bool own = (i & 1) == 1;
            vec2 dir = own ? v0 : vm;
            vec2 uv = vUV + dir * t;
            float dist = abs(t) * (own ? l0 : lm);
            vec3 f = texture(uField, uv).xyz;
            vec2 vs = f.xy * size;
            float l = max(length(vs), 0.5);
            vec2 dn = dir * size / max(length(dir * size), 1e-3);
            float ws = abs(dot(vs / l, dn)), w0 = abs(dot(v0 * size / l0, dn));   // samples that move across this way do not count
            float fg = clamp(1.0 + (f0.z - f.z) / 0.25, 0.0, 1.0), bg = clamp(1.0 + (f.z - f0.z) / 0.25, 0.0, 1.0);
            float k = fg * clamp(1.0 - dist / l, 0.0, 1.0) * ws + bg * clamp(1.0 - dist / l0, 0.0, 1.0) * w0
                    + 2.0 * (1.0 - smoothstep(0.95 * l, 1.05 * l, dist)) * (1.0 - smoothstep(0.95 * l0, 1.05 * l0, dist)) * max(ws, w0);
            if (!own) k *= mix(1.0, smoothstep(0.05, 0.3, length(vs - v0 * size) / lm), apart);
            k /= max(l, 1.0);
            sum += lit(uv).rgb * k; w += k;
        }
        c = sum / w;
    }
    // The blur circle of this very pixel. The nearest of its four neighbours counts, so that an outline keeps its
    // smooth edge; taken from the half-size picture there was a sharp dotted rim of hall round the athlete.
    float r = 0.0;
    if (uMaxCoc > 0.0 && here.w > 0.0) {
        float z = texture(uField, vUV).z;
        z = min(z, min(min(texture(uField, vUV + vec2(px0.x, 0.0)).z, texture(uField, vUV - vec2(px0.x, 0.0)).z),
                       min(texture(uField, vUV + vec2(0.0, px0.y)).z, texture(uField, vUV - vec2(0.0, px0.y)).z)));
        r = clamp((abs(z - uFocus) - 1.0) / z * 1.4, 0.0, 1.0) * uMaxCoc;
    }
    if (r > 0.8) {
        vec3 acc = c; float wsum = 1.0;
        float a0 = ign(gl_FragCoord.xy) * 6.2832 * smoothstep(4.0, 9.0, r);   // a small blur needs no scatter: it only made thin rails dotted
        for (int i = 0; i < DOF; ++i) {
            float a = a0 + float(i) * 2.39996, rr = sqrt((float(i) + 0.5) / float(DOF)) * r;
            vec4 q = lit(vUV + vec2(cos(a), sin(a)) * rr * px0);
            float w = smoothstep(rr - 1.0, rr + 0.5, q.w);   // counts only if its own blur reaches here
            acc += q.rgb * w; wsum += w;
        }
        c = acc / wsum;
    }
    o = vec4(c, 1.0);
}
)GLSL";

const char* kDown = R"GLSL(
in vec2 vUV;
uniform sampler2D uSrc;
uniform float uFirst;
out vec4 o;
vec3 tap(vec2 uv) { vec3 c = min(texture(uSrc, uv).rgb, vec3(24.0)); return uFirst > 0.5 ? c / (1.0 + max(c.r, max(c.g, c.b)) * 0.15) : c; }
void main() {
    vec2 px = 1.0 / vec2(textureSize(uSrc, 0));
    vec3 c = tap(vUV) * 0.25;
    for (int k = 0; k < 4; ++k) {
        vec2 s = vec2(k & 1, k >> 1) * 2.0 - 1.0;
        c += tap(vUV + s * px) * 0.125 + tap(vUV + 1.414 * vec2(s.x + s.y, s.x - s.y) * px) * 0.0625;
    }
    o = vec4(uFirst > 0.5 ? max(c - 1.1, 0.0) + c * 0.05 : c, 1.0);
}
)GLSL";
const char* kUp = R"GLSL(
in vec2 vUV;
uniform sampler2D uSrc;
out vec4 o;
void main() {
    vec2 px = 1.0 / vec2(textureSize(uSrc, 0));
    vec3 c = texture(uSrc, vUV).rgb * 4.0;
    for (int k = 0; k < 4; ++k) {
        vec2 s = vec2(k & 1, k >> 1) * 2.0 - 1.0;
        c += texture(uSrc, vUV + s * px).rgb;
        c += texture(uSrc, vUV + (k < 2 ? vec2(s.x, 0.0) : vec2(0.0, k == 2 ? 1.0 : -1.0)) * px).rgb * 2.0;
    }
    o = vec4(c / 16.0, 1.0);
}
)GLSL";

// Exposure, tone curve, grade: a broadcast camera (clean mids, soft shoulder, true colours).
const char* kFinal = R"GLSL(
in vec2 vUV;
uniform sampler2D uTex, uBloom;
uniform float uExposure, uSharpen;
uniform vec2 uWin;
out vec4 fragColor;
vec3 tone(vec3 c) {                       // keeps hue and saturation up to the shoulder (Khronos PBR neutral)
    float x = min(c.r, min(c.g, c.b));
    float off = x < 0.08 ? x - 6.25 * x * x : 0.04;
    c -= off * 0.6;
    const float start = 0.62, desat = 0.12;
    float peak = max(c.r, max(c.g, c.b));
    if (peak < start) return c;
    float d = 1.0 - start, np = 1.0 - d * d / (peak + d - start);
    c *= np / peak;
    return mix(c, vec3(np), 1.0 - 1.0 / (desat * (peak - np) + 1.0));
}
vec3 grade(vec3 c) {
    c = tone(c * uExposure);
    c = pow(max(c, 0.0), vec3(1.0 / 2.2));
    c = mix(c, c * c * (3.0 - 2.0 * c), 0.22);                       // a little contrast
    return c;
}
void main() {
    vec2 px = 1.0 / vec2(textureSize(uTex, 0));
    vec3 c = texture(uTex, vUV).rgb + texture(uBloom, vUV).rgb * 0.16;
    vec3 g = grade(c);
    // the camera's own edge sharpening, limited so that it draws no halos
    vec3 a = grade(texture(uTex, vUV + vec2(px.x, 0)).rgb), b = grade(texture(uTex, vUV - vec2(px.x, 0)).rgb);
    vec3 d = grade(texture(uTex, vUV + vec2(0, px.y)).rgb), e = grade(texture(uTex, vUV - vec2(0, px.y)).rgb);
    vec3 lo = min(g, min(min(a, b), min(d, e))), hi = max(g, max(max(a, b), max(d, e)));
    g = clamp(g + (g - (a + b + d + e) * 0.25) * uSharpen, lo, hi);
    vec2 v = vUV - 0.5;
    g *= 1.0 - 0.22 * dot(v, v);
    g += (fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) / 200.0;
    fragColor = vec4(g, 1.0);
}
)GLSL";
}  // namespace

Post::Tex Post::make(int w, int h, GLint fmt, bool linear, bool) {
    Tex t; t.w = std::max(1, w); t.h = std::max(1, h);
    glGenTextures(1, &t.tex);
    glBindTexture(GL_TEXTURE_2D, t.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, t.w, t.h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("post fbo incomplete");
    return t;
}
void Post::drop(Tex& t) {
    if (t.fbo) glDeleteFramebuffers(1, &t.fbo);
    if (t.tex) glDeleteTextures(1, &t.tex);
    t = Tex{};
}

void Post::init() {
    glGenVertexArrays(1, &vao_);
    const std::string D = kDepthLib;
    ao_ = compileProgram(kVS, D + kAO, "#define TAPS 8\n");
    aoBlur_ = compileProgram(kVS, kAOBlur);
    field_ = compileProgram(kVS, D + kField);
    velTile_ = compileProgram(kVS, kVelTile);
    velMax_ = compileProgram(kVS, kVelMax);
    lens_[0] = compileProgram(kVS, kLens, "#define BLUR 7\n#define DOF 9\n");
    lens_[1] = compileProgram(kVS, kLens, "#define BLUR 11\n#define DOF 14\n");
    down_ = compileProgram(kVS, kDown);
    up_ = compileProgram(kVS, kUp);
    final_ = compileProgram(kVS, kFinal);
}

void Post::resize(int w, int h) {
    w_ = w; h_ = h;
    for (Tex* t : {&vel_, &tileA_, &tileB_, &fieldT_, &aoA_, &aoB_, &lensT_}) drop(*t);
    for (auto& b : bloom_) drop(b);
    if (velDepth_) glDeleteRenderbuffers(1, &velDepth_);
    vel_ = make(w, h, GL_RGBA16F, false);
    glGenRenderbuffers(1, &velDepth_);
    glBindRenderbuffer(GL_RENDERBUFFER, velDepth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, vel_.w, vel_.h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, velDepth_);
    fieldT_ = make(w, h, GL_RGBA16F, false);
    const int tile = std::max(8, int(h * 0.024f));
    tileA_ = make((w + tile - 1) / tile, (h + tile - 1) / tile, GL_RGBA16F, false);
    tileB_ = make(tileA_.w, tileA_.h, GL_RGBA16F, false);
    aoA_ = make(w / 2, h / 2, GL_RGBA16F, false);
    aoB_ = make(w / 2, h / 2, GL_RGBA16F, true);
    lensT_ = make(w, h, GL_RGBA16F, true);
    for (int k = 0; k < kMips; ++k) bloom_[k] = make(w >> (k + 1), h >> (k + 1), GL_RGBA16F, true);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Post::bind(GLuint prog, int unit, const char* name, GLuint tex) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
    setI(prog, name, unit);
}
void Post::pass(const Tex& t, GLuint) {
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glViewport(0, 0, t.w, t.h);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Post::run(GLuint color, GLuint depth, const PostSettings& s, int w, int h) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBindVertexArray(vao_);
    const float aspect = float(w_) / h_;
    GLuint pic = color;
    if (s.quality > 0) {
        glUseProgram(ao_);
        bind(ao_, 0, "uDepth", depth);
        glUniform2f(glGetUniformLocation(ao_, "uNearFar"), s.znear, s.zfar);
        glUniform2f(glGetUniformLocation(ao_, "uTan"), std::tan(s.fovy / 2) * aspect, std::tan(s.fovy / 2));
        pass(aoA_, ao_);
        glUseProgram(aoBlur_);
        bind(aoBlur_, 0, "uSrc", aoA_.tex);
        setF(aoBlur_, "uFocus", s.focus);
        setF(aoBlur_, "uMaxCoc", s.dof * h_ / 190.f);
        pass(aoB_, aoBlur_);

        glUseProgram(field_);
        bind(field_, 0, "uDepth", depth);
        bind(field_, 1, "uVel", vel_.tex);
        glUniform2f(glGetUniformLocation(field_, "uNearFar"), s.znear, s.zfar);
        setM4(field_, "uReproject", s.reproject);
        setF(field_, "uShutter", s.shutter);
        pass(fieldT_, field_);
        glUseProgram(velTile_);
        bind(velTile_, 0, "uField", fieldT_.tex);
        glUniform2f(glGetUniformLocation(velTile_, "uTile"), 1.f / tileA_.w, 1.f / tileA_.h);
        pass(tileA_, velTile_);
        glUseProgram(velMax_);
        bind(velMax_, 0, "uSrc", tileA_.tex);
        pass(tileB_, velMax_);

        const GLuint lens = lens_[s.quality > 1];
        glUseProgram(lens);
        bind(lens, 0, "uTex", color);
        bind(lens, 1, "uAO", aoB_.tex);
        bind(lens, 2, "uField", fieldT_.tex);
        bind(lens, 3, "uVelMax", tileB_.tex);
        setF(lens, "uAOAmount", 0.75f);
        setF(lens, "uFocus", s.focus);
        setF(lens, "uMaxCoc", s.dof * h_ / 190.f);
        pass(lensT_, lens);
        pic = lensT_.tex;
    }
    glUseProgram(down_);
    for (int k = 0; k < kMips; ++k) {
        bind(down_, 0, "uSrc", k ? bloom_[k - 1].tex : pic);
        setF(down_, "uFirst", k ? 0.f : 1.f);
        pass(bloom_[k], down_);
    }
    glUseProgram(up_);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    for (int k = kMips - 1; k > 0; --k) {
        bind(up_, 0, "uSrc", bloom_[k].tex);
        pass(bloom_[k - 1], up_);
    }
    glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, w, h);
    glUseProgram(final_);
    bind(final_, 0, "uTex", pic);
    bind(final_, 1, "uBloom", bloom_[0].tex);
    setF(final_, "uExposure", s.exposure);
    setF(final_, "uSharpen", 0.55f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glActiveTexture(GL_TEXTURE0);
}
