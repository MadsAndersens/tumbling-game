#include "hud.hpp"
#include "platform.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stb_truetype.h>

namespace {
const char* kVS = R"GLSL(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aCol;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec4 aBox;
layout(location = 4) in float aKind;
uniform vec2 uSize;
out vec4 vCol;
out vec2 vUv;
flat out vec4 vBox;
flat out float vKind;
void main() {
    vCol = aCol; vUv = aUv; vBox = aBox; vKind = aKind;
    gl_Position = vec4(aPos.x / uSize.x * 2.0 - 1.0, 1.0 - aPos.y / uSize.y * 2.0, 0.0, 1.0);
}
)GLSL";
const char* kFS = R"GLSL(
in vec4 vCol;
in vec2 vUv;
flat in vec4 vBox;
flat in float vKind;
uniform sampler2D uAtlas;
out vec4 fragColor;
void main() {
    float a = 1.0;
    float d = texture(uAtlas, vUv).r;
    float w = max(fwidth(d), 1e-4);
    if (vKind > 1.5) {
        vec2 q = abs(vUv) - vBox.xy + vBox.z;
        float e = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - vBox.z;
        a = clamp(0.5 - e, 0.0, 1.0);
        if (vBox.w > 0.0) a *= clamp(0.5 + e + vBox.w, 0.0, 1.0);
    } else if (vKind > 0.5) {
        a = clamp((d - 0.5) / w * 0.9 + 0.5, 0.0, 1.0);
    }
    fragColor = vec4(vCol.rgb, vCol.a * a);
}
)GLSL";

constexpr int kFirst = 32, kLatin = 256;
// beyond Latin-1: dashes, quotes, ellipsis, minus
constexpr int kExtra[] = {0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2026, 0x2212};
constexpr int kGlyphs = kLatin - kFirst + int(sizeof kExtra / sizeof *kExtra);
constexpr float kEm = 56, kPad = 7;    // pixels of an em in the atlas, and of the field around a glyph
constexpr int kAtlas = 2048;

int slot(int cp) {
    if (cp >= kFirst && cp < kLatin) return cp - kFirst;
    for (int i = 0; i < int(sizeof kExtra / sizeof *kExtra); ++i) if (kExtra[i] == cp) return kLatin - kFirst + i;
    return '?' - kFirst;
}
int codepoint(int i) { return i < kLatin - kFirst ? i + kFirst : kExtra[i - (kLatin - kFirst)]; }

// next UTF-8 character
int next(const std::string& s, size_t& i) {
    const unsigned char c = s[i++];
    if (c < 0x80) return c;
    const int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    int cp = c & (0x3F >> n);
    for (int k = 0; k < n && i < s.size(); ++k) cp = (cp << 6) | (s[i++] & 0x3F);
    return cp;
}
constexpr float kUnitsPerEm = 10.f;    // text(): a capital of Barlow is 0.7 em, 7 units
}  // namespace

bool Hud::init() {
    prog_ = gfx::compileProgram(kVS, kFS);
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    const int size[] = {2, 4, 2, 4, 1};
    size_t at = 0;
    for (int i = 0; i < 5; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, size[i], GL_FLOAT, GL_FALSE, sizeof(V), (void*)(at * sizeof(float)));
        at += size[i];
    }
    glBindVertexArray(0);

    static const char* files[] = {"Barlow_600SemiBold.ttf", "BarlowCondensed_600SemiBold.ttf", "BarlowCondensed_800ExtraBold_Italic.ttf"};
    std::vector<unsigned char> px(size_t(kAtlas) * kAtlas, 0);
    int ax = 1, ay = 1, row = 0;
    for (int k = 0; k < 3; ++k) {
        Font& f = font_[k];
        const std::string path = platform::gameFile(std::string("fonts/") + files[k]);
        std::ifstream in(path, std::ios::binary);
        f.data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        stbtt_fontinfo info;
        if (f.data.empty() || !stbtt_InitFont(&info, f.data.data(), 0)) { std::fprintf(stderr, "cannot read %s\n", path.c_str()); return false; }
        const float sc = stbtt_ScaleForMappingEmToPixels(&info, kEm);
        f.glyphs.resize(kGlyphs);
        std::vector<int> id(kGlyphs);
        for (int i = 0; i < kGlyphs; ++i) {
            Glyph& g = f.glyphs[i];
            id[i] = stbtt_FindGlyphIndex(&info, codepoint(i));
            int adv, lsb;
            stbtt_GetGlyphHMetrics(&info, id[i], &adv, &lsb);
            g.adv = adv * sc / kEm;
            int w, h, x0, y0;
            unsigned char* sdf = stbtt_GetGlyphSDF(&info, sc, id[i], int(kPad), 128, 128.f / kPad, &w, &h, &x0, &y0);
            if (!sdf) continue;   // a space
            if (ax + w + 1 > kAtlas) { ax = 1; ay += row + 1; row = 0; }
            if (ay + h + 1 > kAtlas) { std::fprintf(stderr, "font atlas is full\n"); stbtt_FreeSDF(sdf, nullptr); return false; }
            for (int y = 0; y < h; ++y) std::copy(sdf + y * w, sdf + (y + 1) * w, px.begin() + (ay + y) * size_t(kAtlas) + ax);
            stbtt_FreeSDF(sdf, nullptr);
            g.has = true;
            g.u0 = float(ax) / kAtlas; g.v0 = float(ay) / kAtlas; g.u1 = float(ax + w) / kAtlas; g.v1 = float(ay + h) / kAtlas;
            g.x0 = x0 / kEm; g.y0 = y0 / kEm; g.x1 = (x0 + w) / kEm; g.y1 = (y0 + h) / kEm;
            ax += w + 1;
            row = std::max(row, h);
        }
        f.kern.assign(size_t(kGlyphs) * kGlyphs, 0);
        const int ascii = 127 - kFirst;
        for (int a = 0; a < ascii; ++a)
            for (int b = 0; b < ascii; ++b) f.kern[size_t(a) * kGlyphs + b] = stbtt_GetGlyphKernAdvance(&info, id[a], id[b]) * sc / kEm;
    }
    glGenTextures(1, &atlas_);
    glBindTexture(GL_TEXTURE_2D, atlas_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kAtlas, kAtlas, 0, GL_RED, GL_UNSIGNED_BYTE, px.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

void Hud::begin(int w, int h) { w_ = w; h_ = h; tri_.clear(); }

const Hud::Glyph& Hud::glyph(const Font& f, int cp) const { return f.glyphs[slot(cp)]; }

void Hud::quad(const V (&v)[4]) { tri_.insert(tri_.end(), {v[0], v[1], v[2], v[0], v[2], v[3]}); }

float Hud::type(float x, float y, const std::string& s, float px, Face face, Ink c, Align al) {
    const Font& f = font_[int(face)];
    const float w = width(s, px, face);
    if (al == Align::Center) x -= w / 2;
    if (al == Align::Right) x -= w;
    int prev = -1;
    for (size_t i = 0; i < s.size();) {
        const int k = slot(next(s, i));
        const Glyph& g = f.glyphs[k];
        if (prev >= 0) x += f.kern[size_t(prev) * kGlyphs + k] * px;
        if (g.has) {
            const float x0 = x + g.x0 * px, x1 = x + g.x1 * px, y0 = y + g.y0 * px, y1 = y + g.y1 * px;
            const V v[4] = {{x0, y0, c.r, c.g, c.b, c.a, g.u0, g.v0, 0, 0, 0, 0, 1}, {x1, y0, c.r, c.g, c.b, c.a, g.u1, g.v0, 0, 0, 0, 0, 1},
                            {x1, y1, c.r, c.g, c.b, c.a, g.u1, g.v1, 0, 0, 0, 0, 1}, {x0, y1, c.r, c.g, c.b, c.a, g.u0, g.v1, 0, 0, 0, 0, 1}};
            quad(v);
        }
        x += g.adv * px;
        prev = k;
    }
    return w;
}

float Hud::width(const std::string& s, float px, Face face) const {
    const Font& f = font_[int(face)];
    float w = 0;
    int prev = -1;
    for (size_t i = 0; i < s.size();) {
        const int k = slot(next(s, i));
        if (prev >= 0) w += f.kern[size_t(prev) * kGlyphs + k];
        w += f.glyphs[k].adv;
        prev = k;
    }
    return w * px;
}

std::vector<std::string> Hud::wrap(const std::string& s, float w, float px, Face f) const {
    std::vector<std::string> out;
    std::string cur;
    for (size_t i = 0; i < s.size();) {
        const size_t e = std::min(s.find(' ', i), s.size());
        const std::string word = s.substr(i, e - i), tryIt = cur.empty() ? word : cur + " " + word;
        if (!cur.empty() && width(tryIt, px, f) > w) { out.push_back(cur); cur = word; }
        else cur = tryIt;
        i = e + 1;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

void Hud::box(float x, float y, float w, float h, float rad, Ink c) { frame(x, y, w, h, rad, 0, c); }

void Hud::frame(float x, float y, float w, float h, float rad, float ln, Ink c) {
    if (w <= 0 || h <= 0) return;
    const float hw = w / 2, hh = h / 2, cx = x + hw, cy = y + hh;
    rad = std::min({rad, hw, hh});
    V v[4];
    const float sx[] = {-1, 1, 1, -1}, sy[] = {-1, -1, 1, 1};
    for (int i = 0; i < 4; ++i) {
        const float dx = sx[i] * (hw + 1), dy = sy[i] * (hh + 1);   // a pixel more for the soft edge
        v[i] = {cx + dx, cy + dy, c.r, c.g, c.b, c.a, dx, dy, hw, hh, rad, ln, 2};
    }
    quad(v);
}

void Hud::line(float x0, float y0, float x1, float y1, float w, Ink c) {
    const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
    const float ux = len > 1e-4f ? dx / len : 1, uy = len > 1e-4f ? dy / len : 0;
    const float hw = (len + w) / 2, hh = w / 2, cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    V v[4];
    const float sx[] = {-1, 1, 1, -1}, sy[] = {-1, -1, 1, 1};
    for (int i = 0; i < 4; ++i) {
        const float a = sx[i] * (hw + 1), b = sy[i] * (hh + 1);
        v[i] = {cx + a * ux - b * uy, cy + a * uy + b * ux, c.r, c.g, c.b, c.a, a, b, hw, hh, hh, 0, 2};
    }
    quad(v);
}

void Hud::triangle(float x0, float y0, float x1, float y1, float x2, float y2, Ink c) {
    auto p = [&](float x, float y) { return V{x, y, c.r, c.g, c.b, c.a, 0, 0, 0, 0, 0, 0, 0}; };
    tri_.insert(tri_.end(), {p(x0, y0), p(x1, y1), p(x2, y2)});
}

void Hud::shade(float x, float y, float w, float h, Ink l, Ink r) {
    const V v[4] = {{x, y, l.r, l.g, l.b, l.a, 0, 0, 0, 0, 0, 0, 0}, {x + w, y, r.r, r.g, r.b, r.a, 0, 0, 0, 0, 0, 0, 0},
                    {x + w, y + h, r.r, r.g, r.b, r.a, 0, 0, 0, 0, 0, 0, 0}, {x, y + h, l.r, l.g, l.b, l.a, 0, 0, 0, 0, 0, 0, 0}};
    quad(v);
}

float Hud::keycapWidth(float h, const std::string& key) const {
    if (key == "Space") return h * 3.6f;
    if (key == "Left" || key == "Right" || key == "Up" || key == "Down" || key.size() == 1) return h;
    return width(key, h * 0.52f, Face::Body) + h * 0.7f;
}

float Hud::keycap(float x, float y, float h, const std::string& key, bool down, float al) {
    const float w = keycapWidth(h, key), lip = h * 0.10f, r = h * 0.18f;
    const Ink cap = down ? Ink{1.0f, 0.72f, 0.15f, al} : Ink{0.97f, 0.96f, 1.0f, al};
    const Ink side = down ? Ink{0.70f, 0.46f, 0.04f, al} : Ink{0.62f, 0.60f, 0.72f, al}, ink{0.11f, 0.09f, 0.25f, al};
    if (!down) box(x, y + lip, w, h, r, side);
    const float ty = down ? y + lip : y;
    box(x, ty, w, h, r, cap);
    const float cx = x + w / 2, cy = ty + h / 2, a = h * 0.2f;
    if (key == "Left") triangle(cx - a, cy, cx + a * 0.7f, cy - a, cx + a * 0.7f, cy + a, ink);
    else if (key == "Right") triangle(cx + a, cy, cx - a * 0.7f, cy - a, cx - a * 0.7f, cy + a, ink);
    else if (key == "Up") triangle(cx, cy - a, cx - a, cy + a * 0.7f, cx + a, cy + a * 0.7f, ink);
    else if (key == "Down") triangle(cx, cy + a, cx - a, cy - a * 0.7f, cx + a, cy - a * 0.7f, ink);
    else type(cx, cy + h * 0.18f, key, h * 0.52f, Face::Body, ink, Align::Center);
    return w;
}

void Hud::panel(float x, float y, float w, float h, float r, float g, float b, float a) {
    const bool full = w >= w_ * 0.98f || h >= h_ * 0.98f;
    box(x, y, w, h, full ? 0 : std::min(h_ / 180.f, std::min(w, h) * 0.3f), {r, g, b, a});
}

void Hud::text(float x, float y, const std::string& s, float scale, float r, float g, float b, float a) {
    type(x, y + 7 * scale, s, kUnitsPerEm * scale, Face::Body, {r, g, b, a});
}

float Hud::textWidth(const std::string& s, float scale) const { return width(s, kUnitsPerEm * scale, Face::Body); }

void Hud::end() {
    if (tri_.empty()) return;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(prog_);
    glUniform2f(glGetUniformLocation(prog_, "uSize"), float(w_), float(h_));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlas_);
    glUniform1i(glGetUniformLocation(prog_, "uAtlas"), 0);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, tri_.size() * sizeof(V), tri_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, GLsizei(tri_.size()));
    glDisable(GL_BLEND);
}
