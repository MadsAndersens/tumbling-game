#include "scene.hpp"
#include "equipment.hpp"
#include "hall.hpp"
#include "hall_kit.hpp"
#include "platform.hpp"
#include "shaders.hpp"
#include "style.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace gfx;

gfx::V3 srgb(float r, float g, float b) { auto f = [](float c) { return std::pow(c, 2.2f); }; return {f(r), f(g), f(b)}; }

void setM4(GLuint p, const char* n, const M4& m) { glUniformMatrix4fv(glGetUniformLocation(p, n), 1, GL_FALSE, m.data()); }
void setV3(GLuint p, const char* n, const V3& v) { glUniform3f(glGetUniformLocation(p, n), v.x, v.y, v.z); }
void setF(GLuint p, const char* n, float v) { glUniform1f(glGetUniformLocation(p, n), v); }
void setI(GLuint p, const char* n, int v) { glUniform1i(glGetUniformLocation(p, n), v); }

namespace {
V3 toV3(const tumble::Vec3& v) { return {float(v.x), float(v.y), float(v.z)}; }

GLuint makeWearTexture(GLuint noise);

// Hall shadow map -> mean of exp(-rate * height) round every point, so that one look tells how much stands close by and how high it is.
constexpr float kHallDepth = 13.f;                         // of the hall's shadow map (m)
constexpr int kSoftW = 1024, kSoftH = 452;                 // 68 x 30 m: 6.6 cm each
// (the rate per metre is a [GUESS])
const char* const kSoftDefs = "#define SOFT_RATE 0.85\n#define SOFT_RANGE 13.0\n";
const char* const kSoftVS = R"GLSL(
out vec2 vUV;
void main() { vUV = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); gl_Position = vec4(vUV * 2.0 - 1.0, 0.0, 1.0); }
)GLSL";
const char* const kSoftFS = R"GLSL(
in vec2 vUV;
uniform sampler2D uSrc;
uniform vec2 uStep;        // 0: first pass, from depths
uniform vec2 uCell;
out vec4 o;
void main() {
    float s = 0.0, w = 0.0;
    if (uStep == vec2(0.0)) {
        for (int y = 0; y < 9; ++y) for (int x = 0; x < 4; ++x) {
            float d = texture(uSrc, vUV + ((vec2(x, y) + 0.5) / vec2(4.0, 9.0) - 0.5) * uCell).r;
            s += exp(-SOFT_RATE * max(SOFT_RANGE * (1.0 - d), 0.7));        // nothing lies below the floor
        }
        w = 36.0;
    } else for (int i = -14; i <= 14; ++i) {
        float k = exp(-float(i * i) / 72.0);                                // 0.4 m [GUESS]
        s += k * texture(uSrc, vUV + uStep * float(i)).r; w += k;
    }
    o = vec4(s / w);
}
)GLSL";
}  // namespace

bool Renderer::init(std::string* err) {
    try {
        litProg_ = compileProgram(kLitVS, std::string(kCommon) + kLitFS, kSoftDefs);
        beamProg_ = compileProgram(kLitVS, kBeamFS);
        softProg_ = compileProgram(kSoftVS, kSoftFS, kSoftDefs);
        shadowSkinProg_ = compileProgram(std::string(kDrape) + kShadowSkinVS, kShadowFS);
        velProg_ = compileProgram(std::string(kDrape) + kVelSkinVS, kVelFS);
        hallDepthProg_ = compileProgram(kLitVS, kShadowFS);
        post_.init();
    } catch (const std::exception& e) {
        if (err) *err = e.what();
        return false;
    }
    if (!loadFigure(look_.body, err)) return false;
    makeShadowMaps();
    hallShadow_ = makeShadowTarget(4096);
    noise_ = makeNoise();
    wear_ = makeWearTexture(noise_);
    glGenTextures(1, &white_);      // stands in where a piece has no picture (drivers complain about none)
    glBindTexture(GL_TEXTURE_2D, white_);
    const unsigned char one[4] = {255, 255, 255, 255};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, one);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    if (const char* q = std::getenv("TUMBLE_QUALITY")) quality_ = std::clamp(std::atoi(q), 0, 2);
    if (!setLook(look_, err)) return false;
    return crowd_.init(err);      // then setVenue()
}

void Renderer::setVenue(int v) {
    v = std::clamp(v, 0, kVenues - 1);
    if (v == venue_) return;
    if (venue_ < kVenues) { rooms_[venue_].envTex = envTex_; std::copy(sh_, sh_ + 9, rooms_[venue_].sh); }
    venue_ = v;
    Room& r = rooms_[v];
    if (r.pieces.empty()) {
        const auto t0 = std::chrono::steady_clock::now();
        buildVenue(v, r.pieces);
        if (std::getenv("TUMBLE_HALL_INFO")) std::fprintf(stderr, "%s built in %.0f ms\n", venueLook(v).name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    }
    envTex_ = r.envTex;           // 0: drawProbe() makes it with the next frame
    std::copy(r.sh, r.sh + 9, sh_);
    crowd_.setVenue(v);
    buildEnvironment();           // its colours; the hall's shadows are drawn again
    havePrev_ = false;
}

bool Renderer::loadFigure(int body, std::string* err) {
    const char* glb = std::getenv("TUMBLE_FIGURE_GLB");   // test another figure
    const std::string looks = platform::figureFile("looks");
    const std::string path = glb ? glb : body ? looks + "/woman.glb" : platform::figureFile("gymnast.glb");
    FigureMesh next;
    if (!next.load(path, err)) return false;
    figure_.unload();
    figure_ = std::move(next);
    wardrobe_.forget();
    // which figure this is (stale copies of the glb have shown an old model)
    std::string names;
    for (const auto& pt : figure_.parts) names += (names.empty() ? "" : ",") + pt.name;
    long bytes = 0;
    if (FILE* f = std::fopen(path.c_str(), "rb")) { std::fseek(f, 0, SEEK_END); bytes = std::ftell(f); std::fclose(f); }
    std::fprintf(stderr, "figure: %s (%.1f MB, %zu parts: %s)\n", path.c_str(), bytes / 1048576.0, figure_.parts.size(), names.c_str());
    std::string why;
    const std::string fix = !glb && body ? looks + "/woman_shoulders.bin" : path.substr(0, path.find_last_of("/\\") + 1) + "shoulder_correction.bin";
    if (!shoulderFix_.load(fix, figure_, &why)) std::fprintf(stderr, "no shoulder correction: %s\n", why.c_str());
    loadedBody_ = body;
    bind_ = tumble_figure::bindFrames(body_);
    if (body) bind_ = tumble_figure::womanBind(bind_);
    return true;
}

bool Renderer::setLook(const Look& look, std::string* err) {
    if (skinProg_ && look == look_) return true;
    Look l = look;
    tumbler::repair(l);
    if (l.body != loadedBody_ && !loadFigure(l.body, err)) return false;
    // the team kit on the standard man is the glb as it is
    const bool plain = l == Look{} && !std::getenv("TUMBLE_DRESS");
    if (!(plain && !dressed_) && !wardrobe_.dress(figure_, shoulderFix_, l, platform::figureFile("looks"), err)) return false;
    dressed_ |= !plain;
    // cut-outs keep the GPU from skipping hidden pixels: only when a part needs them
    bool cut = false;
    for (const auto& pt : figure_.parts) cut |= pt.alphaCutoff >= 0 && !pt.hidden;
    GLuint& prog = skinProgs_[cut];
    try { if (!prog) prog = compileProgram(std::string(kDrape) + kSkinVS, std::string(kCommon) + kDrape + kSkinFS, cut ? "#define CUTOUT\n" : ""); }
    catch (const std::exception& e) { if (err) *err = e.what(); return false; }
    skinProg_ = prog;
    look_ = l;
    // painted hair gets depth; not a woman's, which is drawn back tight
    fur_.shave();
    const FigurePart *own = nullptr, *head = nullptr;
    bool strands = false;
    for (const auto& pt : figure_.parts) {
        if (pt.name == "body") own = &pt;
        if (pt.name == "head") head = &pt;
        strands |= pt.name == "strands";
    }
    if (!l.body && !strands && own) {
        if (head) fur_.grow(*head, head->texMask, false);
        else fur_.grow(*own, wardrobe_.hairMask(l.body, platform::figureFile("looks")), true);
        try { if (!furProg_) furProg_ = compileProgram(std::string(kDrape) + kSkinVS, std::string(kCommon) + kDrape + kSkinFS, "#define FUR\n"); }
        catch (const std::exception& e) { if (err) *err = e.what(); return false; }
    }
    return true;
}

namespace {
// Tiling noise picture for carpets and vinyl: r fibres, g clouds, b weave, a coarse clouds.
GLuint makeNoiseTexture() {
    const int N = 512;
    std::vector<unsigned char> px(size_t(N) * N * 4);
    auto h = [](int x, int y, int k) {
        unsigned v = unsigned(x) * 374761393u + unsigned(y) * 668265263u + unsigned(k) * 2147483647u;
        v = (v ^ (v >> 13)) * 1274126177u;
        return float((v ^ (v >> 16)) & 0xffff) / 65535.f;
    };
    auto noise = [&](float x, float y, int per, int k) {     // value noise, repeats after per cells
        const int xi = int(std::floor(x)), yi = int(std::floor(y));
        float fx = x - xi, fy = y - yi;
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        auto m = [&](int a) { return ((a % per) + per) % per; };
        const float a = h(m(xi), m(yi), k), b = h(m(xi + 1), m(yi), k), c = h(m(xi), m(yi + 1), k), d = h(m(xi + 1), m(yi + 1), k);
        return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
    };
    auto fbm = [&](float u, float v, int per, int oct, int k) {
        float sum = 0, w = 0.5f, tot = 0;
        for (int o = 0; o < oct; ++o, per *= 2, w *= 0.5f) { sum += w * noise(u * per, v * per, per, k + o); tot += w; }
        return sum / tot;
    };
    for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) {
        const float u = float(x) / N, v = float(y) / N;
        const float c[4] = {0.55f * fbm(u, v, 128, 2, 1) + 0.45f * h(x, y, 9), fbm(u, v, 6, 6, 20),
                            0.5f + 0.5f * std::sin(u * 6.28318f * 64) * std::sin(v * 6.28318f * 64), fbm(u, v, 5, 3, 40)};
        for (int k = 0; k < 4; ++k) px[(size_t(y) * N + x) * 4 + k] = (unsigned char)std::clamp(int(c[k] * 255.f + 0.5f), 0, 255);
    }
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, N, N, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameterf(GL_TEXTURE_2D, 0x84FE /* anisotropy */, 8.f);
    while (glGetError() != GL_NO_ERROR) {}
    return t;
}
// What years of use do to mats and carpet, from the noise clouds, painted once because the shader would need some
// ten looks at them: rg how the cover tips at its creases, b how deep they are, a rubbed patches and drawn-out scuffs.
GLuint makeWearTexture(GLuint noise) {
    const int N = 1024, M = 512;
    std::vector<unsigned char> cloud(size_t(M) * M * 4), px(size_t(N) * N * 4);
    glBindTexture(GL_TEXTURE_2D, noise);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, cloud.data());
    auto at = [&](float u, float v, int k) {      // u, v in repeats of the cloud
        const float x = u * M, y = v * M;
        const int xi = int(std::floor(x)), yi = int(std::floor(y));
        const float fx = x - xi, fy = y - yi;
        auto c = [&](int a, int b) { return cloud[(size_t(b & (M - 1)) * M + size_t(a & (M - 1))) * 4 + k] / 255.f; };
        return (c(xi, yi) * (1 - fx) + c(xi + 1, yi) * fx) * (1 - fy) + (c(xi, yi + 1) * (1 - fx) + c(xi + 1, yi + 1) * fx) * fy;
    };
    auto step = [](float a, float b, float x) { x = std::clamp((x - a) / (b - a), 0.f, 1.f); return x * x * (3 - 2 * x); };
    std::vector<float> deep(size_t(N) * N);
    for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) {
        const float u = float(x) / N, v = float(y) / N;      // whole repeats only, so that it tiles
        const float cloudy = at(2 * u + 0.12f * at(u, v, 1), 2 * v + 0.12f * at(u, v, 3), 1);
        deep[size_t(y) * N + x] = 1.f - step(0.f, 0.045f, std::fabs(cloudy - 0.5f));
        const float rub = step(0.52f, 0.68f, at(3 * u + 0.21f, 19 * v + 0.21f, 1)) * step(0.44f, 0.66f, at(8 * u + 0.63f, 6 * v + 0.63f, 1));
        px[(size_t(y) * N + x) * 4 + 3] = (unsigned char)(rub * 255.f + 0.5f);
    }
    for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) {
        auto d = [&](int a, int b) { return deep[size_t(b & (N - 1)) * N + size_t(a & (N - 1))]; };
        unsigned char* o = &px[(size_t(y) * N + x) * 4];
        o[0] = (unsigned char)(127.5f + 127.f * (d(x + 3, y) - d(x - 3, y)));
        o[1] = (unsigned char)(127.5f + 127.f * (d(x, y + 3) - d(x, y - 3)));
        o[2] = (unsigned char)(d(x, y) * 255.f + 0.5f);
    }
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, N, N, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameterf(GL_TEXTURE_2D, 0x84FE /* anisotropy */, 8.f);
    while (glGetError() != GL_NO_ERROR) {}
    return t;
}
const V3 kEnvAt{-12.f, 0.f, 1.3f};     // the picture of the hall for its light is taken here (hall frame)
constexpr float kShadowSpan = 5.4f, kShadowRange = 15.f;
// How far his fingers close round the leg he holds on to (0 relaxed, 1 the fist of the run-up).
constexpr float kHoldLegs = 0.5f;
constexpr int kShadowUnit = 0, kShadowCmpUnit = 1, kEnvUnit = 2, kNoiseUnit = 3, kTexUnit = 7, kHallShadowUnit = 8, kWearUnit = 9, kSoftUnit = 10, kSunUnit = 11;   // (the crowd has 12 to 14)
}  // namespace

GLuint Renderer::makeNoise() { return makeNoiseTexture(); }

// Shadow maps of the athlete, one layer per light group; read raw (how far off
// the caster is) and compared through two samplers.
void Renderer::makeShadowMaps() {
    if (shadowTex_) { glDeleteTextures(1, &shadowTex_); glDeleteFramebuffers(3, shadowFbo_); }
    shadowSize_ = quality_ == 0 ? 1024 : 2048;
    glGenTextures(1, &shadowTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, shadowTex_);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT24, shadowSize_, shadowSize_, 3, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(3, shadowFbo_);
    for (int k = 0; k < 3; ++k) {
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_[k]);
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowTex_, 0, k);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!samplers_[0]) {
        glGenSamplers(2, samplers_);
        const float one[4] = {1, 1, 1, 1};
        for (int k = 0; k < 2; ++k) {
            glSamplerParameteri(samplers_[k], GL_TEXTURE_MIN_FILTER, k ? GL_LINEAR : GL_NEAREST);
            glSamplerParameteri(samplers_[k], GL_TEXTURE_MAG_FILTER, k ? GL_LINEAR : GL_NEAREST);
            glSamplerParameteri(samplers_[k], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
            glSamplerParameteri(samplers_[k], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
            glSamplerParameterfv(samplers_[k], GL_TEXTURE_BORDER_COLOR, one);
        }
        glSamplerParameteri(samplers_[1], GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glSamplerParameteri(samplers_[1], GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    }
}

void Renderer::resize(int w, int h) {
    if (w == w_ && h == h_) return;
    w_ = w; h_ = h;
    resizeScene();
}

// The scene is drawn at most this high and scaled up: a Retina window has far
// more pixels than a broadcast picture needs.
void Renderer::resizeScene() {
    static const int cap[3] = {810, 1200, 1800};
    const float k = std::min(1.f, float(cap[quality_]) / h_) * scale_;
    rw_ = std::max(16, int(w_ * k) & ~1); rh_ = std::max(16, int(h_ * k) & ~1);
    destroy(hdr_);
    destroy(resolve_);
    hdr_ = makeHdrTarget(rw_, rh_, quality_ == 0 ? 2 : 4);
    resolve_ = makeHdrTarget(rw_, rh_, 1);
    post_.resize(rw_, rh_);
    havePrev_ = false;
}

void Renderer::setQuality(int q) {
    quality_ = std::clamp(q, 0, 2);
    scale_ = 1.f; scaleLocked_ = false; slowFrames_ = frames_ = 0;
    makeShadowMaps();
    if (w_) resizeScene();
}

// Too slow for this machine: draw fewer pixels, unless that does not help.
void Renderer::stage(const char* name) {
    static const bool on = std::getenv("TUMBLE_BENCH") && std::atoi(std::getenv("TUMBLE_BENCH")) > 1;
    if (!on) return;
    static auto last = std::chrono::steady_clock::now();
    glFinish();
    const auto now = std::chrono::steady_clock::now();
    if (name) {
        auto it = std::find_if(stageMs.begin(), stageMs.end(), [&](const auto& e) { return e.first == name; });
        if (it == stageMs.end()) it = stageMs.insert(stageMs.end(), {name, {}});
        it->second.push_back(std::chrono::duration<double, std::milli>(now - last).count());
    }
    last = std::chrono::steady_clock::now();
}
void Renderer::watchSpeed() {
    using clock = std::chrono::steady_clock;
    static clock::time_point last = clock::now();
    const auto now = clock::now();
    const double ms = std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    if (!autoScale || scaleLocked_ || ms > 250) return;
    ++frames_;
    if (frames_ <= 60) return;                 // start-up, or just resized
    sumMs_ += ms;
    if (ms > 20.0) ++slowFrames_;
    if (frames_ < 180) return;
    const double mean = sumMs_ / 120;
    const bool slow = slowFrames_ > 72;
    if (beforeMs_ > 0 && mean > 0.93 * beforeMs_) { scale_ = std::min(1.f, scale_ / 0.82f); scaleLocked_ = true; resizeScene(); }
    else if (slow && scale_ > 0.58f) { beforeMs_ = mean; scale_ *= 0.82f; resizeScene(); }
    else beforeMs_ = 0;
    frames_ = slowFrames_ = 0; sumMs_ = 0;
}

// Pieces of the hall and the track with the environment program (depth only
// with another one).
void Renderer::drawEnv(GLuint prog, const V3& hallOff, bool depthOnly) {
    glCullFace(GL_BACK);
    const std::vector<EnvPiece>&track = env_, &hall = rooms_[venue_].pieces;
    for (const auto* list : {&track, &hall}) for (const auto& p : *list) {
        if ((depthOnly && !p.castShadow) || p.material == MatBeam) continue;
        setV3(prog, "uHallOff", list == &hall ? hallOff : pieceShift(p));
        if (!depthOnly && list == &hall) setF(prog, "uGlow", 0.f);
        if (!depthOnly) {
            glActiveTexture(GL_TEXTURE0 + kTexUnit);
            glBindTexture(GL_TEXTURE_2D, p.tex ? p.tex : white_);
            setI(prog, "uTex", kTexUnit);
            setF(prog, "uEmissive", p.emissive);
            setI(prog, "uMaterial", p.material);
            setF(prog, "uRough", p.roughness);
        }
        if (!depthOnly && list == &track) {
            setF(prog, "uTrackLen", p.length > 0 ? p.length : layout.trackLen);
            setF(prog, "uGlow", p.piece >= 0 && p.piece == marked ? 1.f : 0.f);
        }
        if ((p.bends || p.foam) && !depthOnly) {
            glUniform4f(glGetUniformLocation(prog, "uGive"), p.x0, p.x1, p.half, p.spread);
            setF(prog, "uRim", p.rim);
        }
        setI(prog, "uDeform", depthOnly ? 0 : p.bends ? (p.foam ? 5 : 4) : p.foam ? 6 : p.gives ? 3 : p.material == MatTrack ? 1 : (p.material == MatLanding ? 2 : 0));
        if (p.twoSided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
        p.mesh.draw();
    }
    glActiveTexture(GL_TEXTURE0);
}

// Light in the haze: last of all, added to the picture.
void Renderer::drawBeams(const M4& vp, const V3& eye, const V3& hallOff) {
    for (const auto& p : rooms_[venue_].pieces) {
        if (p.material != MatBeam) continue;
        glUseProgram(beamProg_);
        setM4(beamProg_, "uVP", vp);
        setV3(beamProg_, "uEye", eye);
        setV3(beamProg_, "uHallOff", hallOff);
        setI(beamProg_, "uDeform", 0);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glDepthMask(GL_FALSE);
        p.mesh.draw();
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
}

// The still hall from straight above: soft shade under trampolines, tables and people.
void Renderer::drawHallShadow(const V3& off) {
    const V3 mid{off.x - 17.f, 0, 0};
    hallVP_ = ortho(-34.f, 34.f, -15.f, 15.f, 0.f, kHallDepth) * lookAt(mid + V3{0.6f, 1.2f, 12.f}, mid, {0, 1, 0});
    glBindFramebuffer(GL_FRAMEBUFFER, hallShadow_.fbo);
    glViewport(0, 0, hallShadow_.w, hallShadow_.h);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glUseProgram(hallDepthProg_);
    setM4(hallDepthProg_, "uVP", hallVP_);
    drawEnv(hallDepthProg_, off, true);
    crowd_.drawDepth(hallVP_, off);
    softenHallShadow();
    const WindowRow win = windowRow(venue_);
    if (!win.n) return;
    // the same things as the sun sees them
    if (!sunShadow_.fbo) sunShadow_ = makeShadowTarget(2048);
    const V3 m{off.x - 15.f, roomBox(venue_).lo.y + 5.f, 1.5f};
    sunVP_ = ortho(-36.f, 36.f, -7.5f, 7.5f, 0.f, 50.f) * lookAt(m + win.toSun * 25.f, m, {0, 0, 1});
    glBindFramebuffer(GL_FRAMEBUFFER, sunShadow_.fbo);
    glViewport(0, 0, sunShadow_.w, sunShadow_.h);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glUseProgram(hallDepthProg_);
    setM4(hallDepthProg_, "uVP", sunVP_);
    drawEnv(hallDepthProg_, off, true);
    crowd_.drawDepth(sunVP_, off);
}

void Renderer::softenHallShadow() {
    if (!softFbo_) {
        glGenFramebuffers(1, &softFbo_);
        glGenVertexArrays(1, &softVao_);
        glGenTextures(2, softTex_);
        for (GLuint t : softTex_) {
            glBindTexture(GL_TEXTURE_2D, t);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, kSoftW, kSoftH, 0, GL_RED, GL_FLOAT, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glBindFramebuffer(GL_FRAMEBUFFER, softFbo_);
    glViewport(0, 0, kSoftW, kSoftH);
    glUseProgram(softProg_);
    glBindVertexArray(softVao_);
    glActiveTexture(GL_TEXTURE0);
    setI(softProg_, "uSrc", 0);
    glUniform2f(glGetUniformLocation(softProg_, "uCell"), 1.f / kSoftW, 1.f / kSoftH);
    const float step[3][2] = {{0, 0}, {1.f / kSoftW, 0}, {0, 1.f / kSoftH}};
    const GLuint from[3] = {hallShadow_.depth, softTex_[0], softTex_[1]}, to[3] = {softTex_[0], softTex_[1], softTex_[0]};
    for (int k = 0; k < 3; ++k) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, to[k], 0);
        glBindTexture(GL_TEXTURE_2D, from[k]);
        glBindSampler(0, k ? 0 : samplers_[0]);      // depths as they are, not compared
        glUniform2fv(glGetUniformLocation(softProg_, "uStep"), 1, step[k]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glBindSampler(0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// A picture of the hall in all directions from the track: its light on the
// athlete (soft part as spherical harmonics) and what shiny things mirror.
void Renderer::drawProbe(const V3& off, const Sample& s) {
    const int N = 256;
    GLuint black = 0;
    if (!envTex_) {
        glGenTextures(1, &envTex_);
        glBindTexture(GL_TEXTURE_CUBE_MAP, envTex_);
        for (int f = 0; f < 6; ++f) glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA16F, N, N, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }
    glGenTextures(1, &black);
    glBindTexture(GL_TEXTURE_CUBE_MAP, black);
    const float z4[4] = {0, 0, 0, 1};
    for (int f = 0; f < 6; ++f) glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA16F, 1, 1, 0, GL_RGBA, GL_FLOAT, z4);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    for (auto& c : sh_) c = V3{};
    sh_[0] = V3{0.25f, 0.25f, 0.26f};
    GLuint fbo, rb;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, N, N);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb);
    static const V3 dir[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const V3 up[6] = {{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}};
    Camera c;
    c.eye = off + kEnvAt;
    const GLuint keep = envTex_;
    envTex_ = black;
    for (int f = 0; f < 6; ++f) {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, keep, 0);
        glViewport(0, 0, N, N);
        glClearColor(0.01f, 0.01f, 0.012f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        setFrameUniforms(litProg_, s, c, perspective(1.5707963f, 1.f, 0.3f, 200.f) * lookAt(c.eye, c.eye + dir[f], up[f]));
        setI(litProg_, "uProbe", 1);
        setI(litProg_, "uNumPress", 0);
        glUniform4f(glGetUniformLocation(litProg_, "uDish"), 0, 0, 0, 0);
        drawEnv(litProg_, off, false);
    }
    setI(litProg_, "uProbe", 0);
    envTex_ = keep;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
    glDeleteTextures(1, &black);
    glBindTexture(GL_TEXTURE_CUBE_MAP, envTex_);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    // spherical harmonics (Ramamoorthi and Hanrahan 2001) from the 16 x 16 pictures
    const int lod = 4, n = N >> lod;
    std::vector<float> px(size_t(n) * n * 4);
    V3 L[9];
    float total = 0;
    for (int f = 0; f < 6; ++f) {
        glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, lod, GL_RGBA, GL_FLOAT, px.data());
        const V3 r = cross(dir[f], up[f]);
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
            const float a = 2 * (x + 0.5f) / n - 1, b = 2 * (y + 0.5f) / n - 1;
            const V3 d = normalize(dir[f] + r * a + up[f] * b);
            const float w = 1.f / std::pow(1 + a * a + b * b, 1.5f);
            const float* q = &px[(size_t(y) * n + x) * 4];
            if (!std::isfinite(q[0] + q[1] + q[2])) {      // one such pixel shows as white spots on everything shiny
                if (std::getenv("TUMBLE_GLCHECK")) std::fprintf(stderr, "%s: a pixel without a number in the picture of the hall, side %d\n", venueLook(venue_).name, f);
                continue;
            }
            const V3 col{std::min(q[0], 6.f), std::min(q[1], 6.f), std::min(q[2], 6.f)};
            const float Y[9] = {0.282095f, 0.488603f * d.y, 0.488603f * d.z, 0.488603f * d.x, 1.092548f * d.x * d.y, 1.092548f * d.y * d.z,
                                0.315392f * (3 * d.z * d.z - 1), 1.092548f * d.x * d.z, 0.546274f * (d.x * d.x - d.y * d.y)};
            for (int k = 0; k < 9; ++k) L[k] += col * (Y[k] * w);
            total += w;
        }
    }
    static const float K[9] = {0.282095f, 0.488603f, 0.488603f, 0.488603f, 1.092548f, 1.092548f, 0.315392f, 1.092548f, 0.546274f};
    // the light of the hall is mixed from everywhere: only a third of its colour stays
    for (auto& c : L) { const float g = (c.x + c.y + c.z) / 3; c = V3{g, g, g} * 0.65f + c * 0.35f; }
    for (int k = 0; k < 9; ++k) sh_[k] = L[k] * (4 * 3.14159265f / total * K[k] * (k == 0 ? 1.f : k < 4 ? 2.f / 3 : 0.25f));
}

void Renderer::buildEnvironment() {
    for (auto& p : env_) { glDeleteVertexArrays(1, &p.mesh.vao); glDeleteBuffers(1, &p.mesh.vbo); glDeleteBuffers(1, &p.mesh.ebo); }
    env_.clear();
    hallDirty_ = true;
    const Layout& L = layout;
    const VenueLook& look = venueLook(venue_);
    const float x0 = L.trackEnd - L.trackLen - L.runUp, x1 = L.trackEnd, xm = L.trackEnd + L.matLen;
    const float floorZ = -L.platform;
    if (L.setup) {
        buildEquipment(*L.setup, L.setupX, env_);
        if (!L.loose) return;
        const size_t before = env_.size();
        buildEquipment(tumble::Setup{"", {*L.loose}}, L.setupX, env_);
        for (size_t i = before; i < env_.size(); ++i) env_[i].piece = int(L.setup->pieces.size());
        return;
    }

    // Track + run-up top surface: fine grid so it can dip under the feet. The
    // run-up strip is narrower than the track (it is only run on) and has its
    // own colour in the shader (uv.x < 0).
    const float xs = x1 - L.trackLen, rw = L.runUpWid / 2;
    {
        MeshBuilder b;
        b.gridZ(xs, x1, -1.0f, 1.0f, 0.0f, int((x1 - xs) / 0.05f), 40, srgb(0.80f, 0.27f, 0.14f));
        b.gridZ(x0, xs, -rw, rw, 0.0f, int((xs - x0) / 0.05f), 32, srgb(0.80f, 0.27f, 0.14f));
        for (auto& v : b.v) { v.uv[0] = v.p[0] - xs; v.uv[1] = v.p[1]; }
        env_.push_back({b.build(), MatTrack, 0.9f});
        env_.back().castShadow = false;   // it dips under the feet
    }
    if (L.air) {   // the air track's sides bulge under the pressure; the run-up is a low carpet runner
        MeshBuilder b;
        const V3 c = srgb(0.90f, 0.91f, 0.93f), band = srgb(0.93f, 0.55f, 0.10f), cb = srgb(0.20f, 0.22f, 0.27f);
        constexpr int kArc = 10;
        const float h = L.platform, out = 0.5f * h * 0.25f;
        auto side = [&](int k) { const float a = 3.14159265f * float(k) / kArc; return std::pair<float, float>(out * std::sin(a), -h / 2 + h / 2 * std::cos(a)); };   // out from the edge, height
        for (int k = 0; k < kArc; ++k) {
            const auto [o0, z0] = side(k); const auto [o1, z1] = side(k + 1);
            const V3 q = k >= 4 && k <= 5 ? band : c;
            const int n = int((x1 - xs) / 0.1f);   // (short pieces: they give with the top)
            for (int i = 0; i < n; ++i) {
                const float a = xs + (x1 - xs) * i / n, e = xs + (x1 - xs) * (i + 1) / n;
                b.quad({a, -1 - o1, z1}, {e, -1 - o1, z1}, {e, -1 - o0, z0}, {a, -1 - o0, z0}, q);
                b.quad({e, 1 + o1, z1}, {a, 1 + o1, z1}, {a, 1 + o0, z0}, {e, 1 + o0, z0}, q);
            }
            b.quad({xs - o1, 1, z1}, {xs - o1, -1, z1}, {xs - o0, -1, z0}, {xs - o0, 1, z0}, q);
        }
        for (auto& v : b.v) v.uv[1] = 1 + v.p[2] / h;   // how much of the dent: all at the top, none at the floor
        env_.push_back({b.build(), MatPlain, 0.4f});
        env_.back().gives = true;
        MeshBuilder r;
        r.quad({x0, -rw, floorZ}, {xs, -rw, floorZ}, {xs, -rw, 0}, {x0, -rw, 0}, cb);
        r.quad({xs, rw, floorZ}, {x0, rw, floorZ}, {x0, rw, 0}, {xs, rw, 0}, cb);
        r.quad({x0, rw, floorZ}, {x0, -rw, floorZ}, {x0, -rw, 0}, {x0, rw, 0}, cb);
        env_.push_back({r.build(), MatPlain, 0.4f});
    } else {   // track skirt (sides and start), red fabric; the run-up's in dark blue
        MeshBuilder b;
        const V3 c = srgb(0.55f, 0.12f, 0.10f);
        b.quad({xs, -1, floorZ}, {x1, -1, floorZ}, {x1, -1, 0}, {xs, -1, 0}, c);
        b.quad({x1, 1, floorZ}, {xs, 1, floorZ}, {xs, 1, 0}, {x1, 1, 0}, c);
        b.quad({xs, 1, floorZ}, {xs, rw, floorZ}, {xs, rw, 0}, {xs, 1, 0}, c);
        b.quad({xs, -rw, floorZ}, {xs, -1, floorZ}, {xs, -1, 0}, {xs, -rw, 0}, c);
        const V3 cb = srgb(0.08f, 0.14f, 0.32f);
        b.quad({x0, -rw, floorZ}, {xs, -rw, floorZ}, {xs, -rw, 0}, {x0, -rw, 0}, cb);
        b.quad({xs, rw, floorZ}, {x0, rw, floorZ}, {x0, rw, 0}, {xs, rw, 0}, cb);
        b.quad({x0, rw, floorZ}, {x0, -rw, floorZ}, {x0, -rw, 0}, {x0, rw, 0}, cb);
        env_.push_back({b.build(), MatSkirt, 1.0f});
    }
    // Landing mat: top grid in mat-local uv (x from the track end, y across).
    {
        MeshBuilder b;
        const int nx = int(L.matLen / 0.03f), ny = int(L.matWid / 0.03f);
        b.gridZ(x1, xm, -L.matWid / 2, L.matWid / 2, 0.0f, nx, ny, srgb(0.92f, 0.87f, 0.70f));
        for (auto& v : b.v) { v.uv[0] = v.p[0] - x1; v.uv[1] = v.p[1]; }
        env_.push_back({b.build(), MatLanding, 0.55f});
        env_.back().castShadow = false;
        MeshBuilder s;   // sides: vinyl, slightly rounded look via darker band
        const V3 c = look.matSides;
        const float w = L.matWid / 2;
        s.quad({x1, -w, floorZ}, {xm, -w, floorZ}, {xm, -w, 0}, {x1, -w, 0}, c);
        s.quad({xm, w, floorZ}, {x1, w, floorZ}, {x1, w, 0}, {xm, w, 0}, c);
        s.quad({xm, -w, floorZ}, {xm, w, floorZ}, {xm, w, 0}, {xm, -w, 0}, c);
        env_.push_back({s.build(), MatPlain, 0.45f});
    }
    // Safety mats beside the track (FIG safety zone), 5 cm on the floor.
    {
        hallkit::Geo b;   // filled mats: rounded along the edges
        const V3 c = look.safetyMats;
        for (float side : {-1.f, 1.f}) {
            const float ya = side < 0 ? -3.0f : 1.0f, yb = side < 0 ? -1.0f : 3.0f;
            for (float x = x0 + 4; x < x1 - 0.1f; x += 2.0f)
                b.padBox({x + 0.003f, ya + 0.003f, floorZ}, {std::min(x + 2.0f, x1) - 0.003f, yb - 0.003f, floorZ + 0.05f}, 0.022f, c);
        }
        env_.push_back({b.build(), MatSafety, 0.7f});
    }
    // Surround mats round the landing mat, in blocks.
    {
        hallkit::Geo b;   // filled mats: rounded along the edges
        const float w = L.matWid / 2;
        int k = 0;
        for (float x = x1 - 2.0f; x < xm + 2.0f - 0.01f; x += 1.0f, ++k)
            for (float side : {-1.f, 1.f}) {
                const V3 c = look.matBlocks * (k % 2 ? 0.945f : 1.055f);   // nearly one colour (QA v6)
                const float h = x < x1 ? 0.12f : 0.22f;
                const float ya = side < 0 ? -w - 1.0f : w, yb = side < 0 ? -w : w + 1.0f;
                b.padBox({x + 0.004f, ya + 0.004f, floorZ}, {x + 0.996f, yb - 0.004f, floorZ + h}, 0.035f, c);
            }
        for (float y = -w - 1.0f; y < w + 1.0f - 0.01f; y += 1.0f, ++k) {
            const V3 c = look.matBlocks * (k % 2 ? 0.945f : 1.055f);   // nearly one colour (QA v6)
            b.padBox({xm + 0.004f, y + 0.004f, floorZ}, {xm + 1.2f, y + 0.996f, floorZ + 0.22f}, 0.035f, c);
        }
        env_.push_back({b.build(), MatSafety, 0.7f});
    }
}

void Renderer::setFrameUniforms(GLuint p, const Sample& s, const Camera& c, const M4& vp) {
    glUseProgram(p);
    setM4(p, "uVP", vp);
    setV3(p, "uEye", c.eye);
    // Arena light: a main group a little on the camera's side, two weaker ones
    // from behind, so that the body has form and soft shadows on several sides.
    const VenueLook& look = venueLook(venue_);
    const bool him = p == skinProg_ || p == furProg_;
    const float fig = him ? 1.25f : 1.f;   // the camera is set for the athlete
    for (int k = 0; k < 3; ++k) {
        char n[24];
        std::snprintf(n, sizeof n, "uLDir[%d]", k); setV3(p, n, lightDir_[k]);
        std::snprintf(n, sizeof n, "uLCol[%d]", k); setV3(p, n, look.light[k] * fig);
        std::snprintf(n, sizeof n, "uLVP[%d]", k); setM4(p, n, lightVP_[k]);
        }
    for (int k = 0; k < 9; ++k) { char n[24]; std::snprintf(n, sizeof n, "uSH[%d]", k); setV3(p, n, sh_[k] * (him ? look.bodyLight : look.hallLight)); }
    setV3(p, "uBody", toV3(s.com));
    setF(p, "uShadowSpan", kShadowSpan);
    setF(p, "uShadowRange", kShadowRange);
    setI(p, "uShadowTaps", him && quality_ > 0 ? 16 : quality_ == 0 ? 6 : quality_ == 1 ? 12 : 16);
    setM4(p, "uHallVP", hallVP_);
    setV3(p, "uFogCol", look.haze);
    setF(p, "uFog", look.hazePerMetre);
    setV3(p, "uPoolSide", {look.y0, look.y1, look.yMin});
    setV3(p, "uPoolUp", {look.z0, look.z1, look.zMin});
    setF(p, "uEnvMips", 7.f);
    const RoomBox room = roomBox(venue_);
    setV3(p, "uEnvAt", hallOff_ + kEnvAt);
    setV3(p, "uRoomLo", hallOff_ + room.lo);
    setV3(p, "uRoomHi", hallOff_ + room.hi);
    const WindowRow win = windowRow(venue_);
    setV3(p, "uSunCol", win.n ? win.sun : V3{});
    if (win.n) {
        setV3(p, "uSunDir", win.toSun);
        glUniform4f(glGetUniformLocation(p, "uSunRow"), hallOff_.x + room.hi.x - win.first - win.pitch * float(win.n - 1) - win.wide, win.pitch, win.wide, win.wide / float(win.panes()));
        glUniform4f(glGetUniformLocation(p, "uSunWall"), hallOff_.y + room.lo.y, win.z0, win.z1, float(win.n));
        setM4(p, "uSunVP", sunVP_);
    }
    setF(p, "uSkinShade", him ? 1.f : 0.f);
    setF(p, "uTrackLen", layout.trackLen);
    glUniform2f(glGetUniformLocation(p, "uMatSize"), layout.matLen, layout.matWid);
    setI(p, "uAir", layout.air);
    auto tex = [&](int unit, GLenum kind, GLuint t, const char* name, GLuint sampler) {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(kind, t);
        glBindSampler(unit, sampler);
        setI(p, name, unit);
    };
    tex(kShadowUnit, GL_TEXTURE_2D_ARRAY, shadowTex_, "uShadowRaw", samplers_[0]);
    tex(kShadowCmpUnit, GL_TEXTURE_2D_ARRAY, shadowTex_, "uShadowCmp", samplers_[1]);
    tex(kEnvUnit, GL_TEXTURE_CUBE_MAP, envTex_, "uEnv", 0);
    tex(kNoiseUnit, GL_TEXTURE_2D, noise_, "uNoise", 0);
    tex(kWearUnit, GL_TEXTURE_2D, wear_, "uWear", 0);
    tex(kHallShadowUnit, GL_TEXTURE_2D, hallShadow_.depth, "uHallShadow", 0);
    tex(kSoftUnit, GL_TEXTURE_2D, softTex_[0], "uHallSoft", 0);
    tex(kSunUnit, GL_TEXTURE_2D, win.n ? sunShadow_.depth : hallShadow_.depth, "uSunShadow", 0);
    glActiveTexture(GL_TEXTURE0);
    // occluder spheres for contact AO: one per segment at its centre
    float occ[16 * 4];
    for (int i = 0; i < tumble::kNumSeg; ++i) {
        const auto& sg = body_.segments()[i];
        const tumble::Vec3 cpos = s.o[i] + s.R[i] * sg.com;
        static const float rad[16] = {0.14f, 0.12f, 0.15f, 0.10f, 0.05f, 0.04f, 0.04f, 0.05f, 0.04f, 0.04f, 0.08f, 0.055f, 0.045f, 0.08f, 0.055f, 0.045f};
        occ[i * 4 + 0] = float(cpos.x); occ[i * 4 + 1] = float(cpos.y); occ[i * 4 + 2] = float(cpos.z); occ[i * 4 + 3] = rad[i];
    }
    glUniform4fv(glGetUniformLocation(p, "uOcc"), 16, occ);
    setI(p, "uNumOcc", 16);
}

namespace {
Sample lifted(Sample s, double by) {
    if (by == 0) return s;
    for (auto& o : s.o) o.z += by;
    for (auto& c : s.cp) c.z += by;
    s.com.z += by;
    return s;
}
}  // namespace

// Height of what is under him. Eased along the track, so that nothing drawn jumps as he
// flies over the edge of a plateau.
double Renderer::floorUnder(const Sample& s) const {
    if (!layout.setup) return 0;
    double lowest = 1e9, at = s.com.x;   // on the floor: exactly the height of the foot or hand that is on it
    for (const auto& c : s.cp) if (c.z < lowest) { lowest = c.z; at = c.x; }
    const double here = layout.ground(at);
    double sum = 0;
    constexpr int n = 8;
    for (int k = 0; k <= n; ++k) sum += layout.ground(s.com.x + 0.6 * (2.0 * k / n - 1));
    const double off = std::clamp((lowest - here - 0.05) / 0.30, 0.0, 1.0);
    return here + (sum / (n + 1) - here) * off * off * (3 - 2 * off);
}

void Renderer::draw(const Sample& shown, const Camera& c) {
    // (style.cpp goes by the height above what is under him: 0 there)
    const double under = floorUnder(shown);
    Sample s = style::apply(lifted(shown, -under), tumblerStyle);
    if (loadedBody_) s = style::womanArms(s);
    if (under != 0) s = lifted(s, under);
    // ---- bones from the physics frames
    tumble::Kinematics k;
    k.R = s.R;
    k.origin = s.o;
    // Forearm turn (elbow rot): taken off the forearm bone here and given back
    // in the vertex shader, growing from the elbow to the wrist. Palm down is
    // up to about 200 deg from palm up, so the angle is kept on that side of
    // the full circle.
    float turn[4] = {0, 0, 0, 0};
    for (int side = 0; side < 2; ++side) {
        const int ua = side ? tumble::UpperArmR : tumble::UpperArmL, fa = ua + 1;
        const auto q = tumble_figure::detail::quatOf(s.R[ua].transpose() * s.R[fa]);
        double a = 2 * std::atan2(q.z, q.w);                       // about the forearm's long axis
        const double inward = side ? 1 : -1;                       // sign of palm down
        while (a * inward < -1.2) a += inward * 2 * tumble::kPi;
        while (a * inward > 2 * tumble::kPi - 1.2) a -= inward * 2 * tumble::kPi;
        turn[side] = float(a);
        k.R[fa] = s.R[fa] * tumble::rotZ(-a);
    }
    // A part of the upper arm's turn is given back the same way, from the shoulder to the elbow.
    tumble_figure::ArmTurn armTurn;
    double toes[2] = {style::toeCurl(lifted(s, -under), tumble::FootL), style::toeCurl(lifted(s, -under), tumble::FootR)};
    for (double& t : toes) if (t <= 0) t = NAN;   // near the floor the toes follow it
    const auto sk = tumble_figure::skinMatrices(k, bind_, under, toes, &armTurn);
    turn[2] = float(armTurn.l);
    turn[3] = float(armTurn.r);
    // Skin matrices are rigid (rotation + translation): convert each to a unit
    // dual quaternion (real = rotation, dual = 0.5 * t * real).
    float mats[tumble_figure::kNumBones * 16];
    for (int i = 0; i < tumble_figure::kNumBones; ++i) std::memcpy(mats + i * 16, sk[i].data(), 64);
    float bones[tumble_figure::kNumBones * 8];
    for (int i = 0; i < tumble_figure::kNumBones; ++i) {
        const auto& m = sk[i];   // column-major
        tumble::Mat3 R;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) R(r, c) = m[c * 4 + r];
        const auto q = tumble_figure::detail::quatOf(R);
        const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        const double qx = q.x / n, qy = q.y / n, qz = q.z / n, qw = q.w / n;
        const double tx = m[12], ty = m[13], tz = m[14];
        // dual = 0.5 * (t, 0) * q
        const double dx = 0.5 * (tx * qw + ty * qz - tz * qy);
        const double dy = 0.5 * (-tx * qz + ty * qw + tz * qx);
        const double dz = 0.5 * (tx * qy - ty * qx + tz * qw);
        const double dw = -0.5 * (tx * qx + ty * qy + tz * qz);
        const float v[8] = {float(qx), float(qy), float(qz), float(qw), float(dx), float(dy), float(dz), float(dw)};
        std::memcpy(bones + i * 8, v, sizeof v);
    }
    {
        // Align every bone's dual quaternion with its parent's (parents first),
        // walking pelvis -> spine, thorax -> shoulder helper -> upper arm ->
        // elbow helper -> forearm -> hand, pelvis -> hip helper -> thigh -> knee
        // helper -> shank -> foot. Adjacent bones on this chain are < 90 deg apart.
        // 24, 25 = toe_l, toe_r (figure v5+, visual toe bend) under the feet.
        static const int parent[28] = {-1, 0, 1, 2, 16, 18, 5, 17, 19, 8, 20, 22, 11, 21, 23, 14,
                                       2, 2, 4, 7, 0, 0, 10, 13, tumble::FootL, tumble::FootR, tumble::Thorax, tumble::Thorax};
        static const int order[28] = {0, 1, 2, 3, 16, 17, 4, 7, 18, 19, 5, 8, 6, 9, 20, 21, 10, 13, 22, 23, 11, 14, 12, 15, 24, 25, 26, 27};
        static_assert(tumble_figure::kNumBones <= 28, "extend the DQS parent table for the new bones");
        for (int i : order) {
            if (i >= tumble_figure::kNumBones) continue;
            const int p = parent[i];
            if (p < 0) continue;
            const float* a = bones + p * 8;
            float* b = bones + i * 8;
            float full[4];
            const int n = i == tumble::HandL ? 0 : i == tumble::HandR ? 1 : i == 18 ? 2 : i == 19 ? 3 : -1;
            if (n >= 0) {   // hands and elbows agree with the fully turned end of the bone above
                const tumble::Vec3 ax = bind_.R[p].col(2);
                const float h = 0.5f * turn[n], sn = std::sin(h), q[4] = {float(ax.x) * sn, float(ax.y) * sn, float(ax.z) * sn, std::cos(h)};
                full[0] = a[3] * q[0] + q[3] * a[0] + a[1] * q[2] - a[2] * q[1];
                full[1] = a[3] * q[1] + q[3] * a[1] + a[2] * q[0] - a[0] * q[2];
                full[2] = a[3] * q[2] + q[3] * a[2] + a[0] * q[1] - a[1] * q[0];
                full[3] = a[3] * q[3] - a[0] * q[0] - a[1] * q[1] - a[2] * q[2];
                a = full;
            }
            if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.f)
                for (int k = 0; k < 8; ++k) b[k] = -b[k];
        }
    }

    const float aspect = float(w_) / float(h_);
    const M4 view = lookAt(c.eye, c.at, {0, 0, 1});
    const float znear = std::max(c.znear, 0.3f);   // the prints on the floor need the depth precision
    const M4 proj = perspective(c.fovy, aspect, znear, 200.f);
    const M4 vp = proj * view;
    // Shadow cameras: a box around the athlete along each light.
    const V3 centre = toV3(s.com);
    const float side = keyDir.y < 0 ? -1.f : 1.f;
    lightDir_[0] = keyDir;
    lightDir_[1] = normalize(V3{-0.55f, -0.62f * side, 1.0f});
    lightDir_[2] = normalize(V3{0.75f, -0.30f * side, 1.0f});
    for (int k = 0; k < 3; ++k)
        lightVP_[k] = ortho(-kShadowSpan / 2, kShadowSpan / 2, -kShadowSpan / 2, kShadowSpan / 2, 1.f, 1.f + kShadowRange) * lookAt(centre + lightDir_[k] * 7.f, centre, {1, 0, 0});
    // hand shapes (figure morph targets): flat and spread as a hand comes
    // down onto the floor and through support, a loose fist in the sprint,
    // relaxed otherwise. Both follow continuous signals, so no easing state.
    float hand[4] = {0, 0, 0, 0};
    {
        auto sm = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return float(t * t * (3 - 2 * t)); };
        const float fl = 1 - sm(0.12, 0.40, s.o[tumble::HandL].z - under), fr = 1 - sm(0.12, 0.40, s.o[tumble::HandR].z - under);
        // (and they close round the shin he holds on to in a tuck or a pike)
        auto grip = [&](int h, int knee, int ankle) {
            const tumble::Vec3 palm = s.o[h] + s.R[h] * tumble::Vec3{0, 0, -0.07} - s.o[knee], shin = s.o[ankle] - s.o[knee];
            const double u = std::clamp(tumble::dot(palm, shin) / tumble::dot(shin, shin), 0.0, 1.0);
            return kHoldLegs * (1 - sm(0.095, 0.15, tumble::norm(palm - shin * u)));
        };
        const float run = 0.8f * s.fist;
        hand[0] = fl; hand[1] = fr;
        hand[2] = std::max(run, grip(tumble::HandL, tumble::KneeL, tumble::AnkleL)) * (1 - fl);
        hand[3] = std::max(run, grip(tumble::HandR, tumble::KneeR, tumble::AnkleR)) * (1 - fr);
        if (std::getenv("TUMBLE_NO_HANDS")) hand[0] = hand[1] = hand[2] = hand[3] = 0;
    }

    // The face: he blinks while he stands and runs, never in the air, and it is strained from the sprint to the landing.
    float face[2] = {0, 0};
    {
        auto rise = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return float(t * t * (3 - 2 * t)); };
        const double speed = std::hypot(s.vcom.x, s.vcom.z);
        face[1] = rise(1.5, 5.0, speed);
        const double at = s.t + 40.0, beat = std::floor(at / 3.1), late = 1.4 * std::abs(std::sin(beat * 12.9898)), in = at - beat * 3.1 - late;
        face[0] = rise(0.0, 0.07, in) * (1 - rise(0.10, 0.22, in)) * (1 - face[1]);
        static const char* test = std::getenv("TUMBLE_FACE");     // test: "blink,effort"
        if (test) std::sscanf(test, "%f,%f", &face[0], &face[1]);
    }

    shoulderFix_.apply(s.R[tumble::Thorax], s.R[tumble::UpperArmL], s.R[tumble::UpperArmR]);

    // the hall stands still relative to the start of the run-up
    // (a setup ends where the hall has its mat; a very long one a little further on, so that he starts in front of the people at that end)
    const V3 hallOff{layout.building ? layout.setupX + kLongestBack : layout.setup ? layout.setupX + std::min(float(layout.setup->length()) - kHallMatEnd, kLongestBack) : layout.trackEnd - layout.trackLen - layout.runUp - kHallStart, 0, 0};
    hallOff_ = hallOff;
    if (layout.building && !std::equal(shift.begin(), shift.end(), shiftSeen_.begin(), shiftSeen_.end(), [](const V3& a, const V3& b) { return length(a - b) < 1e-4f; })) hallDirty_ = true;
    if (hallDirty_) {
        shiftSeen_ = shift;
        drawHallShadow(hallOff);
        if (!envTex_) drawProbe(hallOff, s);
        hallDirty_ = false;
    }

    stage(nullptr);
    // ---- shadow pass
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(shadowSkinProg_);
    float turnFrom[16], turnAxis[12];   // forearm l, r, upper arm l, r
    for (int n = 0; n < 4; ++n) {
        const int bone = (n % 2 ? tumble::UpperArmR : tumble::UpperArmL) + (n < 2 ? 1 : 0);
        const tumble::Vec3 from = bind_.o[bone], axis = bind_.R[bone].col(2);
        const double reach = tumble::norm(bind_.o[bone + 1] - from) * (n < 2 ? 1.0 : tumble_figure::kArmTurnReach);
        const float f[4] = {float(from.x), float(from.y), float(from.z), float(1.0 / reach)}, a[3] = {float(axis.x), float(axis.y), float(axis.z)};
        std::memcpy(turnFrom + n * 4, f, sizeof f);
        std::memcpy(turnAxis + n * 3, a, sizeof a);
    }
    auto setTurn = [&](GLuint p) {
        glUniform4fv(glGetUniformLocation(p, "uTurn"), 1, turn);
        glUniform4fv(glGetUniformLocation(p, "uTurnFrom"), 4, turnFrom);
        glUniform3fv(glGetUniformLocation(p, "uTurnAxis"), 4, turnAxis);
    };
    setTurn(shadowSkinProg_);
    glUniform4fv(glGetUniformLocation(shadowSkinProg_, "uHand"), 1, hand);
    glUniform4fv(glGetUniformLocation(shadowSkinProg_, "uDQ"), tumble_figure::kNumBones * 2, bones);
    glUniformMatrix4fv(glGetUniformLocation(shadowSkinProg_, "uBones"), tumble_figure::kNumBones, GL_FALSE, mats);
    setF(shadowSkinProg_, "uDQMix", 1.f);   // same shape as the body, arm turns included
    // How loose each piece of clothing is (kDrape), and which way it falls: down, and away from the wind of his flight.
    float hang[9];
    {
        const tumble::Vec3 pull = tumble::Vec3{0, 0, -0.8} - s.vcom * 0.13;                    // [GUESS]
        const tumble::Vec3 way = pull * (1.0 / std::max(1.0, tumble::norm(pull)));
        const int seg[3] = {tumble::Abdomen, tumble::ThighL, tumble::ThighR};
        for (int k = 0; k < 3; ++k) {
            const tumble::Vec3 d = s.R[seg[k]].transpose() * way;
            hang[k * 3] = float(d.x); hang[k * 3 + 1] = float(d.y); hang[k * 3 + 2] = float(d.z);
        }
    }
    auto setDrape = [&](GLuint p, const FigurePart& part) {
        float e[4] = {0, 0, 0, 0.13f};
        if (part.name == "singlet") e[0] = 0.014f;
        else if (part.name == "shorts") { e[1] = 0.022f; e[3] = 0.165f; }
        else if (part.name == "outfit") {      // leotards and tights stay tight
            const std::string top = tumbler::tops(look_.body)[look_.top], legs = tumbler::legs(look_.body)[look_.legs];
            if (top.compare(0, 7, "Leotard") != 0) { e[0] = 0.018f; e[2] = top == "Short sleeves" ? 0.012f : 0.006f; }
            if (legs == "Shorts") e[1] = 0.022f;
            if (legs == "Long shorts") { e[1] = 0.022f; e[3] = 0.30f; }
        }
        glUniform4fv(glGetUniformLocation(p, "uEase"), 1, e);
        glUniform3fv(glGetUniformLocation(p, "uHang"), 3, hang);
    };
    auto drawFigure = [&](GLuint p) {
        for (const auto& part : figure_.parts) {
            if (part.hidden) continue;
            setDrape(p, part);
            glBindVertexArray(part.vao);
            glDrawElements(GL_TRIANGLES, part.count, GL_UNSIGNED_INT, nullptr);
        }
    };
    glViewport(0, 0, shadowSize_, shadowSize_);
    for (int k = 0; k < 3; ++k) {
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_[k]);
        glClear(GL_DEPTH_BUFFER_BIT);
        setM4(shadowSkinProg_, "uLightVP", lightVP_[k]);
        drawFigure(shadowSkinProg_);
    }

    stage("shadows");
    // ---- main pass (HDR, MSAA)
    glBindFramebuffer(GL_FRAMEBUFFER, hdr_.fbo);
    glViewport(0, 0, rw_, rh_);
    glClearColor(0.01f, 0.01f, 0.013f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    // figure
    glCullFace(GL_BACK);
    setFrameUniforms(skinProg_, s, c, vp);
    glUniform4fv(glGetUniformLocation(skinProg_, "uDQ"), tumble_figure::kNumBones * 2, bones);
    glUniform4fv(glGetUniformLocation(skinProg_, "uHand"), 1, hand);
    glUniform2fv(glGetUniformLocation(skinProg_, "uFace"), 1, face);
    setTurn(skinProg_);
    glUniformMatrix4fv(glGetUniformLocation(skinProg_, "uBones"), tumble_figure::kNumBones, GL_FALSE, mats);
    {   // where the body bends its clothes throw folds
        const tumble::Mat3 P = s.R[tumble::Pelvis].transpose();
        const tumble::Vec3 up = P * s.R[tumble::Thorax].col(2), fwd = P * s.R[tumble::Thorax].col(0);
        auto part = [](double a, double from, double to) { const double t = std::clamp((a - from) / (to - from), 0.0, 1.0); return float(t * t * (3 - 2 * t)); };
        const double bend = std::atan2(up.x, up.z);
        glUniform4f(glGetUniformLocation(skinProg_, "uFold"), part(bend, 0.05, 0.8), part(-bend, 0.10, 0.7), float(std::clamp(up.y * 2.0, -1.0, 1.0)), part(std::abs(fwd.y), 0.05, 0.5));
        auto hip = [&](int thigh) { const tumble::Vec3 a = P * s.R[thigh].col(2); return part(std::atan2(-a.x, std::max(a.z, 0.05)), 0.25, 1.4); };
        glUniform2f(glGetUniformLocation(skinProg_, "uHipFold"), hip(tumble::ThighL), hip(tumble::ThighR));
    }
    for (const auto& part : figure_.parts) {
        if (part.hidden) continue;
        int kind = 0;
        if (part.name == "singlet" || part.name == "outfit") kind = 1;
        else if (part.name == "shorts") kind = 2;
        else if (part.name == "hair" || part.name == "strands") kind = 3;
        else if (part.name == "eyes") kind = 4;
        setI(skinProg_, "uKind", kind);
        setV3(skinProg_, "uBase", part.base);
        setF(skinProg_, "uRough", part.roughness);
        setF(skinProg_, "uInflate", 0.f);
        setDrape(skinProg_, part);
        {
            const GLuint tex[3] = {part.texBase, part.texNormal, part.texORM};
            const char* sam[3] = {"uTexBase", "uTexNormal", "uTexORM"};
            const char* has[3] = {"uHasBase", "uHasNormal", "uHasORM"};
            for (int u = 0; u < 3; ++u) {
                glActiveTexture(GL_TEXTURE4 + u);
                glBindTexture(GL_TEXTURE_2D, tex[u] ? tex[u] : white_);
                setI(skinProg_, sam[u], 4 + u);
                setI(skinProg_, has[u], tex[u] != 0);
            }
            glActiveTexture(GL_TEXTURE0);
            static const char* ns = std::getenv("TUMBLE_NMAP_SCALE");   // test: scale normal maps
            setF(skinProg_, "uNormalScale", part.normalScale * (ns ? float(std::atof(ns)) : 1.f));
            setF(skinProg_, "uAOStrength", part.aoStrength);
            setF(skinProg_, "uAlphaCutoff", part.alphaCutoff);
        }
        {
            static const char* env = std::getenv("TUMBLE_DQ");   // test override: "body,clothes" mix
            float mb = 1.f, mc = 1.f;   // dual quaternion skinning everywhere (TUMBLE_DQ=0,0 for linear blend)
            if (env) std::sscanf(env, "%f,%f", &mb, &mc);
            setF(skinProg_, "uDQMix", kind == 0 || kind == 4 ? mb : mc);
        }
        if (part.doubleSided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
        glBindVertexArray(part.vao);
        glDrawElements(GL_TRIANGLES, part.count, GL_UNSIGNED_INT, nullptr);
    }

    if (fur_.count && quality_ > 0) {
        const GLuint p = furProg_;
        setFrameUniforms(p, s, c, vp);
        glUniform4fv(glGetUniformLocation(p, "uDQ"), tumble_figure::kNumBones * 2, bones);
        glUniformMatrix4fv(glGetUniformLocation(p, "uBones"), tumble_figure::kNumBones, GL_FALSE, mats);
        setTurn(p);
        glUniform2fv(glGetUniformLocation(p, "uFace"), 1, face);
        setF(p, "uDQMix", 1.f);
        setI(p, "uKind", 3);
        setV3(p, "uBase", {1, 1, 1});
        setF(p, "uRough", 1.f);
        setI(p, "uHasBase", 1);
        setI(p, "uHasNormal", 0);
        setI(p, "uHasORM", 0);
        setI(p, "uAtlas", fur_.atlas);
        const GLuint tex[4] = {fur_.texBase, white_, white_, fur_.texMask};
        const char* sam[4] = {"uTexBase", "uTexNormal", "uTexORM", "uTexMask"};
        for (int u = 0; u < 4; ++u) {
            const int unit = u < 3 ? 4 + u : kTexUnit;
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(GL_TEXTURE_2D, tex[u]);
            setI(p, sam[u], unit);
        }
        glActiveTexture(GL_TEXTURE0);
        glEnable(GL_CULL_FACE);
        glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        glBindVertexArray(fur_.vao);
        // fewer when he is far off: enough for the height of his head in pixels
        const float headPx = 0.25f / (2.f * std::tan(0.5f * c.fovy) * std::max(length(c.eye - toV3(s.o[tumble::Head])), 0.3f)) * float(h_);
        const int most = quality_ > 1 ? 12 : 7, layers = std::clamp(int(float(most) * headPx / 110.f + 0.5f), 3, most);
        for (int k = 1; k <= layers; ++k) {
            setF(p, "uShell", float(k) / float(layers));
            glDrawElements(GL_TRIANGLES, fur_.count, GL_UNSIGNED_INT, nullptr);
        }
        glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    }

    stage("athlete");

    // environment
    setFrameUniforms(litProg_, s, c, vp);
    {
        // contact points pressing into the track / mat
        constexpr int kPress = 32;   // (as in the shader; a body lying down touches at many)
        float press[kPress * 4] = {};
        int n = 0;
        for (size_t j = 0; j < s.cp.size() && n < kPress; ++j) {
            // (on his toes the figure's toes bend and stay level with the ball of the foot, toeBend(),
            // the engine's stiff foot goes in with its tip: the floor gives as deep as the foot that is seen)
            const bool toe = j == 3 || j == 7;   // palm, heel, ball, toe of each side (after a fall the rest of him follows)
            const float depth = layout.ground(s.cp[j].x) - float(toe ? std::max(s.cp[j].z, s.cp[j - 1].z) : s.cp[j].z);
            if (depth <= 0.f) continue;
            press[n * 4 + 0] = float(s.cp[j].x); press[n * 4 + 1] = float(s.cp[j].y); press[n * 4 + 2] = depth;
            ++n;
        }
        float dish[4] = {0, 0, 0, 0};
        if (layout.setup) {
            // The soft mat gives under all of him that is in it, not only under feet and hands.
            const auto isMat = [&](double x) { const int p = layout.setup->at(x - layout.setupX); return p >= 0 && layout.setup->pieces[size_t(p)].kind == tumble::PieceKind::Mat; };
            const std::pair<int, float> parts[] = {{tumble::Pelvis, 0.13f}, {tumble::Thorax, 0.14f}, {tumble::Head, 0.10f}, {tumble::ShankL, 0.06f}, {tumble::ShankR, 0.06f},
                                                   {tumble::UpperArmL, 0.06f}, {tumble::UpperArmR, 0.06f}, {tumble::ForearmL, 0.05f}, {tumble::ForearmR, 0.05f}};   // m, how thick it is there
            if (s.cp.size() <= 8) for (const auto& [seg, r] : parts) {   // (after a fall the points are those of all of him)
                const auto& o = s.o[size_t(seg)];
                const float depth = layout.ground(o.x) - float(o.z) + r;
                if (depth <= 0.f || !isMat(o.x) || n >= kPress) continue;
                press[n * 4 + 0] = float(o.x); press[n * 4 + 1] = float(o.y); press[n * 4 + 2] = depth;
                ++n;
            }
            float sum = 0;
            for (int i = 0; i < n; ++i) {
                const float* p = press + i * 4;
                if (!isMat(p[0])) continue;
                sum += p[2]; dish[0] += p[0] * p[2]; dish[1] += p[1] * p[2]; dish[2] = std::max(dish[2], p[2]);
            }
            if (sum > 0) { dish[0] /= sum; dish[1] /= sum; }
        }
        glUniform4fv(glGetUniformLocation(litProg_, "uPress"), kPress, press);
        setI(litProg_, "uNumPress", n);
        // foam dish: centre between the feet, depth = engine mat depression
        if (!layout.setup && s.sMat > 1e-4f) {
            double sx = 0, sy = 0, ymin = 1e9, ymax = -1e9; int m = 0;
            for (size_t j = 0; j < s.cp.size(); ++j)
                if (s.cp[j].z < layout.ground(s.cp[j].x) + 0.02) { sx += s.cp[j].x; sy += s.cp[j].y; ymin = std::min(ymin, s.cp[j].y); ymax = std::max(ymax, s.cp[j].y); ++m; }
            if (m) { dish[0] = float(sx / m); dish[1] = float(sy / m); dish[2] = s.sMat; dish[3] = float(0.5 * (ymax - ymin)); }
        }
        glUniform4fv(glGetUniformLocation(litProg_, "uDish"), 1, dish);
    }
    drawEnv(litProg_, hallOff, false);
    stage("hall");

    // people
    {
        FrameCtx f;
        f.vp = vp; f.eye = c.eye; f.hallOff = hallOff;
        f.time = time >= 0 ? time : s.t + 100.0; f.cheer = cheer; f.quality = quality_;
        f.setLighting = [&](GLuint p) { setFrameUniforms(p, s, c, vp); };
        crowd_.draw(f);
    }
    drawBeams(vp, c.eye, hallOff);
    stage("crowd");

    for (int u = 0; u < 2; ++u) glBindSampler(u, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, hdr_.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve_.fbo);
    glBlitFramebuffer(0, 0, rw_, rh_, 0, 0, rw_, rh_, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);

    // ---- movement since the last frame, for motion blur
    PostSettings ps;
    const double dt = s.t - prevT_;
    const float jump = length(c.eye - prevEye_) + length(c.at - prevAt_) * 0.5f;
    const bool moving = havePrev_ && dt >= 0 && dt < 0.12 && jump < 1.5f && length(centre - prevCom_) < 1.5f;
    if (quality_ > 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, post_.velocityFbo());
        glViewport(0, 0, post_.velW(), post_.velH());
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (moving) {
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glUseProgram(velProg_);
            setM4(velProg_, "uVPNow", vp);
            setM4(velProg_, "uVPPrev", prevVP_);
            const int n = tumble_figure::kNumBones * 2;
            glUniform4fv(glGetUniformLocation(velProg_, "uDQNow"), n, bones);
            glUniform4fv(glGetUniformLocation(velProg_, "uDQPrev"), n, prevBones_);
            glUniform4fv(glGetUniformLocation(velProg_, "uTurnNow"), 1, turn);
            glUniform4fv(glGetUniformLocation(velProg_, "uTurnPrev"), 1, prevTurn_);
            glUniform4fv(glGetUniformLocation(velProg_, "uHand"), 1, hand);
            glUniform4fv(glGetUniformLocation(velProg_, "uTurnFrom"), 4, turnFrom);
            glUniform3fv(glGetUniformLocation(velProg_, "uTurnAxis"), 4, turnAxis);
            drawFigure(velProg_);
        }
        // the shutter is open for 1/170 s, as on a sports camera
        ps.reproject = moving ? prevVP_ * inverse(vp) : M4::identity();
        ps.shutter = moving && motionBlur ? (dt > 1e-6 ? std::min(0.9f, float(0.006 / dt)) : 0.5f) : 0.f;
    }
    static_assert(sizeof bones == sizeof prevBones_, "one dual quaternion per bone");
    std::memcpy(prevBones_, bones, sizeof bones);
    std::memcpy(prevTurn_, turn, sizeof turn);
    prevVP_ = vp; prevEye_ = c.eye; prevAt_ = c.at; prevCom_ = centre; prevT_ = s.t; havePrev_ = true;

    stage("resolve and movement");
    // ---- the lens and the picture
    ps.quality = quality_;
    ps.focus = length(centre - c.eye);
    ps.dof = std::getenv("NO_DOF") ? 0.f : c.dof * std::max(std::min(1.f, 7.f / ps.focus), std::clamp((c.dof - 1.f) * 1.2f, 0.f, 1.f));   // the far live camera sees everything sharp, a beauty shot (dof > 1) does not
    ps.znear = znear;
    ps.zfar = 200.f;
    ps.fovy = c.fovy;
    static const float expo = std::getenv("TUMBLE_EXPOSURE") ? float(std::atof(std::getenv("TUMBLE_EXPOSURE"))) : 0.f;   // test
    ps.exposure = expo > 0 ? expo : venueLook(venue_).exposure;
    post_.run(resolve_.color, resolve_.depth, ps, w_, h_);
    stage("picture");
    static const bool check = std::getenv("TUMBLE_GLCHECK") != nullptr;   // test: report drawing errors
    if (check) while (const GLenum e = glGetError()) std::fprintf(stderr, "GL error 0x%x\n", e);
    watchSpeed();
}

std::vector<unsigned char> Renderer::readPixels() const {
    std::vector<unsigned char> px(size_t(w_) * h_ * 3);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w_, h_, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    return px;
}