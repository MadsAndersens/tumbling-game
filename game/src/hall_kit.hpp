// What all venues are built from: a mesh builder with the shapes a hall is made
// of, pictures, lettering, colours, and the things more than one venue has
// (trampoline, double mini, chairs, cameras, trusses; drawn in hall.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "env.hpp"
#include "hall.hpp"
#include "platform.hpp"
#include "stb_image.h"

namespace hallkit {
using namespace gfx;

constexpr float F = kFloorZ;
constexpr float kPi = 3.14159265f;

inline GLuint loadTexture(const char* name, bool repeat) {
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

inline float rnd(int n) { const float s = std::sin(float(n) * 12.9898f) * 43758.547f; return s - std::floor(s); }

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
    // Cone of light from a lamp at a, r0 wide there, r1 at b; v runs from 0 to 1 along it.
    void beam(V3 a, V3 b, float r0, float r1, V3 col, int n = 20) {
        const V3 d = normalize(b - a), s = normalize(cross(d, std::fabs(d.z) > 0.9f ? V3{1, 0, 0} : V3{0, 0, 1})), t = cross(d, s);
        const unsigned b0 = unsigned(v.size());
        for (int k = 0; k <= n; ++k) {
            const float q = 2 * kPi * float(k) / float(n);
            const V3 m = s * std::cos(q) + t * std::sin(q);
            vert(a + m * r0, m, col, 0, 0); vert(b + m * r1, m, col, 0, 1);
        }
        for (unsigned k = 0; k < unsigned(n); ++k) quad4(b0 + 2 * k, b0 + 2 * k + 1, b0 + 2 * k + 3, b0 + 2 * k + 2);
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
inline void letters(Geo& g, const char* t, V3 o, V3 r, V3 u, float w, float h, float heavy, V3 col) {
    Lettering l{g, o, r, u, normalize(cross(r, u)), w, h, w * heavy, w * heavy * 0.95f, col};
    l.write(t);
}

// ---- colours
inline const V3 kPadBlue = srgb(0.13f, 0.33f, 0.80f), kPadDark = srgb(0.09f, 0.22f, 0.62f), kNavy = srgb(0.10f, 0.16f, 0.42f);
inline const V3 kPale = srgb(0.72f, 0.81f, 0.92f), kSteel = srgb(0.66f, 0.68f, 0.71f), kBlack = srgb(0.045f, 0.045f, 0.055f);
inline const V3 kWhite = srgb(0.92f, 0.92f, 0.93f), kCase = srgb(0.09f, 0.09f, 0.11f);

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
    Geo beams;      // light of a lamp in the haze of the hall: cones, seen from outside
};

// rows of boards.jpg; the picture repeats every 16 heights along the board
constexpr float kRowV = 0.25f;
inline UV boardUV(int row, float along0, float along1, float height) {
    const float p = 16.f * height;
    return {along0 / p, row * kRowV + 0.004f, along1 / p, (row + 1) * kRowV - 0.004f};
}
// pixel rectangle of screens.jpg (2048 x 1024)
inline UV shot(float x, float y, float w, float h) { return {(x + 1.5f) / 2048, (y + 1.5f) / 1024, (x + w - 1.5f) / 2048, (y + h - 1.5f) / 1024}; }

void trampoline(Parts& p, float cx, float cy);                              // with its end decks: 9.1 x 3.1 m
void doubleMini(Parts& p);
void chair(Parts& p, float x, float y, float z, V3 c);                      // faces +y
void tripodCamera(Parts& p, float x, float y, float yaw, float h);          // looks along yaw
void truss(Parts& p, V3 a, V3 b);

}  // namespace hallkit
