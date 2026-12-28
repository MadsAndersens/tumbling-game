#include "wardrobe.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stb_image.h>
#include <unordered_map>

namespace {
#include "wardrobe_shaders.inc"

constexpr int kSheetW = 4096, kSheetH = 2048;   // the cloth's colour; relief and roughness at half
constexpr float kThick = 0.0030f;               // cloth lies this far outside the skin

using V = gfx::V3;
V at(const std::vector<float>& a, size_t i) { return {a[i * 3], a[i * 3 + 1], a[i * 3 + 2]}; }
void put(std::vector<float>& a, size_t i, const V& v) { a[i * 3] = v.x; a[i * 3 + 1] = v.y; a[i * 3 + 2] = v.z; }
float lin(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

GLuint sheet(GLenum format, int w, int h) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GLint(format), w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    float most = 0;
    glGetFloatv(0x84FF /*GL_MAX_TEXTURE_MAX_ANISOTROPY*/, &most);
    if (most > 1) glTexParameterf(GL_TEXTURE_2D, 0x84FE /*GL_TEXTURE_MAX_ANISOTROPY*/, std::min(most, 8.f));
    glGetError();   // not every driver has it
    return t;
}
void mipmaps(GLuint t) { glBindTexture(GL_TEXTURE_2D, t); glGenerateMipmap(GL_TEXTURE_2D); }
void bind(GLuint prog, const char* name, int unit, GLuint tex) {
    glActiveTexture(GL_TEXTURE0 + GLenum(unit));
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(glGetUniformLocation(prog, name), unit);
}
void colour(GLuint prog, const char* name, const tumbler::Colour& c) { glUniform3f(glGetUniformLocation(prog, name), lin(c.r), lin(c.g), lin(c.b)); }
FigurePart* find(FigureMesh& f, const char* name) {
    for (auto& p : f.parts) if (p.name == name) return &p;
    return nullptr;
}
// The state this file changes, put back when it is done.
struct Keep {
    GLint fbo = 0, view[4] = {}, prog = 0;
    GLboolean depth, cull, blend, srgb;
    Keep() {
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo); glGetIntegerv(GL_VIEWPORT, view); glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
        depth = glIsEnabled(GL_DEPTH_TEST); cull = glIsEnabled(GL_CULL_FACE); blend = glIsEnabled(GL_BLEND); srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
        glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
    }
    ~Keep() {
        auto set = [](GLenum w, GLboolean on) { if (on) glEnable(w); else glDisable(w); };
        set(GL_DEPTH_TEST, depth); set(GL_CULL_FACE, cull); set(GL_BLEND, blend); set(GL_FRAMEBUFFER_SRGB, srgb);
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(fbo)); glViewport(view[0], view[1], view[2], view[3]); glUseProgram(GLuint(prog));
        glBindVertexArray(0); glActiveTexture(GL_TEXTURE0);
    }
};
}  // namespace

void Wardrobe::forget() {
    built_ = false;
    bodyBase_ = 0;
    headFile_.clear();
    bare_.clear();     // the faces under another head were the other body's
}

// The second skin: the body's surface moved out, and drawn tight over hollows
// (between the shoulder blades, the seat) as stretched cloth is.
void Wardrobe::build(const FigureMesh& fig) {
    const SkinSurface& s = fig.skin;
    const size_t n = s.pos.size() / 3;
    weld_.resize(n);
    std::unordered_map<uint64_t, unsigned> seen;
    std::vector<V> p, nn;
    for (size_t i = 0; i < n; ++i) {
        const V v = at(s.pos, i);
        auto q = [](float x) { return uint64_t(int64_t(std::lround(x * 2e5f)) + (1 << 20)) & 0x1FFFFF; };
        const auto [it, fresh] = seen.emplace(q(v.x) | q(v.y) << 21 | q(v.z) << 42, unsigned(p.size()));
        if (fresh) { p.push_back(v); nn.push_back({0, 0, 0}); }
        weld_[i] = it->second;
        nn[it->second] += at(s.nrm, i);
    }
    const size_t m = p.size();
    for (auto& v : nn) v = gfx::normalize(v);
    std::vector<std::array<unsigned, 2>> edges;
    for (size_t f = 0; f + 2 < s.faces.size(); f += 3)
        for (int k = 0; k < 3; ++k) {
            unsigned a = weld_[s.faces[f + k]], b = weld_[s.faces[f + (k + 1) % 3]];
            if (a != b) edges.push_back({std::min(a, b), std::max(a, b)});
        }
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    std::vector<V> q(m), sum(m);
    std::vector<float> deg(m, 0.f);
    for (const auto& e : edges) { ++deg[e[0]]; ++deg[e[1]]; }
    for (size_t i = 0; i < m; ++i) q[i] = p[i] + nn[i] * kThick;
    for (int round = 0; round < 40; ++round) {
        std::fill(sum.begin(), sum.end(), V{0, 0, 0});
        for (const auto& e : edges) { sum[e[0]] += q[e[1]]; sum[e[1]] += q[e[0]]; }
        for (size_t i = 0; i < m; ++i) {
            if (deg[i] == 0) continue;
            const V a = q[i] + (sum[i] * (1.f / deg[i]) - q[i]) * 0.6f;
            const float out = gfx::dot(a - p[i], nn[i]);
            const float most = p[i].z < 0.2f ? 0.006f : 0.022f;             // it bridges, it does not hang
            q[i] = p[i] + nn[i] * std::clamp(out, kThick, most);              // straight out only, or the drawn edges would wave
        }
    }
    std::vector<V> cn(m, V{0, 0, 0});
    for (size_t f = 0; f + 2 < s.faces.size(); f += 3) {
        const unsigned a = weld_[s.faces[f]], b = weld_[s.faces[f + 1]], c = weld_[s.faces[f + 2]];
        const V x = gfx::cross(q[b] - q[a], q[c] - q[a]);
        cn[a] += x; cn[b] += x; cn[c] += x;
    }
    cloth_.resize(n * 3);
    clothN_.resize(n * 3);
    for (size_t i = 0; i < n; ++i) {
        put(cloth_, i, q[weld_[i]]);
        const V c = cn[weld_[i]];
        put(clothN_, i, gfx::dot(c, c) > 0 ? gfx::normalize(c) : nn[weld_[i]]);
    }

    // the same surface laid out flat, to draw its textures
    std::vector<V> limb(m, V{0, 0, 0});
    std::vector<float> cnt(m, 0.f);
    for (size_t i = 0; i < n; ++i) {
        float arm = 0, head = 0;
        for (int k = 0; k < 4; ++k) {
            const int b = int(s.joints[i * 4 + k]);
            const float w = s.weights[i * 4 + k];
            if ((b >= 4 && b <= 9) || (b >= 16 && b <= 19)) arm += w;
            if (b == 3) head += w;
        }
        limb[weld_[i]] += V{arm, head, 0};
        ++cnt[weld_[i]];
    }
    for (size_t i = 0; i < m; ++i) limb[i] = limb[i] * (1.f / std::max(cnt[i], 1.f));
    for (int round = 0; round < 6; ++round) {
        std::fill(sum.begin(), sum.end(), V{0, 0, 0});
        for (const auto& e : edges) { sum[e[0]] += limb[e[1]]; sum[e[1]] += limb[e[0]]; }
        for (size_t i = 0; i < m; ++i) if (deg[i] > 0) limb[i] = (limb[i] + sum[i] * (1.f / deg[i])) * 0.5f;
    }
    std::vector<float> lv(n * 2);
    for (size_t i = 0; i < n; ++i) { lv[i * 2] = limb[weld_[i]].x; lv[i * 2 + 1] = limb[weld_[i]].y; }
    if (!bakeVao_) { glGenVertexArrays(1, &bakeVao_); glGenBuffers(4, bakeVbo_); glGenBuffers(1, &bakeEbo_); }
    glBindVertexArray(bakeVao_);
    const std::vector<float>* src[4] = {&s.pos, &s.nrm, &s.uv, &lv};
    const int comps[4] = {3, 3, 2, 2};
    for (int b = 0; b < 4; ++b) {
        glBindBuffer(GL_ARRAY_BUFFER, bakeVbo_[b]);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(src[b]->size() * sizeof(float)), src[b]->data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(GLuint(b));
        glVertexAttribPointer(GLuint(b), comps[b], GL_FLOAT, GL_FALSE, 0, nullptr);
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, bakeEbo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(s.faces.size() * sizeof(unsigned)), s.faces.data(), GL_STATIC_DRAW);
    bakeCount_ = GLsizei(s.faces.size());
    glBindVertexArray(0);
    built_ = true;
}

void Wardrobe::sew(FigureMesh& fig, ShoulderFix& fix, const Look& look) {
    const SkinSurface& s = fig.skin;
    const size_t n = s.pos.size() / 3, nf = s.faces.size() / 3;
    FigurePart* body = find(fig, "body");
    // which clothes (the man's first choices are the ones in the glb)
    static const int manTop[] = {0, 1, 2, 3}, womanTop[] = {4, 5, 1, 2, 3};
    static const int manLegs[] = {0, 1, 2, 3}, womanLegs[] = {1, 2, 3, 0};
    const int top = look.body ? womanTop[look.top] : manTop[look.top];
    int legs = look.body ? womanLegs[look.legs] : manLegs[look.legs];
    const bool ownTop = !look.body && look.top == 0, ownLegs = !look.body && look.legs == 0;
    if (look.body && legs == 0 && top < 4) legs = 1;   // no legs only with a leotard

    if (!outBase_) {
        outBase_ = sheet(GL_SRGB8_ALPHA8, kSheetW, kSheetH);
        outNormal_ = sheet(GL_RGBA8, kSheetW / 2, kSheetH / 2);
        outOrm_ = sheet(GL_RGBA8, kSheetW / 2, kSheetH / 2);
    }
    glUseProgram(outfitProg_);
    auto i1 = [&](const char* k, int v) { glUniform1i(glGetUniformLocation(outfitProg_, k), v); };
    i1("uTop", top); i1("uLegs", legs); i1("uSocks", look.socks); i1("uWrists", look.wrists); i1("uPattern", look.pattern); i1("uWoman", look.body);
    colour(outfitProg_, "uMain", tumbler::kitColours()[look.main]);
    colour(outfitProg_, "uSecond", tumbler::kitColours()[look.second]);
    colour(outfitProg_, "uThird", tumbler::kitColours()[look.third]);
    bind(outfitProg_, "uBodyORM", 0, body->texORM);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glBindVertexArray(bakeVao_);
    auto spread = [&](int w, int h) {
        // first moved a little every way, then in place: colours run on past the borders of the sheet's pieces
        const GLint sh = glGetUniformLocation(outfitProg_, "uShift");
        for (int ring = 3; ring >= 0; --ring)
            for (int k = 0; k < (ring ? 8 : 1); ++k) {
                const float a = float(k) * 0.785398f, r = ring == 3 ? 6.f : ring == 2 ? 3.f : float(ring);
                glUniform2f(sh, std::cos(a) * r / float(w), std::sin(a) * r / float(h));
                glDrawElements(GL_TRIANGLES, bakeCount_, GL_UNSIGNED_INT, nullptr);
            }
    };
    const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outBase_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
    glDrawBuffers(1, both);
    glViewport(0, 0, kSheetW, kSheetH);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    i1("uPass", 0);
    spread(kSheetW, kSheetH);
    glDisable(GL_FRAMEBUFFER_SRGB);
    mipmaps(outBase_);
    // cover, read back at a quarter of the size
    const int cw = kSheetW / 4, ch = kSheetH / 4;
    std::vector<unsigned char> px(size_t(cw) * ch * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 2, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outNormal_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, outOrm_, 0);
    glDrawBuffers(2, both);
    glViewport(0, 0, kSheetW / 2, kSheetH / 2);
    glClearColor(0.5f, 0.5f, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    i1("uPass", 1);
    spread(kSheetW / 2, kSheetH / 2);
    mipmaps(outNormal_);
    mipmaps(outOrm_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
    glDrawBuffers(1, both);

    // which faces have cloth, and which skin is well under it
    auto cover = [&](float u, float v) {
        const int x = std::clamp(int(u * float(cw)), 0, cw - 1), y = std::clamp(int(v * float(ch)), 0, ch - 1);
        return int(px[(size_t(y) * cw + x) * 4 + 3]);
    };
    std::vector<char> deep(*std::max_element(weld_.begin(), weld_.end()) + 1, 1);
    std::vector<unsigned> cloth, skin;
    std::vector<char> any(nf);
    for (size_t f = 0; f < nf; ++f) {
        const unsigned* t = &s.faces[f * 3];
        int lo = 255, hi = 0;
        for (int a = 0; a <= 3; ++a)
            for (int b = 0; a + b <= 3; ++b) {
                const float wa = a / 3.f, wb = b / 3.f, wc = 1 - wa - wb;
                const int c = cover(wa * s.uv[t[0] * 2] + wb * s.uv[t[1] * 2] + wc * s.uv[t[2] * 2],
                                    wa * s.uv[t[0] * 2 + 1] + wb * s.uv[t[1] * 2 + 1] + wc * s.uv[t[2] * 2 + 1]);
                lo = std::min(lo, c); hi = std::max(hi, c);
            }
        any[f] = hi > 0;
        if (lo < 250) for (int k = 0; k < 3; ++k) deep[weld_[t[k]]] = 0;
    }
    // one sees some way up under a loose hem: skin stays there for a few more rings
    for (int ring = 0; ring < 5; ++ring) {
        std::vector<char> next = deep;
        for (size_t f = 0; f < nf; ++f) {
            const unsigned* t = &s.faces[f * 3];
            if (deep[weld_[t[0]]] && deep[weld_[t[1]]] && deep[weld_[t[2]]]) continue;
            for (int k = 0; k < 3; ++k) next[weld_[t[k]]] = 0;
        }
        deep.swap(next);
    }
    // his own singlet and shorts stay as they are: the skin under them is hidden as in the glb
    const size_t shown = !look.body ? size_t(glbBodyFaces_) / 3 : nf;
    for (size_t f = 0; f < nf; ++f) {
        const unsigned* t = &s.faces[f * 3];
        if (any[f]) cloth.insert(cloth.end(), t, t + 3);
        if (deep[weld_[t[0]]] && deep[weld_[t[1]]] && deep[weld_[t[2]]]) continue;
        if (f >= shown) {
            const float z = (s.pos[t[0] * 3 + 2] + s.pos[t[1] * 3 + 2] + s.pos[t[2] * 3 + 2]) / 3;
            if ((ownTop && z >= 0.985f) || (ownLegs && z < 0.985f)) continue;
        }
        if (!bare_.empty() && bare_[f]) continue;
        skin.insert(skin.end(), t, t + 3);
    }
    glBindVertexArray(0);                      // (binding 0 to the baking VAO would take its faces away)
    glBindVertexArray(body->vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, body->ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(skin.size() * sizeof(unsigned)), skin.data(), GL_STATIC_DRAW);
    body->count = GLsizei(skin.size());
    glBindVertexArray(0);
    if (auto* p = find(fig, "singlet")) p->hidden = !ownTop;
    if (auto* p = find(fig, "shorts")) p->hidden = !ownLegs;

    // the cloth itself, only the vertices in use
    std::vector<unsigned> from, to(n, ~0u);
    for (unsigned& i : cloth) {
        if (to[i] == ~0u) { to[i] = unsigned(from.size()); from.push_back(i); }
        i = to[i];
    }
    FigurePart* c = find(fig, "outfit");
    if (!c) {
        FigurePart p;
        p.name = "outfit";
        p.hasTangents = true;
        p.doubleSided = true;
        p.alphaCutoff = 0.5f;
        p.roughness = 1.f;
        glGenVertexArrays(1, &p.vao);
        glGenBuffers(7, p.vbo);
        glGenBuffers(1, &p.ebo);
        fig.parts.push_back(p);
        c = &fig.parts.back();
    }
    c->texBase = outBase_; c->texNormal = outNormal_; c->texORM = outOrm_;
    const std::vector<float> white(from.size() * 3, 1.f);
    const std::vector<float>* src[7] = {&cloth_, &clothN_, &white, &s.joints, &s.weights, &s.uv, &s.tangent};
    const int comps[7] = {3, 3, 3, 4, 4, 2, 4};
    std::vector<float> pos, nrm, tmp;
    glBindVertexArray(c->vao);
    for (int b = 0; b < 7; ++b) {
        const int k = comps[b];
        if (b != 2) {
            tmp.resize(from.size() * k);
            for (size_t i = 0; i < from.size(); ++i) std::copy_n(src[b]->data() + size_t(from[i]) * k, k, tmp.data() + i * k);
        } else tmp = white;
        if (b == 0) pos = tmp;
        if (b == 1) nrm = tmp;
        glBindBuffer(GL_ARRAY_BUFFER, c->vbo[b]);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(tmp.size() * sizeof(float)), tmp.data(), b < 2 ? GL_STREAM_DRAW : GL_STATIC_DRAW);
        glEnableVertexAttribArray(GLuint(b));
        glVertexAttribPointer(GLuint(b), k, GL_FLOAT, GL_FALSE, 0, nullptr);
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, c->ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(cloth.size() * sizeof(unsigned)), cloth.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
    c->count = GLsizei(cloth.size());
    c->hidden = cloth.empty();
    fix.follow("body", *c, to, std::move(pos), std::move(nrm));
}

GLuint Wardrobe::tinted(GLuint base, GLuint mask, const Tint& t, GLuint& into) {
    auto size = [](GLuint tex, GLint& w, GLint& h) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
    };
    GLint w = 0, h = 0, iw = 0, ih = 0;
    size(base, w, h);
    if (into) {
        size(into, iw, ih);
        if (iw != w || ih != h) { glDeleteTextures(1, &into); into = 0; }
    }
    if (!into) into = sheet(GL_SRGB8_ALPHA8, w, h);
    glUseProgram(tintProg_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, into, 0);
    glViewport(0, 0, w, h);
    glEnable(GL_FRAMEBUFFER_SRGB);
    bind(tintProg_, "uBase", 0, base);
    bind(tintProg_, "uMask", 1, mask ? mask : white_);
    auto i1 = [&](const char* k, int v) { glUniform1i(glGetUniformLocation(tintProg_, k), v); };
    auto v3 = [&](const char* k, const float* v) { glUniform3fv(glGetUniformLocation(tintProg_, k), 1, v); };
    i1("uAtlas", t.atlas); i1("uThin", t.thin); i1("uHasSkin", t.skin); i1("uHasHair", t.hair);
    v3("uSkinMean", t.skinFrom); v3("uSkin", t.skinTo); v3("uHairMean", t.hairFrom); v3("uHair", t.hairTo);
    glBindVertexArray(quadVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_FRAMEBUFFER_SRGB);
    mipmaps(into);
    return into;
}

GLuint Wardrobe::hairMask(int body, const std::string& looksDir) {
    if (maskOf_ == body) return bodyMask_;
    maskOf_ = body;
    if (bodyMask_) glDeleteTextures(1, &bodyMask_);
    bodyMask_ = 0;
    const std::string path = looksDir + (body ? "/woman_mask.png" : "/man_mask.png");
    int w = 0, h = 0, n = 0;
    if (unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 4)) {
        bodyMask_ = sheet(GL_RGBA8, w, h);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glGenerateMipmap(GL_TEXTURE_2D);
        stbi_image_free(px);
    } else std::fprintf(stderr, "no hair mask %s\n", path.c_str());
    return bodyMask_;
}

void Wardrobe::tint(FigureMesh& fig, const Look& look, const std::string& looksDir) {
    FigurePart* body = find(fig, "body");
    if (!bodyBase_) {
        bodyBase_ = body->texBase;
        // the skin's mean colour, from a small mipmap of the body's half of the sheet
        std::vector<float> px(128 * 64 * 4);
        glBindTexture(GL_TEXTURE_2D, bodyBase_);
        glGetTexImage(GL_TEXTURE_2D, 5, GL_RGBA, GL_FLOAT, px.data());
        double m[3] = {0, 0, 0};
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                for (int c = 0; c < 3; ++c) m[c] += lin(px[size_t(y * 128 + x) * 4 + c]);
        for (int c = 0; c < 3; ++c) skinMean_[c] = float(m[c] / (64 * 64));
    }
    hairMask(look.body, looksDir);

    static const float ownHair[2][3] = {{0.0497f, 0.0284f, 0.0152f}, {0.1046f, 0.0578f, 0.0222f}};   // printed by make_heads.py --own
    auto set = [](float* to, const float* from) { std::copy_n(from, 3, to); };
    auto pick = [](float* to, const tumbler::Colour& c) { to[0] = lin(c.r); to[1] = lin(c.g); to[2] = lin(c.b); };
    const bool other = !headFile_.empty();
    Tint t;
    t.atlas = true;
    t.hair = look.hair > 0 && bodyMask_ && !other;
    t.skin = look.skin > 0 || other;             // the body takes the skin of the head
    set(t.skinFrom, skinMean_);
    set(t.hairFrom, ownHair[look.body]);
    pick(t.hairTo, tumbler::hairColours()[look.hair]);
    if (look.skin > 0) pick(t.skinTo, tumbler::skinTones()[look.skin]); else set(t.skinTo, headSkin_);
    body->texBase = t.skin || t.hair ? tinted(bodyBase_, bodyMask_, t, skinTex_) : bodyBase_;
    if (!other) return;
    t.atlas = false;
    t.thin = true;
    t.skin = look.skin > 0;
    t.hair = look.hair > 0;
    set(t.skinFrom, headSkin_);
    set(t.hairFrom, headHair_);
    if (FigurePart* p = find(fig, "head")) p->texBase = tinted(p->owned[0], p->texMask, t, headTex_);
    t.thin = t.skin = false;
    if (FigurePart* p = find(fig, "strands")) p->texBase = t.hair ? tinted(p->owned[0], 0, t, hairTex_) : p->owned[0];
}

// Another head on the same neck (figure/tools/make_heads.py).
bool Wardrobe::putHead(FigureMesh& fig, const Look& look, const std::string& looksDir, std::string* err) {
    const std::string want = tumbler::heads(look.body)[size_t(look.head)].file;
    if (want == headFile_) return true;
    FigureMesh next;
    if (!want.empty() && !next.load(looksDir + "/" + want + ".glb", err)) return false;
    FigureMesh old;
    for (size_t i = 0; i < fig.parts.size();) {
        if (fig.parts[i].name == "head" || fig.parts[i].name == "strands") { old.parts.push_back(fig.parts[i]); fig.parts.erase(fig.parts.begin() + long(i)); }
        else ++i;
    }
    old.unload();
    headFile_ = want;
    bare_.clear();
    if (want.empty()) return true;
    auto three = [&](const char* key, float* to) {
        const size_t at = next.notes.find(std::string("\"") + key + "\"");
        const size_t open = at == std::string::npos ? at : next.notes.find('[', at);
        if (open == std::string::npos || std::sscanf(next.notes.c_str() + open, "[%f,%f,%f", to, to + 1, to + 2) != 3) { to[0] = 0.3f; to[1] = 0.17f; to[2] = 0.11f; }
        for (int c = 0; c < 3; ++c) to[c] = std::max(to[c], 0.002f);
    };
    three("skin", headSkin_);
    three("hair", headHair_);
    fig.parts.insert(fig.parts.end(), next.parts.begin(), next.parts.end());
    // his own head goes above the sloping cut; make_heads.py has the same numbers (CUT)
    const float z0 = look.body ? 1.464f : 1.480f, x0 = look.body ? -0.020f : 0.010f;
    const SkinSurface& s = fig.skin;
    bare_.assign(s.faces.size() / 3, 1);
    for (size_t f = 0; f < bare_.size(); ++f)
        for (int k = 0; k < 3; ++k) {
            const V p = at(s.pos, s.faces[f * 3 + size_t(k)]);
            if (p.z < z0 - 0.45f * (p.x - x0) + 0.006f) bare_[f] = 0;
        }
    return true;
}

bool Wardrobe::dress(FigureMesh& fig, ShoulderFix& fix, const Look& look, const std::string& looksDir, std::string* err) {
    if (built_ && look == worn_) return true;
    if (fig.skin.faces.empty() || !find(fig, "body")) { if (err) *err = "the figure has no body part"; return false; }
    if (!outfitProg_) {
        try {
            outfitProg_ = gfx::compileProgram(kOutfitVS, kOutfitFS);
            tintProg_ = gfx::compileProgram(kTintVS, kTintFS);
        } catch (const std::exception& e) { if (err) *err = e.what(); return false; }
        glGenVertexArrays(1, &quadVao_);
        glGenFramebuffers(1, &fbo_);
        white_ = sheet(GL_RGBA8, 1, 1);
        const unsigned char one[4] = {255, 255, 255, 255};
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, one);
    }
    const Keep keep;
    if (!built_) { glbBodyFaces_ = find(fig, "body")->count; build(fig); }
    if (!putHead(fig, look, looksDir, err)) return false;
    tint(fig, look, looksDir);
    sew(fig, fix, look);
    worn_ = look;
    return true;
}
