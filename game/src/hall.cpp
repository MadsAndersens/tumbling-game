// The competition hall, after the 2025 (end-on) and 2026 (side) Worlds
// broadcasts: stage with a printed wave wall and a ribbon sculpture, the
// trampoline podium, double mini, LED boards, judges, stands, rig.
// All names and marks are made up. The pictures come from
// game/tools/make_hall_textures.py. Everything is merged into a few meshes by
// surface, so the whole hall is about twenty draw calls.
#include "hall.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "stb_image.h"
#include "platform.hpp"

using namespace gfx;

namespace {

constexpr float F = kFloorZ;
constexpr float kPi = 3.14159265f;
constexpr float kCeiling = 13.6f;
constexpr float kTrussZ = 11.0f;

GLuint loadTexture(const char* name, bool repeat) {
    const std::string path = platform::gameFile(std::string("assets/hall/") + name);
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 4);
    static unsigned char grey[4] = {90, 90, 100, 255};
    if (!px) { std::fprintf(stderr, "hall: cannot read %s\n", path.c_str()); w = h = 1; }
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px ? px : grey);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    GLfloat most = 1.f;
    glGetFloatv(0x84FF /* GL_MAX_TEXTURE_MAX_ANISOTROPY */, &most);
    if (glGetError() == GL_NO_ERROR && most > 1.f) glTexParameterf(GL_TEXTURE_2D, 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY */, std::min(most, 8.f));
    if (px) stbi_image_free(px);
    return t;
}

float rnd(int n) { const float s = std::sin(float(n) * 12.9898f) * 43758.547f; return s - std::floor(s); }

// Texture rectangle, v = 0 at the top of the picture.
struct UV { float u0, v0, u1, v1; };

// Mesh builder with a placement (turn about z, then move) and the shapes the hall is made of.
struct Geo : MeshBuilder {
    float cs = 1, sn = 0;
    V3 at;
    void place(V3 p = {}, float yaw = 0) { at = p; cs = std::cos(yaw); sn = std::sin(yaw); }
    V3 dir(V3 a) const { return {a.x * cs - a.y * sn, a.x * sn + a.y * cs, a.z}; }

    unsigned vert(V3 p, V3 n, V3 c, float u = 0, float t = 0) {
        const V3 q = dir(p) + at, m = dir(n);
        v.push_back(Vertex{{q.x, q.y, q.z}, {m.x, m.y, m.z}, {c.x, c.y, c.z}, {u, t}});
        return unsigned(v.size() - 1);
    }
    // Triangle turned so that its front is on the side of its normals.
    void tri(unsigned a, unsigned b, unsigned c) {
        auto P = [&](unsigned k) { return V3{v[k].p[0], v[k].p[1], v[k].p[2]}; };
        auto N = [&](unsigned k) { return V3{v[k].n[0], v[k].n[1], v[k].n[2]}; };
        if (dot(cross(P(b) - P(a), P(c) - P(a)), N(a) + N(b) + N(c)) < 0) std::swap(b, c);
        i.insert(i.end(), {a, b, c});
    }
    void quad4(unsigned a, unsigned b, unsigned c, unsigned d) { tri(a, b, c); tri(a, c, d); }

    // Flat rectangle from corner o along r (right as seen) and u (up), front on the side of r x u.
    void panel(V3 o, V3 r, V3 u, UV t, V3 c = {1, 1, 1}) {
        const V3 n = normalize(cross(r, u));
        const unsigned a = vert(o, n, c, t.u0, t.v1), b = vert(o + r, n, c, t.u1, t.v1), d = vert(o + r + u, n, c, t.u1, t.v0), e = vert(o + u, n, c, t.u0, t.v0);
        quad4(a, b, d, e);
    }
    void flat(float x0, float y0, float x1, float y1, float z, V3 c) { panel({x0, y0, z}, {x1 - x0, 0, 0}, {0, y1 - y0, 0}, {0, 0, 0, 0}, c); }

    // Box without bevels, given by a corner and three edges (any directions).
    void prism(V3 o, V3 a, V3 b, V3 c, V3 col) {
        const V3 mid = o + (a + b + c) * 0.5f;
        auto face = [&](V3 p, V3 e, V3 f) {
            V3 n = normalize(cross(e, f));
            if (dot(n, p + (e + f) * 0.5f - mid) < 0) n = -n;
            const float eu = length(e) * 0.5f, fv = length(f) * 0.5f;
            quad4(vert(p, n, col, 0, 0), vert(p + e, n, col, eu, 0), vert(p + e + f, n, col, eu, fv), vert(p + f, n, col, 0, fv));
        };
        face(o, a, b); face(o + c, a, b); face(o, b, c); face(o + a, b, c); face(o, a, c); face(o + b, a, c);
    }
    void block(V3 lo, V3 hi, V3 col) { prism(lo, {hi.x - lo.x, 0, 0}, {0, hi.y - lo.y, 0}, {0, 0, hi.z - lo.z}, col); }

    // Rounded pad: box with bevelled, smoothly shaded edges. o = corner, edges a, b, c.
    void pad(V3 o, V3 a, V3 b, V3 c, float r, V3 col) {
        const float la = length(a), lb = length(b), lc = length(c);
        r = std::min(r, 0.49f * std::min(la, std::min(lb, lc)));
        const V3 A = a * (1 / la), B = b * (1 / lb), C = c * (1 / lc);
        unsigned id[8][3];
        const float jig = 0.37f * o.x + 0.21f * o.y;      // pads don't all show the same creases
        for (int k = 0; k < 8; ++k) {
            const int s[3] = {k & 1, (k >> 1) & 1, (k >> 2) & 1};
            const float L[3] = {la, lb, lc};
            const V3 E[3] = {A, B, C};
            for (int ax = 0; ax < 3; ++ax) {
                V3 p = o;
                float w[3];
                for (int j = 0; j < 3; ++j) { w[j] = s[j] ? L[j] : 0.f; if (j != ax) w[j] += s[j] ? -r : r; p += E[j] * w[j]; }
                const int u = ax == 0 ? 1 : 0, t = ax == 2 ? 1 : 2;
                id[k][ax] = vert(p, E[ax] * (s[ax] ? 1.f : -1.f), col, w[u] * 0.5f + jig, w[t] * 0.5f + jig * 1.7f);
            }
        }
        auto K = [](int ax, int sa, int u, int su, int t, int st) { return (sa << ax) | (su << u) | (st << t); };
        for (int ax = 0; ax < 3; ++ax) {
            const int u = (ax + 1) % 3, t = (ax + 2) % 3;
            for (int s = 0; s < 2; ++s)                    // faces
                quad4(id[K(ax, s, u, 0, t, 0)][ax], id[K(ax, s, u, 1, t, 0)][ax], id[K(ax, s, u, 1, t, 1)][ax], id[K(ax, s, u, 0, t, 1)][ax]);
            for (int su = 0; su < 2; ++su) for (int st = 0; st < 2; ++st) {   // edges along ax
                const int p = K(ax, 0, u, su, t, st), q = K(ax, 1, u, su, t, st);
                quad4(id[p][u], id[q][u], id[q][t], id[p][t]);
            }
        }
        for (int k = 0; k < 8; ++k) tri(id[k][0], id[k][1], id[k][2]);
    }
    void padBox(V3 lo, V3 hi, float r, V3 col) { pad(lo, {hi.x - lo.x, 0, 0}, {0, hi.y - lo.y, 0}, {0, 0, hi.z - lo.z}, r, col); }

    // Round bar.
    void tube(V3 a, V3 b, float r, V3 col, int n = 6, bool caps = false) {
        const V3 d = normalize(b - a);
        const V3 s = normalize(cross(d, std::fabs(d.z) > 0.9f ? V3{1, 0, 0} : V3{0, 0, 1})), t = cross(d, s);
        const unsigned b0 = unsigned(v.size());
        for (int k = 0; k <= n; ++k) {
            const float q = 2 * kPi * k / n;
            const V3 m = s * std::cos(q) + t * std::sin(q);
            vert(a + m * r, m, col); vert(b + m * r, m, col);
        }
        for (int k = 0; k < n; ++k) quad4(b0 + 2 * k, b0 + 2 * k + 1, b0 + 2 * k + 3, b0 + 2 * k + 2);
        if (caps) { disc(a, -d, r, col, n); disc(b, d, r, col, n); }
    }
    void path(const std::vector<V3>& p, float r, V3 col, int n = 6) { for (size_t k = 1; k < p.size(); ++k) tube(p[k - 1], p[k], r, col, n); }
    void disc(V3 c, V3 d, float r, V3 col, int n = 12) {
        const V3 s = normalize(cross(d, std::fabs(d.z) > 0.9f ? V3{1, 0, 0} : V3{0, 0, 1})), t = cross(d, s);
        const unsigned m = vert(c, d, col);
        for (int k = 0; k <= n; ++k) { const float q = 2 * kPi * k / n; vert(c + (s * std::cos(q) + t * std::sin(q)) * r, d, col); }
        for (int k = 0; k < n; ++k) tri(m, m + 1 + k, m + 2 + k);
    }
};

// ---- condensed block letters, as flat shapes (sharp at any distance)
// Reading direction r and up direction u are unit vectors; h = letter height.
struct Lettering {
    Geo& g; V3 o, r, u, n; float w, h, stem, bar; V3 col; float x = 0;
    V3 P(float a, float b) const { return o + r * (x + a) + u * b; }
    void q(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3) {
        g.quad4(g.vert(P(x0, y0), n, col), g.vert(P(x1, y1), n, col), g.vert(P(x2, y2), n, col), g.vert(P(x3, y3), n, col));
    }
    void box(float x0, float y0, float x1, float y1) { q(x0, y0, x1, y0, x1, y1, x0, y1); }
    // part of an oval ring about (cx, cy), outer radii rx, ry; angles in degrees
    void ring(float cx, float cy, float rx, float ry, float a0, float a1) {
        const int k = 12;
        for (int j = 0; j < k; ++j) {
            const float p = (a0 + (a1 - a0) * j / k) * kPi / 180, s = (a0 + (a1 - a0) * (j + 1) / k) * kPi / 180;
            const float ix = rx - stem, iy = ry - bar;
            q(cx + ix * std::cos(p), cy + iy * std::sin(p), cx + rx * std::cos(p), cy + ry * std::sin(p),
              cx + rx * std::cos(s), cy + ry * std::sin(s), cx + ix * std::cos(s), cy + iy * std::sin(s));
        }
    }
    void bowl(float y0, float y1) {   // right half of a D between two heights
        const float ry = std::min((y1 - y0) / 2, w * 0.55f), c = w * 0.45f, rx = w - c;
        box(stem * 0.5f, y0, c, y0 + bar); box(stem * 0.5f, y1 - bar, c, y1);
        ring(c, y0 + ry, rx, ry, -90, 0); ring(c, y1 - ry, rx, ry, 0, 90);
        if (y1 - y0 > 2 * ry) box(w - stem, y0 + ry, w, y1 - ry);
    }
    void glyph(char c) {
        const float ry = w * 0.55f, m = w / 2, s = stem;
        float adv = w;
        switch (c) {
            case 'T': box(0, h - bar, w, h); box(m - s / 2, 0, m + s / 2, h); break;
            case 'U': box(0, ry, s, h); box(w - s, ry, w, h); ring(m, ry, m, ry, 180, 360); break;
            case 'O': box(0, ry, s, h - ry); box(w - s, ry, w, h - ry); ring(m, ry, m, ry, 180, 360); ring(m, h - ry, m, ry, 0, 180); break;
            case 'G': box(0, ry, s, h - ry); box(w - s, ry, w, h * 0.5f); box(m, h * 0.5f - bar, w, h * 0.5f); box(w - s, h - ry - bar * .7f, w, h - ry);
                      ring(m, ry, m, ry, 180, 360); ring(m, h - ry, m, ry, 0, 180); break;
            case 'M': { const float W = w * 1.3f; box(0, 0, s, h); box(W - s, 0, W, h);
                      q(s * .35f, h, W / 2 - s * .5f, h * .22f, W / 2 + s * .5f, h * .22f, s * 1.3f, h); q(W - s * 1.3f, h, W / 2 - s * .5f, h * .22f, W / 2 + s * .5f, h * .22f, W - s * .35f, h); adv = W; break; }
            case 'W': { const float W = w * 1.35f; q(0, h, s, h, W * .3f + s * .5f, 0, W * .3f - s * .5f, 0); q(W, h, W - s, h, W * .7f - s * .5f, 0, W * .7f + s * .5f, 0);
                      q(W * .5f - s * .45f, h * .8f, W * .5f + s * .45f, h * .8f, W * .3f + s * .5f, 0, W * .3f - s * .4f, 0); q(W * .5f - s * .45f, h * .8f, W * .5f + s * .45f, h * .8f, W * .7f + s * .4f, 0, W * .7f - s * .5f, 0); adv = W; break; }
            case 'N': box(0, 0, s, h); box(w - s, 0, w, h); q(0, h, w - s, 0, w, 0, s, h); break;
            case 'B': box(0, 0, s, h); bowl(0, h * 0.53f + bar * .25f); bowl(h * 0.53f - bar * .5f, h); break;
            case 'D': box(0, 0, s, h); bowl(0, h); break;
            case 'P': box(0, 0, s, h); bowl(h * 0.42f, h); break;
            case 'R': box(0, 0, s, h); bowl(h * 0.45f, h); q(m - s * .3f, h * .47f, w - s, 0, w, 0, m + s * .7f, h * .47f); break;
            case 'L': box(0, 0, s, h); box(0, 0, w * .9f, bar); adv = w * .9f; break;
            case 'E': box(0, 0, s, h); box(0, 0, w * .92f, bar); box(0, h - bar, w * .92f, h); box(0, h * .5f - bar / 2, w * .84f, h * .5f + bar / 2); adv = w * .92f; break;
            case 'A': q(0, 0, s, 0, m + s * .5f, h, m - s * .5f, h); q(w - s, 0, w, 0, m + s * .5f, h, m - s * .5f, h); box(w * .2f, h * .2f, w * .8f, h * .2f + bar * .9f); break;
            case 'I': box(0, 0, s, h); adv = s; break;
            default: adv = w * .5f; break;
        }
        x += adv + w * 0.16f;
    }
    void write(const char* t) { for (; *t; ++t) glyph(*t); }
};
void letters(Geo& g, const char* t, V3 o, V3 r, V3 u, float w, float h, float heavy, V3 col) {
    Lettering l{g, o, r, u, normalize(cross(r, u)), w, h, w * heavy, w * heavy * 0.95f, col};
    l.write(t);
}

// ---- colours
const V3 kPadBlue = srgb(0.13f, 0.33f, 0.80f), kPadDark = srgb(0.09f, 0.22f, 0.62f), kNavy = srgb(0.10f, 0.16f, 0.42f);
const V3 kPale = srgb(0.72f, 0.81f, 0.92f), kSteel = srgb(0.66f, 0.68f, 0.71f), kBlack = srgb(0.045f, 0.045f, 0.055f);
const V3 kWhite = srgb(0.92f, 0.92f, 0.93f), kCase = srgb(0.09f, 0.09f, 0.11f);

// Meshes by surface; each becomes one piece.
struct Parts {
    Geo print;      // flat on the floor: strips, words, seams
    Geo matt;       // painted wood, plastic, cloth
    Geo vinyl;      // pads and mats (vinyl texture x colour)
    Geo steel;      // tubes, frames
    Geo dark;       // black equipment
    Geo bed;        // trampoline beds
    Geo boards;     // boards.jpg, glowing
    Geo cloths;     // boards.jpg, printed (not lit from inside)
    Geo screens;    // screens.jpg, glowing
    Geo flags;      // screens.jpg, printed
    Geo wall;       // stage_wall.jpg
    Geo curtain;    // curtain.jpg
    Geo ribbon;     // the sculpture (vinyl texture x colour, lit)
    Geo drape;      // plain black cloth round the hall
    Geo stands, seats, rig, lamps;
};

// rows of boards.jpg; the picture repeats every 16 heights along the board
constexpr float kRowV = 0.25f;
UV boardUV(int row, float along0, float along1, float height) {
    const float p = 16.f * height;
    return {along0 / p, row * kRowV + 0.004f, along1 / p, (row + 1) * kRowV - 0.004f};
}
// pixel rectangle of screens.jpg (2048 x 1024)
UV shot(float x, float y, float w, float h) { return {(x + 1.5f) / 2048, (y + 1.5f) / 1024, (x + w - 1.5f) / 2048, (y + h - 1.5f) / 1024}; }
const UV kScore = shot(0, 0, 1024, 576), kEvent = shot(1024, 0, 1024, 576), kGo = shot(960, 576, 512, 320), kSmall = shot(1472, 576, 576, 320), kTrail = shot(960, 896, 1088, 128);

// ------------------------------------------------------------------ stage end
// Outline of the wave wall above the floor (as in make_hall_textures.py).
float stageTop(float y) {
    auto g = [&](float c, float s) { return std::exp(-((y - c) / s) * ((y - c) / s)); };
    return 2.0f + 3.05f * g(-7.2f, 5.2f) + 1.95f * g(9.6f, 5.0f);
}

void stageEnd(Parts& p) {
    // pleated curtain 32 m wide
    {
        const float x = -49.6f, z1 = F + 13.f;
        const int n = 760;
        const V3 w{1, 1, 1};
        unsigned prev[2] = {};
        for (int k = 0; k <= n; ++k) {
            const float t = float(k) / n, y = -16.f + 32.f * t;
            const float ph = y * 2 * kPi / 0.42f + 1.6f * std::sin(y * 0.9f) + 0.9f * std::sin(y * 2.3f + 1.f);
            const float dx = 0.10f * std::sin(ph), sl = 0.10f * 2 * kPi / 0.42f * std::cos(ph) * 0.7f;
            const V3 nn = normalize({1, -sl, 0});
            const unsigned a = p.curtain.vert({x + dx, y, F}, nn, w, t, 1), b = p.curtain.vert({x + dx, y, z1}, nn, w, t, 0);
            if (k) p.curtain.quad4(prev[0], a, b, prev[1]);
            prev[0] = a; prev[1] = b;
        }
    }
    // wave wall with a visible edge
    {
        const float x = -47.6f, d = 0.16f, H = 5.6f;
        const int n = 180;
        const V3 rim = srgb(0.93f, 0.74f, 0.98f);
        unsigned q[4] = {};
        for (int k = 0; k <= n; ++k) {
            const float t = float(k) / n, y = -14.f + 28.f * t, h = stageTop(y);
            const float sl = (stageTop(y + .01f) - stageTop(y - .01f)) / .02f;
            const V3 up = normalize({0, -sl, 1});
            // darker and bluer straight behind the track, so that he stands out from the end camera
            const float calm = std::exp(-y * y / 14.f);
            const V3 w{1 - 0.72f * calm, 1 - 0.58f * calm, 1 - 0.45f * calm};
            const float vt = 1 - (h - 0.03f) / H;
            const unsigned a = p.wall.vert({x, y, F}, {1, 0, 0}, w, t, 1), b = p.wall.vert({x, y, F + h}, {1, 0, 0}, w, t, 1 - h / H);
            const unsigned c = p.wall.vert({x, y, F + h}, up, rim, t, vt), e = p.wall.vert({x - d, y, F + h}, up, rim, t, vt);
            if (k) { p.wall.quad4(q[0], a, b, q[1]); p.wall.quad4(q[2], c, e, q[3]); }
            q[0] = a; q[1] = b; q[2] = c; q[3] = e;
        }
        for (float y : {-14.f, 14.f}) p.dark.block({x - d, y - .01f, F}, {x - .005f, y + .01f, F + stageTop(y)}, kCase);
        // props that hold it up from behind, a light bar at its foot
        p.dark.block({x + 0.12f, -13.6f, F + 0.36f}, {x + 0.24f, 13.6f, F + 0.42f}, kCase);
    }
    // low stage, light-trail print on its front, grey-white steps, award blocks
    {
        const float x0 = -47.45f, x1 = kStageX1, z = kStageZ;
        const V3 top = srgb(0.62f, 0.58f, 0.55f);
        p.matt.padBox({x0, -12.6f, z - 0.05f}, {x1 + 0.03f, 12.6f, z}, 0.012f, top);
        p.dark.block({x0, -12.58f, F}, {x1 - 0.01f, 12.58f, z - 0.05f}, kCase);
        for (int k = 0; k < 3; ++k) p.boards.panel({x1, -12.57f + 8.38f * k, F + 0.01f}, {0, 8.38f, 0}, {0, 0, 0.29f}, boardUV(1, 0.2f, 0.2f + 4.4f, 0.29f), srgb(.75f, .75f, .8f));
        p.matt.padBox({x1, -5.4f, F}, {x1 + 0.42f, -3.3f, F + 0.18f}, 0.012f, top);
        p.matt.padBox({x1, 4.2f, F}, {x1 + 0.42f, 6.3f, F + 0.18f}, 0.012f, top);
        const V3 w = srgb(0.80f, 0.82f, 0.88f);
        p.matt.padBox({-46.9f, -7.55f, z}, {-46.0f, -6.45f, z + 0.60f}, 0.02f, w);
        p.matt.padBox({-46.9f, -8.7f, z}, {-46.0f, -7.57f, z + 0.42f}, 0.02f, w);
        p.matt.padBox({-46.9f, -6.43f, z}, {-46.0f, -5.3f, z + 0.28f}, 0.02f, w);
    }
}

// The ribbon: three strands bent along drawn points, each with a ridge along
// its middle, so one half is bright and the other dark from any side.
void ribbon(Parts& p) {
    struct K { float y, z, w; };
    auto strand = [&](const std::vector<K>& k, float x, V3 a0, V3 a1, V3 b0, V3 b1) {
        const int n = int(k.size()), sub = 20, total = (n - 1) * sub;
        auto cr = [&](float t, int f) {
            const int j = std::min(int(t), n - 2);
            const float u = t - j;
            auto g = [&](int q) { const K& e = k[std::clamp(q, 0, n - 1)]; return f == 0 ? e.y : (f == 1 ? e.z : e.w); };
            const float p0 = g(j - 1), p1 = g(j), p2 = g(j + 1), p3 = g(j + 2);
            return 0.5f * (2 * p1 + (p2 - p0) * u + (2 * p0 - 5 * p1 + 4 * p2 - p3) * u * u + (3 * p1 - p0 - 3 * p2 + p3) * u * u * u);
        };
        V3 q[5];
        V3 ca, cb;
        for (int s = 0; s <= total; ++s) {
            const float t = float(s) / sub, e = 0.02f;
            const V3 c{x, cr(t, 0), cr(t, 1)};
            const V3 d = normalize({0, cr(std::min(t + e, n - 1.f), 0) - cr(std::max(t - e, 0.f), 0), cr(std::min(t + e, n - 1.f), 1) - cr(std::max(t - e, 0.f), 1)});
            V3 o{0, -d.z, d.y};                               // across the band, in the picture plane
            const float w = std::max(0.02f, cr(t, 2)) * 0.5f, dep = 0.10f + 0.30f * w;
            const V3 r[5] = {c + o * w, c + o * (w * 0.12f) + V3{dep, 0, 0}, c - o * w, c - o * w - V3{0.10f, 0, 0}, c + o * w - V3{0.10f, 0, 0}};
            const V3 na = lerp(a0, a1, t / (n - 1)), nb = lerp(b0, b1, t / (n - 1));
            if (s) {
                auto face = [&](V3 A, V3 B, V3 C, V3 D, V3 c0, V3 c1) {
                    V3 m = normalize(cross(B - A, D - A));
                    if (dot(m, (A + B + C + D) * 0.25f - V3{x + 0.0f, c.y, c.z}) < 0) m = -m;
                    p.ribbon.quad4(p.ribbon.vert(A, m, c0, .1f, .1f), p.ribbon.vert(B, m, c1, .1f, .1f), p.ribbon.vert(C, m, c1, .1f, .1f), p.ribbon.vert(D, m, c0, .1f, .1f));
                };
                face(q[0], r[0], r[1], q[1], ca, na);
                face(q[1], r[1], r[2], q[2], cb, nb);
                face(q[2], r[2], r[3], q[3], cb, nb);
                face(q[4], r[4], r[0], q[0], cb, nb);
            }
            for (int m = 0; m < 5; ++m) q[m] = r[m];
            ca = na; cb = nb;
        }
    };
    const float Y = -9.9f, Z = 5.75f;                     // middle of the crossing
    auto P = [&](float px, float py, float w) { return K{Y + (px - 290) / 82.f, Z + (215 - py) / 82.f, w}; };   // from the photo's pixels
    const V3 silA = srgb(0.88f, 0.92f, 1.0f), silA2 = srgb(0.66f, 0.76f, 1.0f), silB = srgb(0.50f, 0.49f, 0.57f), silB2 = srgb(0.36f, 0.35f, 0.44f);
    const V3 redA = srgb(0.92f, 0.27f, 0.17f), redA2 = srgb(0.80f, 0.16f, 0.16f), redB = srgb(0.62f, 0.13f, 0.14f), redB2 = srgb(0.42f, 0.09f, 0.14f);
    const float x = -46.75f;
    strand({P(62, 118, .05f), P(8, 165, .40f), P(-14, 255, .72f), P(8, 350, .90f), P(78, 425, 1.0f), P(150, 412, .98f), P(205, 320, .85f), P(245, 215, .55f)}, x - 0.25f, redA2, redA, redB2, redB);
    strand({P(432, 105, .05f), P(520, 122, .50f), P(572, 190, .82f), P(545, 262, 1.0f), P(455, 272, 1.05f), P(360, 215, 1.0f), P(270, 150, .92f), P(180, 112, .88f), P(92, 128, .72f), P(30, 190, .45f), P(4, 280, .06f)}, x, silA2, silA, silB2, silB);
    strand({P(512, 95, .04f), P(440, 64, .46f), P(365, 62, .86f), P(296, 112, 1.12f), P(252, 205, 1.24f), P(218, 320, 1.34f), P(182, 430, 1.42f), P(140, 535, 1.46f)}, x + 0.30f, redB, redA, redB2, redA2);
    for (float px : {60.f, 270.f, 480.f}) p.dark.tube({x, Y + (px - 290) / 82.f, 7.0f}, {x, Y + (px - 290) / 82.f, 12.3f}, 0.012f, kBlack, 4);
}

// --------------------------------------------------------------- floor prints
void floorPrints(Parts& p) {
    const float z = F + 0.003f, zm = F + kSideMatTop + 0.003f;
    const V3 ink = srgb(0.27f, 0.265f, 0.27f), strip = srgb(0.47f, 0.46f, 0.46f), seam = srgb(0.60f, 0.585f, 0.56f);
    // dark strips along the track
    for (float s : {-1.f, 1.f}) p.print.flat(kHallStart + 4.0f, s > 0 ? 1.02f : -1.62f, -2.05f, s > 0 ? 1.62f : -1.02f, zm, strip);
    // words: up = +y, read from the start of the track (left to right as in the photo)
    letters(p.print, "TUMBLING", {-20.5f, 1.86f, zm}, {1, 0, 0}, {0, 1, 0}, 0.80f, 1.08f, 0.30f, ink);
    letters(p.print, "TRAMPOLINE", {-31.5f, -4.45f + 1.5f, zm}, {1, 0, 0}, {0, 1, 0}, 0.78f, 1.08f, 0.30f, ink);
    letters(p.print, "DOUBLE MINI", {-25.0f, 11.55f, z}, {1, 0, 0}, {0, 1, 0}, 0.80f, 1.10f, 0.30f, ink);
    // carpet seams, 2 m rolls laid across the hall outside the track
    for (float x = -43.f; x < 15.f; x += 2.f) {
        p.print.flat(x, 3.05f, x + 0.014f, 12.9f, z - .001f, seam);
        p.print.flat(x, -12.3f, x + 0.014f, -3.05f, z - .001f, seam);
    }
    for (float x = 8.f; x < 15.f; x += 2.f) p.print.flat(x, -3.0f, x + 0.014f, 3.0f, z - .001f, seam);
    // running strip of the double mini
    p.matt.padBox({-28.1f, 9.45f, F}, {-10.f, 10.55f, F + 0.035f}, 0.01f, srgb(0.62f, 0.78f, 0.93f));
}

// --------------------------------------------------------------- trampolines
void trampoline(Parts& p, float cx, float cy) {
    const float hx = 2.53f, hy = 1.46f, zf = F + 1.155f;     // frame, 1.155 m high
    const float bx = 2.14f, by = 1.07f;
    p.bed.panel({cx - bx, cy - by, zf - 0.02f}, {2 * bx, 0, 0}, {0, 2 * by, 0}, {0, 0, 1, 1});
    // springs: bright ticks between the bed and the pads
    for (int k = 0; k < 36; ++k) {
        const float x = cx - bx + 0.06f + (2 * bx - 0.12f) * k / 35.f;
        for (float s : {-1.f, 1.f}) p.steel.prism({x - .011f, cy + s * by, zf - 0.035f}, {.022f, 0, 0}, {0, s * 0.30f, 0.004f}, {0, 0, .018f}, kSteel);
    }
    for (int k = 0; k < 18; ++k) {
        const float y = cy - by + 0.06f + (2 * by - 0.12f) * k / 17.f;
        for (float s : {-1.f, 1.f}) p.steel.prism({cx + s * bx, y - .011f, zf - 0.035f}, {s * 0.30f, 0, 0.004f}, {0, .022f, 0}, {0, 0, .018f}, kSteel);
    }
    // frame pads
    for (float s : {-1.f, 1.f}) {
        p.vinyl.pad({cx - hx + 0.02f, cy + s * (by + 0.20f), zf + 0.005f}, {2 * hx - 0.04f, 0, 0}, {0, s * 0.34f, -0.02f}, {0, 0, 0.06f}, 0.025f, kPadBlue);
        p.vinyl.pad({cx + s * (bx + 0.20f), cy - hy, zf + 0.01f}, {s * 0.30f, 0, 0}, {0, 2 * hy, 0}, {0, 0, 0.06f}, 0.025f, kPadBlue);
        p.steel.tube({cx - hx, cy + s * hy, zf - 0.05f}, {cx + hx, cy + s * hy, zf - 0.05f}, 0.034f, kSteel, 8);
        p.steel.tube({cx + s * hx, cy - hy, zf - 0.05f}, {cx + s * hx, cy + hy, zf - 0.05f}, 0.034f, kSteel, 8);
        // folding legs: two raked legs a side onto a floor bar, chains across
        const float fx = cx + s * 1.45f, zb = F + 0.05f;
        for (float t : {-1.f, 1.f}) {
            const float y = cy + t * (hy - 0.04f), yb = cy + t * 1.18f;
            p.steel.tube({cx + s * 2.35f, y, zf - 0.06f}, {fx + s * 0.10f, yb, zb}, 0.030f, kSteel);
            p.steel.tube({cx + s * 0.75f, y, zf - 0.06f}, {fx - s * 0.10f, yb, zb}, 0.030f, kSteel);
            p.steel.tube({cx + s * 1.98f, y - t * .06f, zf - 0.34f}, {cx + s * 1.05f, y - t * .06f, zf - 0.34f}, 0.014f, kSteel, 5);
            p.steel.tube({fx, yb, zb}, {cx, yb, zb + 0.01f}, 0.022f, kSteel);
        }
        p.steel.tube({fx, cy - 1.34f, zb}, {fx, cy + 1.34f, zb}, 0.034f, kSteel, 8);
        p.steel.tube({fx, cy - 1.18f, zb}, {cx + s * 2.2f, cy + 1.2f, zf - 0.12f}, 0.013f, kSteel, 5);
        p.steel.tube({fx, cy + 1.18f, zb}, {cx + s * 2.2f, cy - 1.2f, zf - 0.12f}, 0.013f, kSteel, 5);
        // end deck: thick blue mat on its own legs
        const float d0 = cx + s * (hx + 0.02f), d1 = cx + s * 4.55f, zt = zf + 0.10f;
        p.vinyl.pad({d0, cy - 1.52f, zt - 0.26f}, {d1 - d0, 0, 0}, {0, 3.04f, 0}, {0, 0, 0.26f}, 0.035f, kPadBlue);
        p.vinyl.pad({d0, cy - 1.53f, zt - 0.275f}, {d1 - d0, 0, 0}, {0, 3.06f, 0}, {0, 0, 0.05f}, 0.02f, kPadDark);
        for (float t : {-1.f, 1.f}) {
            const float y = cy + t * 1.36f;
            p.steel.tube({cx + s * 4.35f, y, zt - 0.27f}, {cx + s * 4.35f, y, F + 0.02f}, 0.024f, kSteel);
            p.steel.tube({cx + s * 4.33f, y, zt - 0.30f}, {cx + s * 2.75f, y, F + 0.10f}, 0.018f, kSteel);
            p.steel.tube({cx + s * 2.75f, y, zt - 0.27f}, {cx + s * 2.75f, y, F + 0.02f}, 0.022f, kSteel);
            p.steel.tube({cx + s * 2.75f, y, zt - 0.30f}, {cx + s * 4.33f, y, F + 0.14f}, 0.014f, kSteel, 5);
        }
        p.steel.tube({cx + s * 4.35f, cy - 1.36f, F + 0.14f}, {cx + s * 4.35f, cy + 1.36f, zt - 0.32f}, 0.014f, kSteel, 5);
        p.steel.tube({cx + s * 4.35f, cy + 1.36f, F + 0.14f}, {cx + s * 4.35f, cy - 1.36f, zt - 0.32f}, 0.014f, kSteel, 5);
        p.steel.tube({cx + s * 4.35f, cy - 1.36f, F + 0.10f}, {cx + s * 4.35f, cy + 1.36f, F + 0.10f}, 0.018f, kSteel);
        // made-up name on the deck's outer end
        const V3 r = s > 0 ? V3{0, 1, 0} : V3{0, -1, 0};
        letters(p.print, "TUMBLE", {d1 + s * 0.004f, cy + (s > 0 ? 0.62f : -0.62f), zt - 0.185f}, r, {0, 0, 1}, 0.105f, 0.115f, 0.30f, kWhite);
    }
    letters(p.print, "POWER", {cx + 4.3f, cy + 1.525f, zf - 0.08f}, {-1, 0, 0}, {0, 0, 1}, 0.105f, 0.115f, 0.30f, kWhite);
    // upright pad at the frame's corner towards the track, white piping round it
    {
        const float x = cx - hx - 0.02f, y0 = cy + 1.56f, z0 = F + 0.27f, w = 0.80f, h = 1.02f, lean = -0.10f;
        const V3 o{x, y0, z0}, u{lean, 0, h}, r{0, w, 0};
        p.vinyl.pad(o, r, u, {-0.13f, 0, -0.013f}, 0.05f, kPadBlue);
        const float e = 0.035f;
        const V3 f{0.006f, 0, 0}, U = normalize(u);
        const V3 q[4] = {o + V3{0, e, 0} + U * e + f, o + V3{0, w - e, 0} + U * e + f, o + V3{0, w - e, 0} + u - U * e + f, o + V3{0, e, 0} + u - U * e + f};
        for (int k = 0; k < 4; ++k) p.matt.tube(q[k], q[(k + 1) % 4], 0.010f, kWhite, 5);
    }
}

void podium(Parts& p) {
    const float z1 = F + 0.25f;
    const V3 ringC = srgb(0.92f, 0.42f, 0.16f);
    auto slab = [&](float x0, float y0, float x1, float y1) {
        p.vinyl.padBox({x0 + .004f, y0 + .004f, F}, {x1 - .004f, y1 - .004f, z1 - 0.028f}, 0.012f, kNavy);
        p.vinyl.padBox({x0 + .004f, y0 + .004f, z1 - 0.030f}, {x1 - .004f, y1 - .004f, z1}, 0.012f, kPale);
    };
    const float ya = -4.8f, yb = -6.5f, yc = -10.15f, yd = -11.0f;
    for (float x = -42.f; x < -8.1f; x += 2.f) { slab(x, yb, x + 2, ya); slab(x, yd, x + 2, yc); }
    auto across = [&](float x0, float x1) { for (float x = x0; x < x1 - .1f; x += 2.f) { slab(x, (yb + yc) / 2, x + 2, yb); slab(x, yc, x + 2, (yb + yc) / 2); } };
    across(-10.f, -8.f); across(-28.f, -20.f); across(-42.f, -38.f);
    // ring grips and a small name along the edges that show
    auto grip = [&](V3 c, V3 n) { p.matt.disc(c + n * 0.004f, n, 0.062f, ringC, 14); p.dark.disc(c + n * 0.007f, n, 0.034f, kBlack, 12); };
    for (float x = -42.f; x < -8.1f; x += 2.f) {
        grip({x + 0.45f, ya, F + 0.115f}, {0, 1, 0}); grip({x + 1.55f, ya, F + 0.115f}, {0, 1, 0});
        if (int(x) % 4 == 0) letters(p.print, "TUMBLE", {x + 1.26f, ya + 0.003f, F + 0.075f}, {-1, 0, 0}, {0, 0, 1}, 0.07f, 0.085f, 0.28f, kWhite);
    }
    for (float y : {-5.2f, -7.3f, -9.4f}) grip({-8.f, y, F + 0.115f}, {1, 0, 0});
    letters(p.print, "TUMBLE", {-7.997f, -6.4f, F + 0.075f}, {0, 1, 0}, {0, 0, 1}, 0.075f, 0.09f, 0.28f, kWhite);
    letters(p.print, "TUMBLE", {-7.997f, -8.7f, F + 0.075f}, {0, 1, 0}, {0, 0, 1}, 0.075f, 0.09f, 0.28f, kWhite);
}

// ---------------------------------------------------------------- double mini
void doubleMini(Parts& p) {
    const float cy = 10.f;
    // run comes from +x: sloped part, then the flat bed, then the landing mats
    const V3 a{-28.6f, 0, F + 0.42f}, b{-29.9f, 0, F + 0.70f}, c{-31.6f, 0, F + 0.70f}, d{-32.4f, 0, F + 0.86f};
    const V3 pts[4] = {a, b, c, d};
    for (int k = 0; k < 3; ++k) {
        const V3 q0 = pts[k], q1 = pts[k + 1], e = q1 - q0;
        p.matt.panel({q0.x, cy - 0.46f, q0.z}, {0, 0.92f, 0}, e, {0, 0, 0, 0}, srgb(0.84f, 0.82f, 0.74f));
        for (float s : {-1.f, 1.f}) p.vinyl.pad({q0.x, cy + s * 0.50f, q0.z}, e, {0, s * 0.62f, -0.16f}, {0, 0, 0.055f}, 0.022f, kPadBlue);
        for (int j = 0; j < 9; ++j) for (float s : {-1.f, 1.f}) {
            const V3 m = q0 + e * ((j + .5f) / 9.f);
            p.steel.tube({m.x, cy + s * 0.46f, m.z}, {m.x, cy + s * 0.60f, m.z}, 0.010f, kSteel, 4);
        }
        for (float s : {-1.f, 1.f}) p.steel.tube({q0.x, cy + s * 0.62f, q0.z - .05f}, {q1.x, cy + s * 0.62f, q1.z - .05f}, 0.028f, kSteel);
    }
    p.matt.panel({-30.6f, cy - 0.46f, F + 0.703f}, {0, 0.92f, 0}, {-0.05f, 0, 0}, {}, srgb(.8f, .12f, .12f));
    p.vinyl.padBox({-28.65f, cy - 0.62f, F + 0.34f}, {-28.40f, cy + 0.62f, F + 0.47f}, 0.03f, kPadBlue);
    p.vinyl.padBox({-32.75f, cy - 1.05f, F + 0.80f}, {-32.35f, cy + 1.05f, F + 0.93f}, 0.03f, kPadBlue);
    for (float s : {-1.f, 1.f}) for (float x : {-29.4f, -31.9f}) {   // bent legs
        const float o = x > -30 ? 1.f : -1.f;
        p.steel.path({{x, cy + s * 0.62f, F + 0.60f}, {x + o * 0.10f, cy + s * 0.80f, F + 0.25f}, {x + o * 0.28f, cy + s * 0.95f, F + 0.06f}, {x + o * 0.55f, cy + s * 0.98f, F + 0.04f}}, 0.028f, kSteel);
        p.steel.tube({x + o * 0.28f, cy - 0.95f, F + 0.06f}, {x + o * 0.28f, cy + 0.95f, F + 0.06f}, 0.022f, kSteel);
    }
    // landing mats: two blues, the yellow zone in the middle; side mats by the bed
    p.vinyl.padBox({-38.8f, 8.5f, F}, {-35.85f, 11.5f, F + 0.30f}, 0.04f, kPadBlue);
    p.vinyl.padBox({-35.80f, 8.5f, F}, {-32.85f, 11.5f, F + 0.30f}, 0.04f, srgb(0.17f, 0.42f, 0.88f));
    p.vinyl.padBox({-37.6f, 9.0f, F + 0.30f}, {-33.4f, 11.0f, F + 0.36f}, 0.02f, srgb(0.93f, 0.80f, 0.12f));
    p.vinyl.padBox({-36.9f, 9.45f, F + 0.36f}, {-34.4f, 10.55f, F + 0.375f}, 0.006f, srgb(0.86f, 0.20f, 0.13f));
    for (float y : {7.65f, 11.25f}) {
        p.vinyl.padBox({-32.75f, y, F}, {-30.2f, y + 1.1f, F + 0.32f}, 0.04f, kPadDark);
        p.vinyl.padBox({-30.15f, y, F}, {-28.0f, y + 1.1f, F + 0.32f}, 0.04f, kPadBlue);
    }
}

// ------------------------------------------------------------- boards, judges
// Board from a to b (as read, left to right), bottom at the floor.
void ledBoard(Parts& p, V3 a, V3 b, int row, float shift = 0) {
    const float h = 0.90f, foot = 0.05f;
    const V3 d = b - a, r = normalize(d), n = cross(r, {0, 0, 1});
    const float len = length(d);
    p.boards.panel(a + V3{0, 0, foot + 0.02f} + n * 0.004f, d, {0, 0, h - foot - 0.045f}, boardUV(row, shift, shift + len, h));
    p.dark.pad(a - n * 0.10f, d, n * 0.10f, {0, 0, h}, 0.012f, kCase);
    for (float s = 1.f; s < len; s += 2.f) p.dark.prism(a + r * s - n * 0.55f, r * 0.04f, n * 0.46f, {0, 0, 0.30f}, kCase);   // stays behind
}

void chair(Parts& p, float x, float y, float z, V3 c) {   // faces +y
    p.matt.pad({x - .22f, y - .22f, z + .42f}, {.44f, 0, 0}, {0, .44f, 0}, {0, 0, .035f}, .014f, c);
    p.matt.pad({x - .21f, y - .20f, z + .52f}, {.42f, 0, 0}, {0, -.09f, .38f}, {0, -.03f, -.007f}, .012f, c);
    for (float s : {-1.f, 1.f}) {
        p.steel.tube({x + s * .19f, y + .19f, z + .42f}, {x + s * .21f, y + .23f, z}, .011f, kSteel, 5);
        p.steel.tube({x + s * .20f, y - .29f, z + .90f}, {x + s * .19f, y - .18f, z + .42f}, .011f, kSteel, 5);
        p.steel.tube({x + s * .19f, y - .18f, z + .42f}, {x + s * .21f, y - .25f, z}, .011f, kSteel, 5);
    }
}

void judges(Parts& p) {
    const float x0 = -9.3f, x1 = 3.3f, ya = -11.1f, yb = -13.15f, z = kDaisZ;
    p.matt.padBox({x0, yb, z - 0.04f}, {x1, ya + 0.02f, z}, 0.012f, srgb(0.20f, 0.21f, 0.26f));
    p.dark.block({x0 + .01f, yb + .01f, F}, {x1 - .01f, ya, z - 0.04f}, kCase);
    const float W = x1 - x0;
    p.boards.panel({x1 - .01f, ya + 0.004f, F + 0.02f}, {-(W - .02f), 0, 0}, {0, 0, 0.32f}, boardUV(1, 0, W, 0.62f), srgb(.8f, .8f, .85f));
    // long table with a printed cloth to the ground
    const float t0 = -8.7f, t1 = 2.7f, yf = -11.32f, yr = -11.98f, zt = z + 0.74f;
    p.matt.padBox({t0, yr, zt - 0.03f}, {t1, yf + .015f, zt}, 0.010f, srgb(0.13f, 0.15f, 0.26f));
    p.cloths.panel({t1 - .01f, yf + .005f, z + 0.005f}, {-(t1 - t0 - .02f), 0, 0}, {0, 0, 0.705f}, boardUV(3, 0.3f, 0.3f + t1 - t0, 0.705f));
    for (float x : {t0 + .01f, t1 - .01f}) p.dark.block({x - .01f, yr + .06f, z}, {x + .01f, yf, zt - 0.03f}, srgb(.04f, .05f, .12f));
    for (int k = 0; k < kJudges; ++k) {
        const float x = kJudgeX[k];
        chair(p, x, kJudgeY, z, srgb(0.86f, 0.86f, 0.88f));
        // laptop facing the judge, pad, bottle, name card towards the floor
        p.dark.padBox({x - .17f, -11.88f, zt}, {x + .17f, -11.65f, zt + .018f}, .006f, srgb(.30f, .31f, .33f));
        p.dark.pad({x - .17f, -11.65f, zt + .015f}, {.34f, 0, 0}, {0, .07f, .22f}, {0, .012f, -.004f}, .004f, srgb(.30f, .31f, .33f));
        p.screens.panel({x + .155f, -11.653f, zt + .03f}, {-.31f, 0, 0}, {0, .058f, .185f}, kSmall);
        p.matt.padBox({x + .30f, -11.86f, zt}, {x + .51f, -11.60f, zt + .012f}, .004f, kWhite);
        p.matt.tube({x - .42f, -11.60f, zt}, {x - .42f, -11.60f, zt + .17f}, .031f, srgb(.55f, .72f, .86f), 8, true);
        p.matt.tube({x - .42f, -11.60f, zt + .17f}, {x - .42f, -11.60f, zt + .21f}, .014f, srgb(.15f, .3f, .75f), 6, true);
        p.matt.pad({x + .62f, -11.44f, zt}, {.30f, 0, 0}, {0, -.05f, .11f}, {0, -.01f, -.004f}, .003f, kWhite);
    }
}

// ------------------------------------------------------------------- stands
void stand(Parts& p, int side) {
    const float s = float(side);
    const V3 tread = srgb(0.26f, 0.26f, 0.30f), riser = srgb(0.18f, 0.18f, 0.21f), step = srgb(0.34f, 0.34f, 0.38f), nose = srgb(0.72f, 0.72f, 0.70f);
    Geo& g = p.stands;
    auto Y = [&](int r) { return standRowY(side, r); };
    for (int r = 0; r < kStandRows; ++r) {
        const float ya = Y(r), yb = Y(r + 1), z = standRowZ(r), zp = r ? standRowZ(r - 1) : F;
        auto piece = [&](float x0, float x1) {
            g.panel({x0, ya, z}, {x1 - x0, 0, 0}, {0, yb - ya, 0}, {}, tread);
            if (dot(cross({x1 - x0, 0, 0}, {0, yb - ya, 0}), {0, 0, 1}) < 0) for (size_t k = g.v.size() - 4; k < g.v.size(); ++k) g.v[k].n[2] = 1;   // up on both sides
            const V3 o = side < 0 ? V3{x1, ya, zp} : V3{x0, ya, zp};
            g.panel(o, {side < 0 ? x0 - x1 : x1 - x0, 0, 0}, {0, 0, z - zp}, {}, riser);
        };
        if (r > 0 && r < kVomRows) { piece(kStandX0, kVomX0); piece(kVomX1, kStandX1); }
        else piece(kStandX0, kStandX1);
        // steps in the aisles, light noses
        for (float ax : kStandAisleX) {
            const float h = kStandAisleW / 2;
            if (r + 1 < kStandRows && !(r < kVomRows && ax > kVomX0 && ax < kVomX1)) {
                const float y0 = yb - s * 0.40f, zs = z + kStandRowRise / 2;
                g.prism({ax - h, y0, z}, {2 * h, 0, 0}, {0, s * 0.40f, 0}, {0, 0, kStandRowRise / 2}, step);
                g.prism({ax - h, y0 - s * .004f, zs - .035f}, {2 * h, 0, 0}, {0, s * 0.05f, 0}, {0, 0, .040f}, nose);
                g.prism({ax - h, yb - s * .004f, zs + kStandRowRise / 2 - .035f}, {2 * h, 0, 0}, {0, s * 0.05f, 0}, {0, 0, .040f}, nose);
            }
        }
        // seats
        for (int k = 0; k <= kStandAisles; ++k) for (int q = 0; q < seatsIn(k); ++q) {
            if (seatFree(k, q, r)) continue;
            const float x = seatX(k, q), y = seatY(side, r), m = 0.80f + 0.40f * rnd(q * 7 + r * 131 + k * 977 + side);
            const V3 c = srgb(0.09f, 0.15f, 0.38f) * m;
            Geo& t = p.seats;
            const float zs = z + kSeatHeight;
            auto face = [&](V3 a, V3 e, V3 f, V3 cc) {
                const V3 n = normalize(cross(e, f));
                t.quad4(t.vert(a, n, cc), t.vert(a + e, n, cc), t.vert(a + e + f, n, cc), t.vert(a + f, n, cc));
            };
            // pan: top, front; back: front, top, rear, a side each (what can be seen)
            const float w = 0.44f, yf = y - s * 0.20f, ybk = y + s * 0.20f;
            const V3 X{w, 0, 0}, D{0, s * 0.40f, -.02f};
            const V3 o{x - w / 2, yf, zs};
            if (side < 0) face(o, D, X, c); else face(o, X, D, c);
            if (side < 0) face(o + V3{0, 0, -.06f}, V3{0, 0, .06f}, X, c * .8f); else face(o + V3{0, 0, -.06f}, X, V3{0, 0, .06f}, c * .8f);
            const V3 b{x - w / 2, ybk, zs - .02f}, U{0, s * 0.07f, 0.42f}, T{0, s * 0.045f, 0};
            if (side < 0) face(b, U, X, c); else face(b, X, U, c);
            if (side < 0) face(b + U, T, X, c * 1.25f); else face(b + U, X, T, c * 1.25f);
            if (side < 0) face(b + T, X, U, c * .6f); else face(b + T, U, X, c * .6f);
            face(b + X, T, U, c * .9f); face(b, U, T, c * .9f);
        }
    }
    // way out: black mouth, side walls, a green sign
    {
        const float yf = Y(0), yb = Y(kVomRows), z0 = standRowZ(0), z1 = standRowZ(kVomRows);
        g.flat(kVomX0, std::min(Y(1), yb), kVomX1, std::max(Y(1), yb), z0, tread);
        g.panel(side < 0 ? V3{kVomX1, yb, z0} : V3{kVomX0, yb, z0}, {s * (kVomX1 - kVomX0), 0, 0}, {0, 0, z1 - z0}, {}, riser);
        const float d0 = -35.2f, d1 = -32.8f;
        p.dark.block({d0, std::min(yb, yb - s * .03f), z0}, {d1, std::max(yb, yb - s * .03f), z0 + 1.95f}, srgb(.008f, .008f, .01f));
        for (int r = 1; r < kVomRows; ++r) for (float x : {kVomX0, kVomX1})
            g.block({x - .06f, std::min(Y(r), Y(r + 1)), z0}, {x + .06f, std::max(Y(r), Y(r + 1)), standRowZ(r) + 0.35f}, step);
        const V3 r{s * 0.50f, 0, 0};
        p.screens.panel(V3{-34.f, yb - s * .05f, z0 + 1.98f} - r * .5f, r, {0, 0, .17f}, shot(990, 600, 30, 12));
        (void)yf;
    }
    // front: plain wall, printed parapet, rail
    {
        const float yw = Y(0) - s * 0.02f, zt = kStandZ0 + 0.45f, zb = 0.40f;
        p.dark.block({kStandX0, std::min(yw, yw + s * .10f), F}, {kStandX1, std::max(yw, yw + s * .10f), zt}, srgb(.10f, .10f, .13f));
        const float L = kStandX1 - kStandX0;
        p.cloths.panel({side < 0 ? kStandX1 : kStandX0, yw - s * .006f, zb}, {s * L, 0, 0}, {0, 0, zt - zb - .02f}, boardUV(2, side < 0 ? 3.f : 0.f, (side < 0 ? 3.f : 0.f) + L, zt - zb));
        const float yr = yw + s * .05f, zr = kStandZ0 + 1.0f;
        p.steel.tube({kStandX0, yr, zr}, {kStandX1, yr, zr}, .022f, kSteel * .6f, 6);
        p.steel.tube({kStandX0, yr, zr - .27f}, {kStandX1, yr, zr - .27f}, .012f, kSteel * .6f, 4);
        for (float x = kStandX0; x <= kStandX1 + .01f; x += 2.f) p.steel.tube({x, yr, zt - .02f}, {x, yr, zr}, .018f, kSteel * .6f, 5);
    }
    // ends: stepped walls with a sloping rail, wall behind the last row
    for (float x : {kStandX0, kStandX1}) {
        const float o = x < 0 ? -1.f : 1.f;
        for (int r = 0; r < kStandRows; ++r) g.block({std::min(x, x + o * .12f), std::min(Y(r), Y(r + 1)), F}, {std::max(x, x + o * .12f), std::max(Y(r), Y(r + 1)), standRowZ(r) + 0.40f}, srgb(.13f, .13f, .16f));
        p.steel.tube({x, Y(0), kStandZ0 + 1.0f}, {x, Y(kStandRows), standRowZ(kStandRows) + 0.9f}, .022f, kSteel * .6f, 6);
        for (int r = 0; r < kStandRows; r += 2) p.steel.tube({x, Y(r), standRowZ(r) + .3f}, {x, Y(r), standRowZ(r) + 1.0f}, .016f, kSteel * .6f, 4);
    }
    g.block({kStandX0, std::min(Y(kStandRows), Y(kStandRows) + s * .15f), F}, {kStandX1, std::max(Y(kStandRows), Y(kStandRows) + s * .15f), standRowZ(kStandRows - 1) + 1.05f}, srgb(.13f, .13f, .16f));
}

// ------------------------------------------------------------ cameras, cables
void tripodCamera(Parts& p, float x, float y, float yaw, float h) {
    Geo& g = p.dark;
    g.place({x, y, F}, yaw);                               // looks along its own +x
    for (int k = 0; k < 3; ++k) {
        const float a = kPi / 3 + 2 * kPi * k / 3;
        const V3 d{std::cos(a), std::sin(a), 0};
        g.tube(d * .05f + V3{0, 0, h - .1f}, d * .30f + V3{0, 0, h * .45f}, .022f, kBlack, 6);
        g.tube(d * .27f + V3{0, 0, h * .5f}, d * .55f + V3{0, 0, .02f}, .015f, srgb(.35f, .35f, .37f), 6);
    }
    g.tube({0, 0, h - .16f}, {0, 0, h + .02f}, .05f, kBlack, 8, true);
    g.padBox({-.18f, -.075f, h + .02f}, {.20f, .075f, h + .24f}, .02f, srgb(.10f, .10f, .11f));
    g.tube({.20f, 0, h + .13f}, {.34f, 0, h + .13f}, .055f, kBlack, 10, true);
    g.tube({.34f, 0, h + .13f}, {.48f, 0, h + .13f}, .075f, srgb(.07f, .07f, .08f), 12, true);
    g.padBox({-.34f, -.10f, h + .05f}, {-.18f, .04f, h + .20f}, .015f, kBlack);   // battery
    g.padBox({-.02f, .08f, h + .20f}, {.12f, .20f, h + .28f}, .012f, kBlack);     // viewfinder
    g.tube({-.05f, .06f, h}, {-.55f, .22f, h - .14f}, .011f, kBlack, 5);          // pan bar
    g.place();
}

void equipment(Parts& p) {
    // camera rail beside the track with a small remote head
    const float y = 3.42f, x0 = -38.f, x1 = 4.f;
    const V3 rail = srgb(.42f, .41f, .40f);
    for (float s : {-1.f, 1.f}) p.steel.prism({x0, y + s * .060f - .012f, F + .035f}, {x1 - x0, 0, 0}, {0, .024f, 0}, {0, 0, .035f}, rail);
    p.dark.block({x0, y - .045f, F + .012f}, {x1, y + .045f, F + .040f}, srgb(.16f, .16f, .17f));
    for (float x = x0 + .5f; x < x1; x += 2.0f) p.dark.block({x, y - .125f, F}, {x + .10f, y + .125f, F + .034f}, kBlack);
    for (float x : {x0, x1}) p.dark.block({x - .05f, y - .12f, F}, {x + .05f, y + .12f, F + .10f}, kBlack);
    {
        const float x = -31.f;
        Geo& g = p.dark;
        g.padBox({x - .17f, y - .13f, F + .07f}, {x + .17f, y + .13f, F + .13f}, .012f, kBlack);
        g.tube({x, y, F + .13f}, {x, y, F + .20f}, .03f, kBlack, 8);
        g.padBox({x - .02f, y - .11f, F + .19f}, {x + .02f, y - .09f, F + .32f}, .006f, kBlack);
        g.padBox({x - .09f, y - .07f, F + .20f}, {x + .09f, y + .05f, F + .31f}, .015f, srgb(.10f, .10f, .11f));
        g.tube({x + .09f, y - .01f, F + .255f}, {x + .18f, y - .01f, F + .255f}, .037f, kBlack, 10, true);
    }
    auto cable = [&](std::vector<V3> q, float r = .010f) {     // smooth line on the floor
        std::vector<V3> o;
        for (size_t k = 0; k + 1 < q.size(); ++k) for (int j = 0; j < 6; ++j) {
            const V3 a = q[k ? k - 1 : 0], b = q[k], c = q[k + 1], d = q[std::min(k + 2, q.size() - 1)];
            const float u = j / 6.f;
            o.push_back((b * 2.f + (c - a) * u + (a * 2.f - b * 5.f + c * 4.f - d) * (u * u) + (b * 3.f - a - c * 3.f + d) * (u * u * u)) * .5f);
        }
        o.push_back(q.back());
        p.dark.path(o, r, kBlack, 4);
    };
    const float z = F + .012f;
    cable({{-31.f, 3.6f, z}, {-29.f, 4.1f, z}, {-26.f, 3.75f, z}, {-23.4f, 3.95f, z}, {-22.4f, 3.62f, z}, {-21.8f, 4.15f, z}, {-22.8f, 4.35f, z}, {-23.0f, 3.85f, z}, {-20.f, 3.7f, z}, {-12.f, 3.8f, z}, {-2.f, 3.68f, z}, {6.f, 4.2f, z}, {11.f, 7.5f, z}, {13.f, 12.7f, z}});
    cable({{-43.2f, 6.6f, z}, {-42.6f, 8.f, z}, {-43.6f, 10.f, z}, {-43.4f, 12.8f, z}});
    cable({{14.6f, -2.2f, z}, {13.7f, -4.2f, z}, {14.2f, -8.f, z}, {13.6f, -12.f, z}});
    cable({{-7.f, -4.9f, z}, {-6.f, -6.5f, z}, {-7.2f, -9.f, z}, {-6.4f, -11.f, z}});
    tripodCamera(p, 14.4f, -1.9f, kPi, 1.45f);
    tripodCamera(p, 14.4f, 2.1f, kPi, 1.45f);
    tripodCamera(p, -43.3f, 6.4f, -0.15f, 1.40f);
    tripodCamera(p, -43.4f, -4.0f, 0.12f, 1.40f);
    tripodCamera(p, 8.4f, -9.6f, 2.4f, 1.45f);
    // road cases, a bench of chairs by the mat for coaches and athletes
    auto box = [&](float x, float y0, float w, float d, float h) {
        p.dark.padBox({x, y0, F + .10f}, {x + w, y0 + d, F + h}, .012f, srgb(.12f, .12f, .14f));
        for (float a : {0.f, w}) for (float b : {0.f, d}) p.steel.prism({x + a - .015f, y0 + b - .015f, F + .10f}, {.03f, 0, 0}, {0, .03f, 0}, {0, 0, h - .10f + .004f}, kSteel);
    };
    box(12.2f, -11.8f, 1.1f, .6f, .80f); box(12.4f, 11.2f, 1.1f, .6f, 1.0f); box(11.1f, 11.3f, .8f, .6f, .60f);
    box(-44.4f, 12.0f, .6f, .9f, .9f);
    for (int k = 0; k < 5; ++k) { chair(p, 5.2f + .62f * k, -11.4f, F, kWhite); }
    // small start display by the double mini, one by the judges
    auto sign = [&](V3 o, V3 r, float h) {
        const V3 n = cross(normalize(r), {0, 0, 1});
        p.dark.pad(o - n * .06f, r, n * .06f, {0, 0, h}, .01f, kCase);
        p.screens.panel(o + n * .003f + r * .02f + V3{0, 0, .02f}, r * .96f, {0, 0, h - .04f}, kGo);
    };
    sign({-39.6f, 11.2f, F}, {0, 1.25f, 0}, .80f);
    sign({4.9f, -10.9f, F}, {-1.05f, .25f, 0}, .68f);
}

void truss(Parts& p, V3 a, V3 b);

// ------------------------------------------------------------ end behind the mat
void farEnd(Parts& p) {
    ledBoard(p, {15.4f, 13.f, F}, {15.4f, -12.5f, F}, 1);
    const float x = 18.6f;
    auto screen = [&](V3 c, float w, UV t) {
        const float h = w * 9 / 16;
        p.dark.padBox({c.x, c.y - w / 2 - .12f, c.z - h / 2 - .12f}, {c.x + .25f, c.y + w / 2 + .12f, c.z + h / 2 + .12f}, .03f, kCase);
        p.screens.panel({c.x - .006f, c.y + w / 2, c.z - h / 2}, {0, -w, 0}, {0, 0, h}, t);
        for (float s : {-1.f, 1.f}) p.dark.tube({c.x + .12f, c.y + s * w * .4f, c.z + h / 2}, {c.x + .12f, c.y + s * w * .4f, kTrussZ + 1.f}, .018f, kBlack, 5);
    };
    screen({x, 0, 5.3f}, 7.4f, kScore);
    screen({x + .1f, 8.2f, 4.7f}, 4.6f, kEvent);
    screen({x + .1f, -8.2f, 4.7f}, 4.6f, kEvent);
    // upright trusses with light lines, flags at the sides
    for (float y : {-12.2f, -4.6f, 4.6f, 12.2f}) {
        truss(p, {x + .1f, y, F}, {x + .1f, y, kTrussZ + .3f});
        p.screens.panel({x - .16f, y + .025f, 1.f}, {0, -.05f, 0}, {0, 0, 9.4f}, shot(1500, 700, 3, 3), srgb(.75f, .70f, 1.f));
    }
    for (int k = 0; k < 6; ++k) {
        const float y = (k < 3 ? -1.f : 1.f) * (14.6f + 2.6f * (k % 3));
        p.flags.panel({x + .3f, y + .8f, 5.2f}, {0, -1.6f, 0}, {0, 0, 4.48f}, shot(160.f * ((k * 2 + k / 3) % 6), 576, 160, 448));
        p.dark.tube({x + .3f, y - .86f, 9.69f}, {x + .3f, y + .86f, 9.69f}, .025f, kBlack, 6);
    }
    // riser with the light-trail print under the screens
    p.dark.padBox({16.6f, -12.f, F}, {18.4f, 12.f, F + .9f}, .02f, kCase);
    for (int k = 0; k < 4; ++k) p.screens.panel({16.594f, 12.f - 6.f * k, F + .06f}, {0, -6.f, 0}, {0, 0, .8f}, kTrail, srgb(.7f, .7f, .75f));
}

// ---------------------------------------------------------------- roof and rig
void truss(Parts& p, V3 a, V3 b) {
    const float w = 0.21f;
    const V3 c = srgb(.20f, .20f, .22f), d = normalize(b - a), s = normalize(cross(d, std::fabs(d.z) > .9f ? V3{1, 0, 0} : V3{0, 0, 1})) * w, u = normalize(cross(s, d)) * w;
    const float len = length(b - a);
    const V3 o[4] = {s + u, s - u, -s - u, -s + u};
    auto bar = [&](V3 q0, V3 q1, float r) {                 // square bar, no ends
        const V3 e = normalize(q1 - q0), m = normalize(cross(e, std::fabs(e.z) > .9f ? V3{1, 0, 0} : V3{0, 0, 1})) * r, n = cross(e, m);
        const V3 k[4] = {m + n, n - m, -m - n, m - n};
        for (int j = 0; j < 4; ++j) {
            const V3 f = k[j], g = k[(j + 1) % 4], nn = normalize(f + g);
            p.rig.quad4(p.rig.vert(q0 + f, nn, c), p.rig.vert(q0 + g, nn, c), p.rig.vert(q1 + g, nn, c), p.rig.vert(q1 + f, nn, c));
        }
    };
    for (const V3& k : o) bar(a + k, b + k, .026f);
    const int n = std::max(1, int(len / 1.0f));
    for (int k = 0; k < n; ++k) {
        const V3 q0 = a + d * (len * k / n), q1 = a + d * (len * (k + 1) / n);
        for (int j = 0; j < 4; ++j) bar(q0 + o[j], q1 + o[(j + 1) % 4], .013f);
    }
}

void rig(Parts& p) {
    const V3 body = srgb(.09f, .09f, .10f);
    const float z = kTrussZ;
    const float ys[4] = {-13.f, -5.f, 5.f, 13.f};
    const float xs[5] = {-44.f, -29.f, -14.f, 1.f, 16.f};
    for (float y : ys) truss(p, {-45.f, y, z}, {17.f, y, z});
    for (float x : xs) truss(p, {x, -20.f, z + .45f}, {x, 20.f, z + .45f});
    truss(p, {-49.0f, -16.f, F + 13.2f}, {-49.0f, 16.f, F + 13.2f});
    for (float x : xs) for (float y : {-20.f, -13.f, -5.f, 5.f, 13.f, 20.f}) p.rig.tube({x, y, z + .6f}, {x, y, kCeiling}, .014f, body, 4);
    // moving heads under the long trusses, aimed at the track and the stage
    int n = 0;
    for (float y : ys) for (float x = -43.f; x < 16.f; x += 2.9f, ++n) {
        const V3 c{x, y, z - .52f};
        const V3 aim = normalize(V3{x + (rnd(n) - .5f) * 7.f, (std::fabs(y) > 9 ? .3f : -.2f) * y, 0.f} - c);
        p.rig.block({x - .17f, y - .14f, z - .33f}, {x + .17f, y + .14f, z - .21f}, body);
        for (float s : {-1.f, 1.f}) p.rig.block({x + s * .16f - .02f, y - .05f, z - .60f}, {x + s * .16f + .02f, y + .05f, z - .33f}, body);
        p.rig.tube(c - aim * .20f, c + aim * .06f, .11f, body, 10, true);
        p.rig.tube(c + aim * .06f, c + aim * .22f, .135f, body, 12, true);
        const bool tint = n % 4 == 3;
        p.lamps.disc(c + aim * .226f, aim, .108f, tint ? srgb(.62f, .45f, 1.f) : srgb(1.f, .97f, .92f), 14);
    }
    // flat white panels on the inner trusses (the even light on the track)
    for (float y : {-5.f, 5.f}) for (float x = -41.6f; x < 16.f; x += 2.9f) {
        const float s = y > 0 ? 1.f : -1.f;
        const V3 o{x - .36f, y - s * .24f, z - .58f}, r{.72f, 0, 0}, u{0, -s * .26f, .38f};
        const V3 nn = normalize(cross(r, u)) * (dot(cross(r, u), {0, -s, -1}) > 0 ? 1.f : -1.f);
        p.rig.pad(o - nn * .10f, r, u, nn * .10f, .015f, body);
        const V3 q = o + nn * .004f + r * .05f + u * .06f, rr = r * .90f, uu = u * .88f;
        p.lamps.quad4(p.lamps.vert(q, nn, srgb(1, .98f, .95f) * .7f), p.lamps.vert(q + rr, nn, srgb(1, .98f, .95f) * .7f), p.lamps.vert(q + rr + uu, nn, srgb(1, .98f, .95f) * .7f), p.lamps.vert(q + uu, nn, srgb(1, .98f, .95f) * .7f));
    }
    // loudspeakers: hanging rows with a slight curl
    for (float x : {-26.f, 4.f}) for (float s : {-1.f, 1.f}) {
        float yy = s * 11.f, zz = z - .5f, a = 0;
        for (int k = 0; k < 9; ++k) {
            const V3 dn{0, s * std::sin(a), -std::cos(a)}, out{0, -s * std::cos(a), -std::sin(a)};
            p.rig.pad(V3{x - .42f, yy, zz} - out * .25f, {.84f, 0, 0}, out * .5f, dn * .29f, .02f, body);
            p.rig.prism(V3{x - .38f, yy, zz} + out * .252f + dn * .03f, {.76f, 0, 0}, dn * .23f, out * .004f, srgb(.17f, .17f, .19f));
            yy += dn.y * .30f; zz += dn.z * .30f; a += .035f + .006f * k;
        }
        p.rig.tube({x, s * 11.f, z - .5f}, {x, s * 11.f, z + .3f}, .02f, body, 4);
    }
    // two big screens over each stand
    for (float s : {-1.f, 1.f}) for (int k = 0; k < 2; ++k) {
        const float x = k ? -5.f : -31.f, w = 6.6f, h = w * 9 / 16;
        const V3 r{s * w, 0, 0}, u{0, s * h * .16f, h * .987f}, o = V3{x, s * 22.2f, 8.35f} - r * .5f;
        const V3 nn = normalize(cross(r, u));
        const V3 er = normalize(r) * .12f, eu = normalize(u) * .12f;
        p.rig.pad(o - er - eu - nn * .25f, r + er * 2.f, u + eu * 2.f, nn * .248f, .03f, body);
        p.screens.panel(o + nn * .004f, r, u, (k == 0) == (s < 0) ? kEvent : kScore);
        for (float e : {.2f, .8f}) p.rig.tube(o + r * e + u - nn * .1f, V3{(o + r * e).x, s * 22.6f, kCeiling}, .016f, body, 4);
    }
    // flags along the back walls
    for (float s : {-1.f, 1.f}) for (int k = 0; k < 14; ++k) {
        const float x = -43.f + 4.2f * k;
        if (std::fabs(x + 5.f) < 7.6f || std::fabs(x + 31.f) < 7.6f) continue;      // behind the screens
        const float w = 1.55f, h = 4.0f, z0 = 8.95f, y = s * 28.0f + (s > 0 ? .5f : 0.f);
        const V3 r{s * w, 0, 0};
        const V3 o = V3{x, y, z0} - r * .5f;
        const int c = (k * 5 + (s > 0 ? 2 : 0)) % 6, m = 6;
        const UV t = shot(160.f * c, 576, 160, 448);
        for (int j = 0; j < m; ++j) {                        // gently waved cloth
            auto P = [&](int q) { const float f = float(q) / m; return o + r * f + V3{0, .07f * std::sin(f * 9.f + k), 0}; };
            const float u0 = t.u0 + (t.u1 - t.u0) * j / m, u1 = t.u0 + (t.u1 - t.u0) * (j + 1) / m;
            p.flags.panel(P(j), P(j + 1) - P(j), {0, 0, h}, {u0, t.v0, u1, t.v1});
        }
        p.rig.tube({x - w / 2 - .06f, y, z0 + h}, {x + w / 2 + .06f, y, z0 + h}, .025f, body, 6);
    }
    // roof beams and air ducts under a dark ceiling
    const V3 beam = srgb(.075f, .075f, .085f);
    for (float x = -51.f; x < 25.f; x += 5.f) {
        p.rig.block({x - .14f, -29.f, kCeiling - .55f}, {x + .14f, 29.f, kCeiling - .48f}, beam);
        p.rig.block({x - .03f, -29.f, kCeiling - .48f}, {x + .03f, 29.f, kCeiling}, beam);
    }
    for (float y : {-18.f, 0.f, 18.f}) p.rig.tube({-51.f, y, kCeiling - .95f}, {25.f, y, kCeiling - .95f}, .32f, beam, 12);
}

void shell(Parts& p) {
    const float x0 = -52.f, x1 = 25.f, y1 = 28.9f;
    const V3 c = srgb(.05f, .05f, .06f);
    auto wall = [&](V3 a, V3 b) {
        const V3 d = b - a;
        p.drape.panel(a, d, {0, 0, kCeiling - F}, {0, kCeiling, length(d), F}, c);
    };
    wall({x1, -y1, F}, {x0, -y1, F}); wall({x0, y1, F}, {x1, y1, F});
    wall({x0, -y1, F}, {x0, y1, F}); wall({x1, y1, F}, {x1, -y1, F});
    // cloths across the hall beside the stage curtain and behind the screens
    wall({-49.7f, -y1, F}, {-49.7f, -15.9f, F}); wall({-49.7f, 15.9f, F}, {-49.7f, y1, F});
    wall({19.4f, y1, F}, {19.4f, -y1, F});
    p.stands.panel({x0, y1, kCeiling}, {x1 - x0, 0, 0}, {0, -2 * y1, 0}, {}, srgb(.06f, .06f, .07f));
}

}  // namespace

void buildHall(std::vector<EnvPiece>& out) {
    Parts p;
    stageEnd(p);
    ribbon(p);
    floorPrints(p);
    podium(p);
    trampoline(p, -14.9f, -8.3f);
    trampoline(p, -33.0f, -8.3f);
    doubleMini(p);
    // boards: -y side (stepping back behind the judges), +y side
    ledBoard(p, {-9.6f, -12.5f, F}, {-44.4f, -12.5f, F}, 0);
    ledBoard(p, {3.6f, -13.6f, F}, {-9.6f, -13.6f, F}, 0, 5.f);
    ledBoard(p, {14.6f, -12.5f, F}, {3.6f, -12.5f, F}, 0, 3.f);
    ledBoard(p, {-44.4f, 13.f, F}, {14.6f, 13.f, F}, 0, 4.f);
    judges(p);
    stand(p, -1);
    stand(p, 1);
    equipment(p);
    farEnd(p);
    rig(p);
    shell(p);

    Geo floor;
    floor.gridZ(-52.f, 25.f, -29.f, 29.f, F, 8, 8, srgb(0.70f, 0.685f, 0.66f));

    const GLuint boards = loadTexture("boards.jpg", true), screens = loadTexture("screens.jpg", false), vinyl = loadTexture("vinyl.jpg", true);
    auto add = [&](const Geo& g, int mat, float rough, bool twoSided, bool shadow, GLuint tex = 0, float emissive = 0) {
        if (g.i.empty()) return;
        EnvPiece e;
        e.mesh = g.build(); e.material = mat; e.roughness = rough; e.tex = tex; e.emissive = emissive; e.twoSided = twoSided; e.castShadow = shadow;
        out.push_back(e);
    };
    // near things first, so that they hide what is behind them early
    add(p.vinyl, MatTex, 0.45f, false, true, vinyl);
    add(p.bed, MatTex, 0.75f, true, true, loadTexture("bed.jpg", false));
    add(p.steel, MatPlain, 0.30f, false, true);
    add(p.matt, MatPlain, 0.60f, true, true);
    add(p.dark, MatPlain, 0.50f, false, true);
    add(p.print, MatPlain, 0.95f, true, false);
    add(floor, MatFloor, 0.95f, true, false);
    add(p.boards, MatTex, 0.40f, true, false, boards, 0.62f);
    add(p.cloths, MatTex, 0.85f, true, false, boards, 0.22f);
    add(p.screens, MatTex, 0.30f, true, false, screens, 0.85f);
    add(p.ribbon, MatTex, 0.35f, true, false, vinyl, 0.30f);
    add(p.wall, MatTex, 0.70f, true, false, loadTexture("stage_wall.jpg", false), 0.50f);
    add(p.curtain, MatTex, 0.95f, true, false, loadTexture("curtain.jpg", false), 0.60f);
    add(p.seats, MatPlain, 0.50f, false, false);
    add(p.stands, MatPlain, 0.90f, true, false);
    add(p.flags, MatTex, 0.85f, true, false, screens, 0.20f);
    add(p.rig, MatPlain, 0.60f, false, false);
    add(p.lamps, MatEmissive, 1.0f, true, false);
    add(p.drape, MatCurtain, 0.95f, true, false);
    if (std::getenv("TUMBLE_HALL_INFO")) {
        size_t t = 0;
        for (const auto& e : out) { std::fprintf(stderr, "hall piece: material %d, %d triangles\n", e.material, e.mesh.count / 3); t += e.mesh.count / 3; }
        std::fprintf(stderr, "hall: %zu pieces, %zu triangles\n", out.size(), t);
    }
}
