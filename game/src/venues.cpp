// The smaller venues: his own gym, the town's sports hall and the national
// arena. Shapes and shared things come from hall_kit.hpp, the pictures from
// tools/make_venue_textures.py. All names and marks are made up.
#include "venue.hpp"
#include <array>
#include "hall_kit.hpp"

using namespace hallkit;

// ---------------------------------------------------------------- light, seats
const VenueLook& venueLook(int v) {
    static const VenueLook looks[kVenues] = {
        // daylight from the high windows and rows of tubes: even, soft, a little cool
        {"Local gym", {{1.16f, 1.17f, 1.16f}, {0.80f, 0.86f, 0.95f}, {0.46f, 0.47f, 0.50f}}, 0.95f, 1.45f, 40, 50, 1.f, 4.4f, 6.9f, 0.55f,
         {0.50f, 0.54f, 0.58f}, 0.0012f, 0.53f, srgb(0.20f, 0.34f, 0.58f), srgb(0.14f, 0.32f, 0.66f), srgb(0.12f, 0.27f, 0.58f)},
        // tubes on wood and brick: warm
        {"Town sports hall", {{1.55f, 1.44f, 1.25f}, {0.74f, 0.70f, 0.62f}, {0.50f, 0.47f, 0.42f}}, 0.95f, 1.5f, 9, 16, 0.72f, 5, 9, 0.8f,
         {0.34f, 0.28f, 0.21f}, 0.0014f, 0.53f, srgb(0.24f, 0.44f, 0.40f), srgb(0.16f, 0.42f, 0.36f), srgb(0.13f, 0.36f, 0.31f)},
        // spots on the floor, the timber roof in half light
        {"National arena", {{1.90f, 1.84f, 1.76f}, {0.82f, 0.82f, 0.84f}, {0.56f, 0.55f, 0.55f}}, 0.95f, 1.7f, 4.5f, 14, 0.38f, 4, 9, 0.5f,
         {0.10f, 0.095f, 0.10f}, 0.0030f, 0.53f, srgb(0.56f, 0.56f, 0.59f), srgb(0.72f, 0.12f, 0.17f), srgb(0.66f, 0.10f, 0.15f)},
        {"World championships", {{1.95f, 1.88f, 1.77f}, {0.78f, 0.82f, 0.90f}, {0.55f, 0.55f, 0.57f}}, 0.95f, 1.8f, 4.5f, 14.5f, 0.22f, 3.5f, 7.5f, 0.35f,
         {0.055f, 0.055f, 0.075f}, 0.0045f, 0.53f, srgb(0.55f, 0.55f, 0.58f), srgb(0.595f, 0.1575f, 0.1475f), srgb(0.70f, 0.14f, 0.12f)},
    };
    return looks[v < 0 || v >= kVenues ? kWorlds : v];
}

RoomBox roomBox(int v) {
    switch (v) {
        case kGym: return {{-46.6f, -12.6f, F}, {17.6f, 9.6f, 6.7f}};
        case kTownHall: return {{-47.5f, -13.9f, F}, {19.0f, 13.2f, 8.0f}};
        case kNational: return {{-46.6f, -10.9f, F}, {15.6f, 11.1f, 12.5f}};    // the boards round the floor; the roof is round: about its middle
        default: return {{-47.4f, -12.5f, F}, {14.6f, 13.f, 15.f}};
    }
}
int WindowRow::panes() const { return std::max(2, int(std::lround(wide / 1.1f))); }
WindowRow windowRow(int v) {     // light and height of the sun: [GUESS], an afternoon
    if (v == kGym) return {12, 2.4f, 5.0f, 3.6f, 3.5f, 5.3f, normalize(V3{-0.35f, -1.f, 0.98f}), {3.3f, 2.85f, 2.2f}};
    if (v == kTownHall) return {10, 2.2f, 6.4f, 5.0f, 5.2f, 7.0f, normalize(V3{0.30f, -1.f, 0.80f}), {3.0f, 2.4f, 1.7f}};
    return {};
}

std::vector<std::pair<float, float>> Bleacher::sections() const {
    std::vector<std::pair<float, float>> s;
    float a = x0;
    for (float c : aisles) { s.push_back({a, c - 0.6f}); a = c + 0.6f; }
    s.push_back({a, x1});
    return s;
}
std::vector<float> Bleacher::places() const {
    std::vector<float> x;
    for (const auto& s : sections()) {
        const int n = int((s.second - s.first - 0.1f) / pitch);
        for (int i = 0; i < n; ++i) x.push_back((s.first + s.second - pitch * float(n)) / 2 + pitch * (float(i) + 0.5f));
    }
    return x;
}
const std::vector<Bleacher>& bleachers(int v) {
    static const std::vector<Bleacher> b[kVenues] = {
        {{-1, -1.6f, 3.6f, 11.45f, F, 1, 0.8f, 0, 0.62f, 0.8f, {}}},                                    // a bench for parents along the wall
        {{-1, -35.f, 5.f, 8.7f, F + 0.40f, 6, 0.80f, 0.40f, 0.56f, 0.80f, {-25.f, -15.f, -5.f}}},
        {{-1, -40.f, 10.f, 12.0f, 0.75f, 10, 0.82f, 0.43f, 0.52f, 0.88f, {-28.f, -15.f, -2.f}}, {1, -40.f, 10.f, 12.2f, 0.75f, 10, 0.82f, 0.43f, 0.52f, 0.84f, {-28.f, -15.f, -2.f}}},
        {}};
    return b[v];
}
JudgesRow judgesRow(int v) {
    if (v == kTownHall) return {-5.6f, 1.7f, -6.75f, 4};
    if (v == kNational) return {-6.4f, 1.9f, -9.3f, 5};
    return {0, 0, 0, 0};
}

namespace {

struct Room : Parts {
    Geo wood, brick, block, slat;     // floor_wood, brick, block, slats: tiling
    Geo pic, glow, glass;             // the venue's own atlas: printed, lit from inside, daylight
    Geo floor, roof;
    Geo over;                         // beams and strings overhead: no shadow on the floor (hall shadows come from straight above)
};

// The four walls, each with s metres from its left end as one looks at it.
enum { wFar = 0, wEnd, wNear, wStart };     // at -y, +x (behind the mat), +y, -x (behind the run-up)
struct Walls {
    float x0, x1, y0, y1;
    V3 at(int w, float s, float z, float off = 0) const {
        switch (w) {
            case wFar: return {x1 - s, y0 + off, z};
            case wEnd: return {x1 - off, y1 - s, z};
            case wNear: return {x0 + s, y1 - off, z};
            default: return {x0 + off, y0 + s, z};
        }
    }
    static V3 r(int w) { static const V3 d[4] = {{-1, 0, 0}, {0, -1, 0}, {1, 0, 0}, {0, 1, 0}}; return d[w]; }
    static V3 n(int w) { static const V3 d[4] = {{0, 1, 0}, {-1, 0, 0}, {0, -1, 0}, {1, 0, 0}}; return d[w]; }
    float len(int w) const { return w % 2 ? y1 - y0 : x1 - x0; }
    float s(int w, float xy) const { return w == wFar ? x1 - xy : w == wEnd ? y1 - xy : w == wNear ? xy - x0 : xy - y0; }

    // a stretch of wall with a tiling picture
    void face(Geo& g, int w, float s0, float s1, float z0, float z1, float tile, V3 c = {1, 1, 1}) const {
        g.panel(at(w, s0, z0), r(w) * (s1 - s0), {0, 0, z1 - z0}, {s0 / tile, -z1 / tile, s1 / tile, -z0 / tile}, c);
    }
    // box on the wall
    void bar(Geo& g, int w, float s0, float s1, float z0, float z1, float o0, float o1, V3 c) const { g.prism(at(w, s0, z0, o0), r(w) * (s1 - s0), n(w) * (o1 - o0), {0, 0, z1 - z0}, c); }
    void pad(Geo& g, int w, float s0, float s1, float z0, float z1, float o0, float o1, float round, V3 c) const { g.pad(at(w, s0, z0, o0), r(w) * (s1 - s0), n(w) * (o1 - o0), {0, 0, z1 - z0}, round, c); }
    // picture hanging on it
    void hang(Geo& g, int w, float s, float z, float wide, float high, UV t, float off = 0.03f, V3 c = {1, 1, 1}) const { g.panel(at(w, s, z, off), r(w) * wide, {0, 0, high}, t, c); }
};

// ------------------------------------------------------- things in every hall
// A row of windows; fills the wall between them.
void windows(Room& p, const Walls& W, int w, Geo& wall, float tile, V3 wallCol, const WindowRow& row, UV view, float bright, V3 frame) {
    float s = 0;
    const float deep = 0.22f, wide = row.wide, z0 = row.z0, z1 = row.z1, h = z1 - z0;
    const int panes = row.panes();
    for (int k = 0; k <= row.n; ++k) {
        const float e = k < row.n ? row.first + row.pitch * float(k) : W.len(w);
        W.face(wall, w, s, e, z0, z1, tile, wallCol);
        if (k == row.n) break;
        s = e + wide;
        const float cut = 0.12f * rnd(k * 3 + w), u = view.u1 - view.u0;       // not the same clouds in each
        const bool flip = k % 2;
        UV t{view.u0 + u * cut, view.v0, view.u1 - u * (0.12f - cut), view.v1};
        if (flip) std::swap(t.u0, t.u1);
        p.glass.panel(W.at(w, e, z0, -deep), W.r(w) * wide, {0, 0, h}, t, V3{1, 1, 1} * bright);
        const V3 in = wallCol * 0.95f;                                              // the reveal
        W.bar(p.over, w, e - .02f, e, z0, z1, -deep, 0.005f, in); W.bar(p.over, w, s, s + .02f, z0, z1, -deep, 0.005f, in);
        W.bar(p.over, w, e, s, z1, z1 + .02f, -deep, 0.005f, in); W.bar(p.over, w, e - .06f, s + .06f, z0 - .05f, z0, -deep, 0.07f, frame);
        const int n = panes;
        for (int i = 0; i <= n; ++i) { const float c = e + wide * float(i) / float(n); W.bar(p.over, w, std::max(e, c - .035f), std::min(s, c + .035f), z0, z1, -deep + .01f, -deep + .08f, frame); }
        for (float z : {z0, z0 + h * 0.62f, z1 - .06f}) W.bar(p.over, w, e, s, z, z + .06f, -deep + .01f, -deep + .075f, frame);
    }
}

void door(Room& p, const Walls& W, int w, float s, float wide, float high, V3 c, UV exit) {
    W.bar(p.matt, w, s - .08f, s + wide + .08f, F, F + high + .08f, 0, .05f, c * 0.55f);
    const int n = wide > 1.3f ? 2 : 1;
    for (int k = 0; k < n; ++k) {
        const float a = s + wide * float(k) / float(n) + .01f, b = s + wide * float(k + 1) / float(n) - .01f;
        W.bar(p.matt, w, a, b, F + .02f, F + high, .05f, .075f, c);
        W.bar(p.dark, w, a + .16f, b - .16f, F + 1.25f, F + high - .2f, .076f, .082f, srgb(.16f, .20f, .24f));
        const float g = k == 0 && n == 2 ? b - .10f : a + .06f;
        W.bar(p.steel, w, g, g + .035f, F + .98f, F + 1.16f, .078f, .13f, kSteel);
    }
    W.bar(p.dark, w, s + wide / 2 - .24f, s + wide / 2 + .24f, F + high + .16f, F + high + .38f, 0, .06f, kCase);
    W.hang(p.glow, w, s + wide / 2 - .22f, F + high + .17f, .44f, .20f, exit, .066f);
}

// Wall bars, n frames of 0.95 m.
void wallBars(Room& p, const Walls& W, int w, float s, int n, float high = 2.6f) {
    const V3 post = srgb(.74f, .54f, .34f), rung = srgb(.84f, .66f, .44f);
    for (int k = 0; k <= n; ++k) W.bar(p.matt, w, s + .95f * float(k) - .02f, s + .95f * float(k) + .02f, F + .05f, F + high, .0f, .12f, post);
    for (float z = F + .22f; z < F + high - .05f; z += .16f) p.matt.tube(W.at(w, s, z, .085f), W.at(w, s + .95f * float(n), z, .085f), .018f, rung, 6);
}

// Low bench: seat of timber (or a colour) on steel feet.
void bench(Room& p, V3 a, V3 along, float len, V3 c) {
    const V3 d = normalize(along), n = cross({0, 0, 1}, d);
    p.matt.pad(a + V3{0, 0, .40f} - n * .15f, d * len, n * .30f, {0, 0, .045f}, .012f, c);
    for (float s = .25f; s < len; s += std::max(.8f, (len - .5f) / std::max(1.f, std::floor((len - .5f) / 1.8f)))) for (float o : {-.12f, .12f})
        p.steel.tube(a + d * s + n * o + V3{0, 0, .40f}, a + d * s + n * (o * 1.25f), .017f, kSteel, 6);
}

// Pile of thick mats, a little out of line.
void pile(Room& p, float x, float y, float wx, float wy, const std::vector<std::pair<float, V3>>& mats, int seed) {
    float z = F;
    for (size_t k = 0; k < mats.size(); ++k) {
        const float ox = (rnd(seed + int(k) * 5) - .5f) * .12f, oy = (rnd(seed + int(k) * 7 + 1) - .5f) * .10f, h = mats[k].first;
        p.vinyl.padBox({x + ox, y + oy, z}, {x + wx + ox, y + wy + oy, z + h - .006f}, std::min(.045f, h * .3f), mats[k].second);
        z += h;
    }
}

// Wedge for walking over backwards: high at one end.
void wedge(Room& p, float x, float y, float wx, float wy, float h, V3 c) {
    const V3 a{x, y, F}, l{wx, 0, 0}, w{0, wy, 0};
    p.vinyl.prism(a, l, w, {0, 0, .04f}, c);
    const V3 o{x, y, F + .04f};
    p.vinyl.panel(o, l + V3{0, 0, h}, w, {0, 0, wx, wy}, c);
    p.vinyl.panel(o + l, w, {0, 0, h}, {0, 0, wy, h}, c * .85f);
    for (float s : {0.f, 1.f}) {
        const V3 q = o + w * s, n{0, s > 0 ? 1.f : -1.f, 0};
        p.vinyl.tri(p.vinyl.vert(q, n, c * .85f), p.vinyl.vert(q + l, n, c * .85f), p.vinyl.vert(q + l + V3{0, 0, h}, n, c * .85f));
    }
}

// Rows of long lamps under the roof.
void tubes(Room& p, const std::vector<float>& ys, float x0, float x1, float step, float z, float len, float bright, V3 tint) {
    for (float y : ys) for (float x = x0; x + len <= x1; x += step) {
        p.rig.block({x, y - .16f, z}, {x + len, y + .16f, z + .09f}, srgb(.80f, .80f, .80f));
        p.lamps.panel({x + .03f, y + .13f, z - .004f}, {len - .06f, 0, 0}, {0, -.26f, 0}, {}, tint * bright);
        for (float s : {.15f, .85f}) p.rig.tube({x + len * s, y, z + .09f}, {x + len * s, y, z + .8f}, .008f, srgb(.5f, .5f, .5f), 4);
    }
}

// Table with a cloth and n chairs for the judges, laptops on it.
void judgesTable(Room& p, const JudgesRow& j, float z, UV cloth, UV laptop, V3 top, V3 seat) {
    const float x0 = j.x0 - .95f, x1 = j.x0 + j.step * float(j.n - 1) + .95f, yf = j.y + 1.08f, yr = j.y + .42f, zt = z + .74f;
    p.matt.padBox({x0, yr, zt - .03f}, {x1, yf + .015f, zt}, .010f, top);
    p.pic.panel({x1 - .01f, yf + .02f, z + .03f}, {-(x1 - x0 - .02f), 0, 0}, {0, 0, .69f}, cloth);
    for (float x : {x0 + .01f, x1 - .01f}) p.matt.block({x - .01f, yr + .06f, z + .03f}, {x + .01f, yf + .02f, zt - .03f}, top * .7f);
    for (int k = 0; k < j.n; ++k) {
        const float x = j.x0 + j.step * float(k), y = yr + .10f;
        chair(p, x, j.y, z, seat);
        p.dark.padBox({x - .17f, y, zt}, {x + .17f, y + .23f, zt + .018f}, .006f, srgb(.30f, .31f, .33f));
        p.dark.pad({x - .17f, y + .23f, zt + .015f}, {.34f, 0, 0}, {0, .07f, .22f}, {0, .012f, -.004f}, .004f, srgb(.30f, .31f, .33f));
        p.glow.panel({x + .155f, y + .227f, zt + .03f}, {-.31f, 0, 0}, {0, .058f, .185f}, laptop);
        p.matt.padBox({x + .30f, y + .02f, zt}, {x + .51f, y + .28f, zt + .012f}, .004f, kWhite);
        p.matt.tube({x - .42f, y + .26f, zt}, {x - .42f, y + .26f, zt + .17f}, .031f, srgb(.55f, .72f, .86f), 8, true);
        p.matt.tube({x - .42f, y + .26f, zt + .17f}, {x - .42f, y + .26f, zt + .21f}, .014f, srgb(.15f, .3f, .75f), 6, true);
    }
}

// Steps, benches or seats of a bleacher.
void stand(Room& p, const Bleacher& b, bool seats, V3 tread, V3 riser, V3 bench1, V3 bench2) {
    const float s = float(b.side);
    auto lie = [&](Geo& g, float x0, float x1, float ya, float yb, float z, V3 c) { g.flat(x0, std::min(ya, yb), x1, std::max(ya, yb), z, c); };
    const auto X = b.places();
    for (int r = 0; r < b.rows; ++r) {
        const float ya = b.rowY(r), yb = b.rowY(r + 1), z = b.rowZ(r), zp = r ? b.rowZ(r - 1) : F;
        lie(p.stands, b.x0, b.x1, ya, yb, z, tread);
        p.stands.panel(s < 0 ? V3{b.x1, ya, zp} : V3{b.x0, ya, zp}, {s * (b.x1 - b.x0), 0, 0}, {0, 0, z - zp}, {}, riser);
        for (float a : b.aisles) if (r + 1 < b.rows) {
            p.stands.block({a - .6f, std::min(yb, yb - s * .40f), z}, {a + .6f, std::max(yb, yb - s * .40f), z + b.rise / 2}, riser * 1.5f);
            p.stands.block({a - .6f, std::min(yb - s * .41f, yb - s * .36f), z + b.rise / 2 - .035f}, {a + .6f, std::max(yb - s * .41f, yb - s * .36f), z + b.rise / 2 + .004f}, srgb(.80f, .78f, .60f));
        }
        const float yc = ya + s * .58f, zs = z + .43f;
        if (!seats) {
            for (const auto& q : b.sections()) {
                p.matt.padBox({q.first + .05f, yc - .19f, zs - .045f}, {q.second - .05f, yc + .19f, zs}, .012f, bench1);
                for (float x = q.first + .4f; x < q.second; x += 1.6f) p.stands.block({x - .02f, yc - .15f, z}, {x + .02f, yc + .15f, zs - .045f}, riser);
            }
        } else for (size_t k = 0; k < X.size(); ++k) {
            const float x = X[k], w = .22f;
            const V3 c = (rnd(int(k) * 13 + r * 57 + b.side) < .30f ? bench2 : bench1) * (0.88f + 0.24f * rnd(int(k) + r * 31));
            p.seats.block({x - w, std::min(yc - s * .20f, yc + s * .20f), zs - .05f}, {x + w, std::max(yc - s * .20f, yc + s * .20f), zs}, c);
            p.seats.prism({x - w, yc + s * .20f, zs - .02f}, {2 * w, 0, 0}, {0, s * .045f, 0}, {0, s * .07f, .42f}, c);
        }
    }
    // rail in front, ends
    const float yr = b.rowY(0) - s * .02f, zr = b.z0 + 1.0f;
    if (b.rows > 1) {
        for (float dz : {0.f, -.28f, -.56f}) p.steel.tube({b.x0, yr, zr + dz}, {b.x1, yr, zr + dz}, dz == 0 ? .022f : .012f, kSteel * .8f, 6);
        for (float x = b.x0; x <= b.x1 + .01f; x += 2.f) p.steel.tube({x, yr, b.z0}, {x, yr, zr}, .018f, kSteel * .8f, 5);
        for (float x : {b.x0, b.x1}) {
            const float o = x == b.x0 ? -1.f : 1.f;
            for (int r = 0; r < b.rows; ++r) p.stands.block({std::min(x, x + o * .10f), std::min(b.rowY(r), b.rowY(r + 1)), F}, {std::max(x, x + o * .10f), std::max(b.rowY(r), b.rowY(r + 1)), b.rowZ(r) + .06f}, riser);
            p.steel.tube({x, b.rowY(0), b.z0 + 1.f}, {x, b.rowY(b.rows), b.rowZ(b.rows) + .9f}, .022f, kSteel * .8f, 6);
            for (int r = 0; r <= b.rows; r += 2) p.steel.tube({x, b.rowY(r), b.rowZ(std::min(r, b.rows - 1))}, {x, b.rowY(r), b.rowZ(r) + 1.f}, .016f, kSteel * .8f, 5);
        }
    }
}

V3 mixed(const V3* c, int n, int k) { return c[int(rnd(k) * float(n)) % n]; }

// ------------------------------------------------------------------ local gym
const UV gName = shot(0, 0, 1024, 384), gView = shot(1024, 0, 512, 384), gCamp = shot(1536, 0, 256, 384), gSteps = shot(1792, 0, 256, 384), gPlan = shot(0, 384, 512, 320),
         gClock = shot(512, 384, 256, 256), gNotes = shot(768, 384, 512, 320), gLockers = shot(0, 720, 512, 304), gExit = shot(512, 720, 160, 80), gPit = shot(512, 848, 1024, 128);

void gym(Room& p) {
    const RoomBox box = roomBox(kGym);
    const Walls W{box.lo.x, box.hi.x, box.lo.y, box.hi.y};
    const float top = box.hi.z, dado = F + 1.5f;
    const V3 white = srgb(.95f, .95f, .93f), blue = srgb(.16f, .35f, .66f), deep = srgb(.10f, .20f, .42f), sun = srgb(.93f, .70f, .16f), red = srgb(.78f, .16f, .17f), green = srgb(.20f, .55f, .34f);
    const V3 pine = srgb(.80f, .62f, .40f);
    // painted blocks: blue below, white above, a thin yellow line between
    for (int w = 0; w < 4; ++w) {
        W.face(p.block, w, 0, W.len(w), F, dado, 2.f, srgb(.30f, .50f, .76f));
        W.bar(p.matt, w, 0, W.len(w), dado, dado + .05f, 0, .006f, sun);
        W.bar(p.matt, w, 0, W.len(w), F, F + .10f, 0, .015f, srgb(.20f, .21f, .24f));
    }
    const WindowRow wins = windowRow(kGym);
    for (int w : {int(wFar), int(wNear)}) {
        W.face(p.block, w, 0, W.len(w), dado, 3.5f, 2.f, white);
        windows(p, W, w, p.block, 2.f, white, wins, gView, 3.1f, srgb(.86f, .87f, .88f));
        W.face(p.block, w, 0, W.len(w), 5.3f, top, 2.f, white);
    }
    for (int w : {int(wEnd), int(wStart)}) W.face(p.block, w, 0, W.len(w), dado, top, 2.f, white);

    // floor: grey rubber, and blue carpet on springs with a white edge
    p.floor.gridZ(W.x0, W.x1, W.y0, W.y1, F, 8, 4, srgb(.50f, .53f, .56f));
    p.vinyl.padBox({-19.5f, -11.3f, F}, {-5.5f, -4.9f, F + .10f}, .03f, srgb(.17f, .36f, .72f));
    for (float x = -17.5f; x < -5.6f; x += 2.f) p.print.flat(x - .006f, -11.28f, x + .006f, -4.92f, F + .102f, deep);
    for (float y : {-11.0f, -5.25f}) p.print.flat(-19.2f, y, -5.8f, y + .05f, F + .104f, kWhite);
    for (float x : {-19.2f, -5.85f}) p.print.flat(x, -11.0f, x + .05f, -5.20f, F + .104f, kWhite);

    // foam pit in a padded box, cubes in it
    {
        const float x0 = -29.5f, x1 = -21.0f, y0 = -12.4f, y1 = -6.6f, h = .95f;
        const float d = .28f;
        for (float x = x0; x < x1 - .1f; x += (x1 - x0) / 5) {
            p.vinyl.padBox({x + .004f, y1 - d, F}, {x + (x1 - x0) / 5 - .004f, y1, F + h}, .05f, blue);
        }
        for (float x : {x0, x1 - d}) for (int k = 0; k < 3; ++k) p.vinyl.padBox({x, y0 + (y1 - d - y0) / 3 * float(k) + .004f, F}, {x + d, y0 + (y1 - d - y0) / 3 * float(k + 1) - .004f, F + h}, .05f, deep);
        const V3 cols[5] = {srgb(.16f, .38f, .74f), srgb(.90f, .70f, .16f), srgb(.78f, .18f, .18f), srgb(.22f, .55f, .36f), srgb(.42f, .60f, .84f)};
        int k = 0;
        for (float x = x0 + d + .10f; x < x1 - d; x += .205f) for (float y = y0 + .1f; y < y1 - d - .05f; y += .205f, ++k) {
            const float a = rnd(k) * 6.28f, t = (rnd(k + 991) - .5f) * 1.5f, sz = .20f;
            const V3 e0 = normalize(V3{std::cos(a), std::sin(a), t}), e1 = normalize(cross({0, 0, 1}, e0)), e2 = cross(e0, e1);
            const V3 c{x + (rnd(k + 17) - .5f) * .10f, y + (rnd(k + 29) - .5f) * .10f, F + h - .26f + .22f * rnd(k + 71) - .10f * std::sin(x * 1.3f) * std::cos(y * 1.1f)};
            p.matt.prism(c - (e0 + e1 + e2) * (sz / 2), e0 * sz, e1 * sz, e2 * sz, mixed(cols, 5, k * 3 + 5));
        }
        W.hang(p.pic, wFar, W.s(wFar, (x0 + x1) / 2) - 3.f, 2.35f, 6.f, .75f, gPit, .02f);
    }
    trampoline(p, -36.6f, -8.6f);
    // blocks and wedges to learn on, by the sprung floor
    pile(p, -4.6f, -11.9f, 2.4f, 1.4f, {{.30f, blue}, {.30f, red}, {.20f, blue}, {.20f, sun}}, 3);
    pile(p, 5.0f, -12.2f, 3.0f, 1.9f, {{.40f, deep}, {.40f, deep}, {.30f, green}, {.12f, blue}, {.12f, blue}, {.12f, red}}, 9);
    pile(p, 9.0f, -12.2f, 3.0f, 1.9f, {{.40f, blue}, {.40f, blue}, {.40f, deep}}, 21);
    wedge(p, -9.2f, -10.6f, 1.9f, 1.3f, .55f, green);
    p.vinyl.padBox({-14.8f, -10.9f, F + .10f}, {-13.3f, -10.0f, F + .75f}, .07f, red);
    for (int k = 0; k < 2; ++k) {                                       // drum to roll over
        const float x = -17.8f + 2.1f * float(k), r = .40f - .08f * float(k);
        p.vinyl.tube({x, -10.8f, F + .10f + r}, {x, -9.7f, F + .10f + r}, r, k ? sun : blue, 20, true);
    }
    // vaulting box and a springboard
    {
        const float x = -2.6f, y = -7.4f;
        for (int k = 0; k < 4; ++k) p.matt.prism({x + .03f * float(k), y + .02f * float(k), F + .24f * float(k)}, {1.4f - .06f * float(k), 0, 0}, {0, .62f - .04f * float(k), 0}, {0, 0, .232f}, k % 2 ? pine : pine * .92f);
        p.matt.padBox({x + .10f, y + .06f, F + .96f}, {x + 1.30f, y + .56f, F + 1.10f}, .05f, srgb(.52f, .33f, .19f));
        p.matt.prism({x - 1.7f, y, F + .03f}, {1.2f, 0, .17f}, {0, .62f, 0}, {-.005f, 0, .03f}, srgb(.78f, .80f, .82f));
        p.matt.prism({x - 1.7f, y, F}, {1.2f, 0, 0}, {0, .62f, 0}, {0, 0, .03f}, pine);
        for (float yy : {y + .15f, y + .47f}) p.steel.tube({x - .75f, yy, F + .03f}, {x - .75f, yy, F + .16f}, .035f, kSteel, 8);
    }
    // bench for the team in front of the sprung floor
    bench(p, {-14.6f, -4.35f, F}, {1, 0, 0}, 4.2f, pine);
    for (int k = 0; k < 4; ++k) {                                       // bags and bottles
        const float x = -10.0f + .62f * float(k) + .2f * rnd(k);
        const V3 c[4] = {deep, red, srgb(.12f, .12f, .14f), green};
        if (k < 3) p.matt.padBox({x, -4.55f, F}, {x + .48f, -4.28f, F + .27f}, .09f, c[k]);
        p.matt.tube({x - .08f, -4.15f, F}, {x - .08f, -4.15f, F + .20f}, .034f, c[(k + 2) % 4], 8, true);
    }
    // far wall: bars, the coach's board, clock, posters, bench for parents
    wallBars(p, W, wFar, W.s(wFar, -5.6f), 9);
    {
        const float mid = W.s(wFar, 1.f);
        bench(p, {-1.6f, -12.10f, F}, {1, 0, 0}, 5.2f, pine);
        W.bar(p.steel, wFar, mid - 1.05f, mid + 1.05f, 1.33f, 2.63f, 0, .025f, kSteel);
        W.hang(p.pic, wFar, mid - 1.0f, 1.36f, 2.0f, 1.24f, gPlan);
        W.hang(p.pic, wFar, mid - 2.4f, 1.35f, .86f, 1.29f, gCamp, .012f);
        W.hang(p.pic, wFar, mid + 1.5f, 1.35f, .86f, 1.29f, gSteps, .012f);
    }
    door(p, W, wFar, W.s(wFar, 14.8f), 1.8f, 2.1f, blue, gExit);
    // wall with the windows behind the camera: lockers, notices, bench, door
    W.bar(p.matt, wNear, 14.f, 18.8f, F, F + 1.9f, 0, .45f, srgb(.33f, .45f, .60f));
    for (int k = 0; k < 2; ++k) W.hang(p.pic, wNear, 14.f + 2.4f * float(k), F + .02f, 2.4f, 1.86f, gLockers, .455f);
    bench(p, {-32.0f, 8.75f, F}, {1, 0, 0}, 3.6f, pine);
    W.hang(p.pic, wNear, 21.f, 1.4f, 2.2f, 1.38f, gNotes);
    door(p, W, wNear, 26.f, 1.8f, 2.1f, blue, gExit);
    wallBars(p, W, wNear, 33.f, 8);
    W.hang(p.pic, wNear, 43.f, 1.4f, .9f, 1.35f, gCamp); W.hang(p.pic, wNear, 44.4f, 1.4f, .9f, 1.35f, gSteps);

    // behind the mat: the club's name, pennants, more mats against the wall
    W.hang(p.pic, wEnd, 5.6f, 1.95f, 9.6f, 3.6f, gName, .004f);
    W.hang(p.pic, wEnd, 17.2f, 3.4f, 1.1f, 1.1f, gClock, .004f);
    for (int k = 0; k < 6; ++k) {
        const float s = .55f + .78f * float(k);
        W.hang(p.pic, wEnd, s, 3.3f, .62f, 1.24f, shot(1280.f + 128.f * float(k), 384, 128, 256), .03f);
        p.matt.tube(W.at(wEnd, s - .04f, 4.55f, .03f), W.at(wEnd, s + .66f, 4.55f, .03f), .014f, pine, 6);
    }
    for (int k = 0; k < 4; ++k) {                                       // leaning on it
        const float s = 2.6f + 2.35f * float(k);
        p.vinyl.pad(W.at(wEnd, s, F, .55f - .05f * float(k % 2)), {0, -2.2f, 0}, {.38f, 0, 1.92f}, {.24f, 0, -.05f}, .04f, k % 2 ? deep : blue);
    }
    door(p, W, wEnd, 19.4f, .95f, 2.05f, blue, gExit);
    // behind the run-up: big roller door, bars, rings of tape and rope
    {
        const float s0 = 2.2f, s1 = 6.0f, z1 = F + 3.4f;
        W.bar(p.matt, wStart, s0 - .12f, s1 + .12f, F, z1 + .30f, 0, .04f, srgb(.46f, .48f, .50f));
        for (float z = F + .02f; z < z1; z += .17f) W.pad(p.matt, wStart, s0, s1, z, z + .165f, .02f, .075f, .02f, srgb(.76f, .78f, .80f));
        wallBars(p, W, wStart, 15.0f, 6);
        W.hang(p.pic, wStart, 7.6f, 2.0f, 6.4f, 2.4f, gName, .004f);
        pile(p, -46.3f, 6.4f, 1.5f, 2.6f, {{.30f, deep}, {.30f, blue}, {.30f, deep}}, 33);
    }
    // roof: white sheets on steel, tubes, two climbing ropes
    p.roof.panel({W.x0, W.y1, top}, {W.len(wNear), 0, 0}, {0, W.y0 - W.y1, 0}, {}, srgb(.86f, .87f, .88f));
    for (float x = W.x0 + 2.f; x < W.x1; x += 5.0f) {
        truss(p, {x, W.y0, top - .55f}, {x, W.y1, top - .55f});
        p.rig.block({x + 2.45f, W.y0, top - .12f}, {x + 2.55f, W.y1, top}, srgb(.72f, .73f, .75f));
    }
    for (float y : {-9.f, -4.f, 1.f, 6.f}) p.rig.block({W.x0, y - .05f, top - .16f}, {W.x1, y + .05f, top - .06f}, srgb(.72f, .73f, .75f));
    tubes(p, {-8.8f, -3.2f, 2.2f, 7.4f}, W.x0 + 3.f, W.x1, 5.f, top - 1.05f, 3.0f, .42f, srgb(.97f, .99f, 1.f));
    p.rig.tube({W.x0, 4.6f, top - .45f}, {W.x1, 4.6f, top - .45f}, .20f, srgb(.70f, .72f, .74f), 14);
    for (float x : {-30.6f, -20.2f}) p.over.path({{x, -5.6f, top - .8f}, {x + .02f, -5.6f, 2.f}, {x, -5.58f, F + .4f}}, .019f, srgb(.74f, .62f, .42f), 6);
}

// ------------------------------------------------------------ town sports hall
const UV tCup = shot(0, 0, 1024, 256), tView = shot(1024, 0, 512, 384), tScore = shot(1536, 0, 512, 384), tCloth = shot(0, 640, 1024, 128), tList = shot(1536, 384, 256, 384), tExit = shot(1792, 384, 160, 80), tLaptop = shot(1792, 464, 256, 160);
UV shop(int k) { k = ((k % 6) + 6) % 6; return shot(512.f * float(k % 3), 384.f + 128.f * float(k / 3), 512, 128); }

// Bent line on the floor.
void arcLine(Geo& g, float cx, float cy, float r, float a0, float a1, float w, float z, V3 c, float dash = 0) {
    const int n = std::max(8, int(std::fabs(a1 - a0) * r / .25f));
    for (int k = 0; k < n; ++k) {
        if (dash > 0 && std::fmod(std::fabs(a1 - a0) * r * float(k) / float(n), 2 * dash) > dash) continue;
        const float a = a0 + (a1 - a0) * float(k) / float(n), b = a0 + (a1 - a0) * float(k + 1) / float(n);
        auto P = [&](float q, float rr) { return V3{cx + rr * std::cos(q), cy + rr * std::sin(q), z}; };
        const V3 up{0, 0, 1};
        g.quad4(g.vert(P(a, r - w), up, c), g.vert(P(b, r - w), up, c), g.vert(P(b, r), up, c), g.vert(P(a, r), up, c));
    }
}

void basket(Room& p, const Walls& W, int w, float s) {
    const V3 grey = srgb(.52f, .54f, .56f);
    const float z = F + 2.95f;
    W.bar(p.matt, w, s - .9f, s + .9f, z, z + 1.05f, 1.20f, 1.23f, srgb(.93f, .93f, .94f));
    for (const auto& q : {std::array<float, 4>{-.9f, .9f, 0, .05f}, {-.9f, .9f, 1.f, 1.05f}, {-.9f, -.85f, 0, 1.05f}, {.85f, .9f, 0, 1.05f}, {-.30f, .30f, .15f, .20f}, {-.30f, .30f, .55f, .60f}, {-.30f, -.25f, .15f, .60f}, {.25f, .30f, .15f, .60f}})
        W.bar(p.matt, w, s + q[0], s + q[1], z + q[2], z + q[3], 1.231f, 1.236f, srgb(.80f, .16f, .12f));
    for (float o : {-.5f, .5f}) { p.steel.tube(W.at(w, s + o, z + .1f, 0), W.at(w, s + o, z + .15f, 1.2f), .03f, grey); p.steel.tube(W.at(w, s + o, z + 1.6f, 0), W.at(w, s + o, z + .9f, 1.2f), .025f, grey); }
    const V3 c = W.at(w, s, z + .10f, 1.62f);
    const V3 a = W.r(w), b = W.n(w);
    std::vector<V3> ring, low;
    for (int k = 0; k <= 16; ++k) { const float q = 2 * kPi * float(k) / 16; ring.push_back(c + a * (.225f * std::cos(q)) + b * (.225f * std::sin(q))); low.push_back(c + a * (.14f * std::cos(q + .2f)) + b * (.14f * std::sin(q + .2f)) - V3{0, 0, .40f}); }
    p.matt.path(ring, .011f, srgb(.90f, .32f, .10f), 6);
    for (int k = 0; k < 16; ++k) { p.matt.tube(ring[size_t(k)], low[size_t(k)], .004f, kWhite, 3); p.matt.tube(ring[size_t(k) + 1], low[size_t(k)], .004f, kWhite, 3); }
}

void town(Room& p) {
    const RoomBox room = roomBox(kTownHall);
    const Walls W{room.lo.x, room.hi.x, room.lo.y, room.hi.y};
    const float top = room.hi.z, bricks = 2.9f;
    const V3 oak = srgb(.78f, .57f, .36f), white = srgb(.93f, .92f, .88f), green = srgb(.10f, .34f, .28f);
    for (int w = 0; w < 4; ++w) {
        W.face(p.brick, w, 0, W.len(w), F, bricks, 2.f);
        W.bar(p.matt, w, 0, W.len(w), bricks, bricks + .09f, 0, .03f, oak * .8f);
        W.bar(p.matt, w, 0, W.len(w), F, F + .10f, 0, .02f, oak * .7f);
    }
    const WindowRow wins = windowRow(kTownHall);
    for (int w : {int(wFar), int(wNear)}) {
        W.face(p.slat, w, 0, W.len(w), bricks + .09f, 5.2f, 1.f);
        windows(p, W, w, p.slat, 1.f, {1, 1, 1}, wins, tView, 2.9f, oak);
        W.face(p.slat, w, 0, W.len(w), 7.0f, top, 1.f);
    }
    for (int w : {int(wEnd), int(wStart)}) W.face(p.slat, w, 0, W.len(w), bricks + .09f, top, 1.f);

    // the sports floor with the lines of four games
    p.wood.panel({W.x0, W.y0, F}, {W.x1 - W.x0, 0, 0}, {0, W.y1 - W.y0, 0}, {W.x0 / 4, W.y1 / 4, W.x1 / 4, W.y0 / 4});
    {
        Geo& g = p.print;
        const float z = F + .003f;
        auto box = [&](float x0, float y0, float x1, float y1, float w, V3 c, float dz) {
            g.flat(x0, y0, x1, y0 + w, z + dz, c); g.flat(x0, y1 - w, x1, y1, z + dz, c); g.flat(x0, y0, x0 + w, y1, z + dz, c); g.flat(x1 - w, y0, x1, y1, z + dz, c);
        };
        const V3 ink = srgb(.12f, .14f, .20f), blue = srgb(.12f, .32f, .66f), yel = srgb(.90f, .74f, .20f), wh = srgb(.93f, .93f, .92f);
        const float cx = -14.2f, L = 20.f, B = 8.3f;                // handball: 40 m long
        box(cx - L, -B, cx + L, B, .05f, blue, 0); g.flat(cx - .025f, -B, cx + .025f, B, z, blue);
        for (float s : {-1.f, 1.f}) {
            arcLine(g, cx + s * L, 0, 7.5f, s > 0 ? kPi / 2 : -kPi / 2, s > 0 ? 1.5f * kPi : kPi / 2, .05f, z + .0004f, blue);
            arcLine(g, cx + s * L, 0, 10.3f, s > 0 ? kPi * .72f : -kPi * .28f, s > 0 ? 1.28f * kPi : kPi * .28f, .05f, z + .0004f, blue, .15f);
        }
        box(cx - 14.f, -7.5f, cx + 14.f, 7.5f, .05f, ink, .0008f);  // basketball
        arcLine(g, cx, 0, 1.8f, 0, 2 * kPi, .05f, z + .0008f, ink);
        for (float s : {-1.f, 1.f}) arcLine(g, cx + s * 12.4f, 0, 6.75f, s > 0 ? kPi / 2 : -kPi / 2, s > 0 ? 1.5f * kPi : kPi / 2, .05f, z + .0008f, ink);
        for (float x : {cx - 26.f, cx - 9.f, cx + 9.f, cx + 23.f}) { box(x - 6.7f, 8.8f, x + 6.7f, 12.0f, .04f, yel, .0012f); }
        box(cx - 9.f, -8.0f, cx + 9.f, -3.4f, .05f, wh, .0012f);
        for (float x : {cx - 3.f, cx + 3.f}) g.flat(x, -8.0f, x + .05f, 8.f, z + .0012f, wh);
    }
    // stand with timber benches, shop boards along its rail
    for (const Bleacher& b : bleachers(kTownHall)) {
        stand(p, b, false, srgb(.56f, .43f, .29f), srgb(.30f, .25f, .20f), srgb(.84f, .65f, .42f), oak);
        for (int k = 0; k < 10; ++k) {
            const float x1 = b.x1 - 4.f * float(k);
            p.pic.panel({x1 - .08f, b.rowY(0) + .05f, F + .06f}, {-3.84f, 0, 0}, {0, 0, .96f}, shop(k));
            p.matt.block({x1 - 3.94f, b.rowY(0) + .01f, F + .04f}, {x1 - .06f, b.rowY(0) + .04f, F + 1.04f}, kWhite);
        }
    }
    judgesTable(p, judgesRow(kTownHall), F, tCloth, tLaptop, srgb(.20f, .30f, .56f), srgb(.80f, .22f, .16f));
    // start and end of the pass: chairs, benches, blue tape barriers
    for (int k = 0; k < 6; ++k) chair(p, 8.4f + .62f * float(k), -6.2f, F, srgb(.80f, .22f, .16f));
    bench(p, {-44.6f, -6.6f, F}, {1, 0, 0}, 4.5f, oak); bench(p, {-38.4f, -7.4f, F}, {1, 0, 0}, 3.0f, oak);
    // near side (behind the side camera): coffee and cake, bars, doors, benches
    {
        const float s = 30.f, z = F + .76f;
        W.bar(p.matt, wNear, s, s + 4.2f, z - .03f, z, 1.0f, 1.8f, kWhite);
        W.hang(p.pic, wNear, s, F + .02f, 4.2f, .72f, shop(0), 1.81f);
        for (int k = 0; k < 9; ++k) {
            const V3 c = W.at(wNear, s + .35f + .42f * float(k), z, 1.35f + .12f * float(k % 2));
            const V3 cakes[4] = {srgb(.42f, .24f, .14f), srgb(.92f, .78f, .56f), srgb(.86f, .42f, .46f), srgb(.94f, .90f, .82f)};
            if (k < 6) { p.matt.tube(c, c + V3{0, 0, .012f}, .17f, kWhite, 14, true); p.matt.tube(c + V3{0, 0, .012f}, c + V3{0, 0, .09f}, .13f, cakes[k % 4], 14, true); }
            else p.steel.tube(c, c + V3{0, 0, .34f}, .07f, k == 7 ? srgb(.7f, .1f, .1f) : kSteel, 12, true);
        }
        wallBars(p, W, wNear, 5.f, 10); wallBars(p, W, wNear, 40.f, 10);
        door(p, W, wNear, 22.f, 2.0f, 2.15f, green, tExit); door(p, W, wNear, 54.f, 2.0f, 2.15f, green, tExit);
        W.hang(p.pic, wNear, 25.f, 1.05f, .7f, 1.05f, tList);
        for (float x : {-30.f, -24.f, 2.f}) bench(p, {x, 12.3f, F}, {1, 0, 0}, 4.f, oak);
    }
    // behind the mat: the cup's banner, scoreboard, basket, way out
    const float mid = W.s(wEnd, 0);
    W.bar(p.matt, wEnd, mid - 4.2f, mid + 4.2f, 2.95f, 5.05f, .05f, .07f, kWhite);
    W.hang(p.pic, wEnd, mid - 4.1f, 3.0f, 8.2f, 2.0f, tCup, .075f);
    for (float s : {mid - 4.2f, mid + 4.2f}) p.matt.tube(W.at(wEnd, s, 5.0f, .06f), W.at(wEnd, s, top, .06f), .008f, kWhite, 4);
    W.bar(p.dark, wEnd, 3.5f, 6.6f, 3.6f, 5.93f, 0, .14f, kCase);
    W.hang(p.glow, wEnd, 3.55f, 3.65f, 3.0f, 2.23f, tScore, .145f);
    basket(p, W, wEnd, 21.8f);
    door(p, W, wEnd, 1.4f, 2.0f, 2.15f, green, tExit); door(p, W, wEnd, 24.2f, 2.0f, 2.15f, green, tExit);
    for (int k = 0; k < 4; ++k) W.hang(p.pic, wEnd, mid - 7.f + 3.55f * float(k), 1.55f, 3.4f, .85f, shop(k + 1), .03f);
    pile(p, 15.2f, -5.f, 3.f, 1.8f, {{.40f, green}, {.40f, green}, {.30f, srgb(.12f, .28f, .52f)}}, 51);
    pile(p, 15.4f, 4.4f, 2.8f, 1.8f, {{.40f, green}, {.30f, srgb(.12f, .28f, .52f)}}, 57);
    // behind the run-up: basket folded up, handball goal pushed to the wall, bars, doors
    basket(p, W, wStart, W.s(wStart, -10.2f));
    wallBars(p, W, wStart, W.s(wStart, 5.6f), 7);
    door(p, W, wStart, W.s(wStart, -7.4f), 2.0f, 2.15f, green, tExit);
    W.hang(p.pic, wStart, W.s(wStart, 0) - 3.4f, 3.3f, 6.8f, 1.7f, tCup, .04f);
    {
        const float a = W.s(wStart, 1.4f);
        for (float s : {a, a + 3.f}) for (int k = 0; k < 10; ++k) W.bar(p.matt, wStart, s - .04f, s + .04f, F + .2f * float(k), F + .2f * float(k + 1), .9f, .98f, k % 2 ? srgb(.78f, .12f, .12f) : kWhite);
        for (int k = 0; k < 15; ++k) W.bar(p.matt, wStart, a + .2f * float(k), a + .2f * float(k + 1), F + 2.f, F + 2.08f, .9f, .98f, k % 2 ? srgb(.78f, .12f, .12f) : kWhite);
        for (int k = 0; k <= 15; ++k) p.matt.tube(W.at(wStart, a + .2f * float(k), F, .25f), W.at(wStart, a + .2f * float(k), F + 2.f, .8f), .003f, kWhite, 3);
        for (int k = 0; k <= 10; ++k) p.matt.tube(W.at(wStart, a, F + .2f * float(k), .25f + .055f * float(k)), W.at(wStart, a + 3.f, F + .2f * float(k), .25f + .055f * float(k)), .003f, kWhite, 3);
    }
    // roof: timber beams, white boards, rows of lamps, strings of little flags across the hall
    p.roof.panel({W.x0, W.y1, top}, {W.len(wNear), 0, 0}, {0, W.y0 - W.y1, 0}, {}, white * .85f);
    for (float x = W.x0 + 2.5f; x < W.x1; x += 5.2f) p.over.block({x - .11f, W.y0, top - .85f}, {x + .11f, W.y1, top}, oak);
    for (float y = -12.f; y < 13.f; y += 3.f) p.over.block({W.x0, y - .05f, top - .20f}, {W.x1, y + .05f, top}, oak * .9f);
    tubes(p, {-10.f, -4.2f, 1.6f, 7.4f}, W.x0 + 3.4f, W.x1, 5.2f, top - .95f, 3.4f, .40f, srgb(1.f, .95f, .86f));
    const V3 cols[5] = {srgb(.80f, .14f, .16f), srgb(.14f, .38f, .74f), srgb(.94f, .74f, .16f), srgb(.16f, .55f, .34f), srgb(.94f, .94f, .92f)};
    int n = 0;
    for (float x : {-40.f, -29.f, -18.f, -7.f, 4.f, 13.f}) {
        const int m = 46;
        auto P = [&](float t) { return V3{x + 1.6f * std::sin(t * 2.6f + x), W.y0 + (W.y1 - W.y0) * t, 6.7f - 4.f * 1.15f * t * (1 - t)}; };
        for (int k = 0; k < m; ++k, ++n) {
            const V3 a = P(float(k) / m), b = P(float(k + 1) / m), d = b - a, c = cols[n % 5], u = normalize(V3{d.y, -d.x, 0});
            p.over.tube(a, b, .005f, kWhite, 3);
            const V3 q = a + d * .5f + u * (.05f * std::sin(float(n) * 1.7f)) - V3{0, 0, .34f};
            p.over.tri(p.over.vert(a + d * .14f, u, c), p.over.vert(b - d * .14f, u, c), p.over.vert(q, u, c));
        }
    }
}

// -------------------------------------------------------------- national arena
const UV nStage = shot(0, 0, 1024, 384), nScore = shot(1024, 0, 1024, 576), nLaptop = shot(1984, 576, 63, 47), nExit = shot(1984, 640, 63, 32), nRed = shot(0, 896, 1024, 128);
UV nBoard(int k) { return shot(0, 384.f + 128.f * float(((k % 4) + 4) % 4), 1024, 128); }
UV nBanner(int k) { return shot(1024.f + 192.f * float(((k % 5) + 5) % 5), 576, 192, 448); }

void national(Room& p) {
    const Walls W{-50.f, 21.5f, -21.5f, 21.5f};
    const float eave = 8.6f, crown = 14.4f;
    const V3 pine = srgb(.84f, .64f, .42f), dark = srgb(.13f, .13f, .15f), red = srgb(.72f, .10f, .15f);
    auto roofZ = [&](float y) { return eave + (crown - eave) * (1 - (y / 21.5f) * (y / 21.5f)); };
    // walls: dark below, timber slats behind the stands, end walls dark with slats at the top
    for (int w : {int(wFar), int(wNear)}) { W.face(p.stands, w, 0, W.len(w), F, 5.f, 1.f, dark); W.face(p.slat, w, 0, W.len(w), 5.f, eave, 1.f, {.8f, .8f, .8f}); }
    for (int w : {int(wEnd), int(wStart)}) W.face(p.stands, w, 0, W.len(w), F, crown, 1.f, dark);
    p.floor.gridZ(W.x0, W.x1, W.y0, W.y1, F, 8, 6, srgb(.33f, .41f, .54f));
    // carpet of the field of play: a lighter lane round the track, white lines
    for (float x = -46.f; x < 16.f; x += 2.f) { p.print.flat(x, -11.4f, x + .012f, -3.05f, F + .002f, srgb(.24f, .30f, .41f)); p.print.flat(x, 3.05f, x + .012f, 11.4f, F + .002f, srgb(.24f, .30f, .41f)); }
    for (float s : {-1.f, 1.f}) p.print.flat(-46.f, s * 3.6f - .03f, 13.f, s * 3.6f + .03f, F + .0026f, kWhite);
    // stands, boards in front
    int k = 0;
    for (const Bleacher& b : bleachers(kNational)) {
        stand(p, b, true, srgb(.33f, .33f, .35f), srgb(.20f, .20f, .22f), srgb(.80f, .80f, .82f), red);
        const float s = float(b.side), y = b.rowY(0) - s * .06f;
        p.dark.block({b.x0, std::min(y, y + s * .04f), F}, {b.x1, std::max(y, y + s * .04f), b.z0 + .1f}, dark);
        for (float x = b.x0; x < b.x1 - .1f; x += 6.25f, ++k)       // printed cloth below the rail
            p.pic.panel(s < 0 ? V3{x + 6.25f, y + .004f, F + .02f} : V3{x, y - .004f, F + .02f}, {s * 6.25f, 0, 0}, {0, 0, .78f}, nRed);
        const float yb = s * (b.y0 - 1.05f);
        for (float x = -45.f; x < 14.f; x += 7.4f, ++k) {
            if (s < 0 && x + 7.4f > -8.5f && x < 3.f) continue;       // the judges sit there
            const V3 a = s < 0 ? V3{x + 7.3f, yb, F} : V3{x, yb, F}, r{s * 7.3f, 0, 0}, n{0, -s, 0};
            p.glow.panel(a + V3{0, 0, .05f} + n * .004f, r, {0, 0, .90f}, nBoard(k * 3 + (s > 0)), V3{1, 1, 1} * .8f);
            p.dark.pad(a - n * .10f, r, n * .10f, {0, 0, .98f}, .012f, kCase);
        }
    }
    judgesTable(p, judgesRow(kNational), F + .16f, nBoard(3), nLaptop, dark, srgb(.88f, .88f, .90f));
    p.matt.padBox({-8.4f, -10.9f, F}, {2.8f, -7.75f, F + .16f}, .012f, srgb(.20f, .21f, .25f));
    p.pic.panel({2.78f, -7.745f, F + .01f}, {-11.16f, 0, 0}, {0, 0, .14f}, nRed);

    // warm-up track with crash mats, benches beside it
    {
        const float y = -7.6f, x0 = -40.f, x1 = -16.f;
        p.vinyl.padBox({x0, y - 1.f, F}, {x1, y + 1.f, F + .22f}, .02f, srgb(.15f, .32f, .62f));
        for (float o : {-.9f, 0.f, .9f}) p.print.flat(x0 + .1f, y + o - .02f, x1 - .1f, y + o + .02f, F + .2225f, kWhite);
        for (float x = x0 + 3.f; x < x1; x += 3.f) p.print.flat(x - .005f, y - .98f, x + .005f, y + .98f, F + .222f, srgb(.08f, .18f, .40f));
        p.vinyl.padBox({x1 + .02f, y - 1.5f, F}, {x1 + 3.f, y + 1.5f, F + .40f}, .05f, red); p.vinyl.padBox({x1 + 3.02f, y - 1.5f, F}, {x1 + 6.f, y + 1.5f, F + .40f}, .05f, red);
        bench(p, {-39.f, -10.2f, F}, {1, 0, 0}, 5.f, pine); bench(p, {-31.f, -10.2f, F}, {1, 0, 0}, 5.f, pine);
        for (int c = 0; c < 5; ++c) chair(p, 6.6f + .62f * float(c), -9.6f, F, srgb(.88f, .88f, .90f));
    }
    // steps for the medals
    for (int c = 0; c < 3; ++c) {
        const float h[3] = {.40f, .60f, .28f}, x = 11.0f, y0 = 5.2f + 1.05f * float(c);
        p.matt.padBox({x, y0, F}, {x + .95f, y0 + 1.03f, F + h[c]}, .012f, c == 1 ? red : kWhite);
    }
    tripodCamera(p, 14.2f, -2.4f, kPi, 1.45f); tripodCamera(p, -20.f, 10.4f, -kPi / 2, 1.45f); tripodCamera(p, -43.2f, 6.2f, -.15f, 1.40f);

    // stage behind the run-up: red wall with the name, wings, a riser
    {
        const float x = -46.6f;
        p.glow.panel({x, -8.f, F + .5f}, {0, 16.f, 0}, {0, 0, 6.f}, nStage, V3{1, 1, 1} * .62f);
        p.dark.block({x - .3f, -8.1f, F}, {x - .004f, 8.1f, F + 6.6f}, kCase);
        for (float s : {-1.f, 1.f}) for (int c = 0; c < 3; ++c) {
            const float y = s * (9.6f + 2.4f * float(c));
            p.pic.panel({x - .2f, y - 1.f, F + .5f}, {0, 2.f, 0}, {0, 0, 4.66f}, nBanner(c + (s > 0 ? 3 : 0)));
            p.dark.block({x - .3f, y - 1.05f, F}, {x - .21f, y + 1.05f, F + 5.2f}, kCase);
        }
        p.matt.padBox({x, -8.1f, F}, {x + 1.4f, 8.1f, F + .30f}, .015f, dark);
        p.pic.panel({x + 1.405f, -8.08f, F + .02f}, {0, 16.16f, 0}, {0, 0, .26f}, nRed);
    }
    // behind the mat: one very large screen, banners each side, boards
    {
        const float x = 19.f, w = 9.6f, h = w * 9 / 16, z = 5.2f;
        p.dark.padBox({x, -w / 2 - .14f, z - h / 2 - .14f}, {x + .3f, w / 2 + .14f, z + h / 2 + .14f}, .03f, kCase);
        p.glow.panel({x - .006f, w / 2, z - h / 2}, {0, -w, 0}, {0, 0, h}, nScore);
        for (float s : {-1.f, 1.f}) p.rig.tube({x + .15f, s * w * .4f, z + h / 2}, {x + .15f, s * w * .4f, roofZ(w * .4f)}, .02f, kBlack, 5);
        for (int c = 0; c < 5; ++c) for (float s : {-1.f, 1.f}) {
            const float y = s * (7.2f + 2.7f * float(c));
            p.pic.panel({x + .3f, y + .95f, 3.2f}, {0, -1.9f, 0}, {0, 0, 4.43f}, nBanner(c + (s > 0 ? 2 : 0)));
            p.dark.tube({x + .3f, y - 1.f, 7.66f}, {x + .3f, y + 1.f, 7.66f}, .025f, kBlack, 6);
            for (float o : {-.8f, .8f}) p.dark.tube({x + .3f, y + o, 7.66f}, {x + .3f, y + o, roofZ(y)}, .006f, kBlack, 4);
        }
        for (int c = 0; c < 3; ++c) {
            const V3 a{15.6f, 11.f - 7.4f * float(c), F};
            p.glow.panel(a + V3{-.004f, 0, .05f}, {0, -7.3f, 0}, {0, 0, .90f}, nBoard(c * 3), V3{1, 1, 1} * .8f);
            p.dark.padBox({a.x, a.y - 7.3f, F}, {a.x + .1f, a.y, F + .98f}, .012f, kCase);
        }
        door(p, W, wEnd, 1.5f, 2.f, 2.2f, dark * 2.f, nExit); door(p, W, wEnd, 39.5f, 2.f, 2.2f, dark * 2.f, nExit);
    }
    // timber arches with a boarded roof
    const int m = 18;
    for (float x = -49.f; x < 21.f; x += 6.9f) {
        for (float s : {-1.f, 1.f}) p.matt.block({x - .20f, std::min(s * 21.45f, s * 20.6f), 4.5f}, {x + .20f, std::max(s * 21.45f, s * 20.6f), eave + .1f}, pine);
        for (int c = 0; c < m; ++c) {
            const float ya = -21.4f + 42.8f * float(c) / m, yb = -21.4f + 42.8f * float(c + 1) / m;
            const V3 a{x - .20f, ya, roofZ(ya) - .95f}, b{x - .20f, yb, roofZ(yb) - .95f};
            p.over.prism(a, {.40f, 0, 0}, b - a, {0, 0, .95f}, pine);
        }
    }
    for (int c = 0; c < m; ++c) {
        const float ya = -21.5f + 43.f * float(c) / m, yb = -21.5f + 43.f * float(c + 1) / m;
        const V3 a{W.x0, yb, roofZ(yb)}, u{0, ya - yb, roofZ(ya) - roofZ(yb)};
        p.roof.panel(a, {W.x1 - W.x0, 0, 0}, u, {}, srgb(.60f, .48f, .35f));
        p.over.block({W.x0, ya - .07f, roofZ(ya) - .26f}, {W.x1, ya + .07f, roofZ(ya) - .02f}, pine * .8f);
    }
    // rig: two long trusses with lamps over the track, cross trusses, loudspeakers, big flags over the stands
    const float z = 9.4f;
    for (float y : {-5.4f, 5.4f}) {
        truss(p, {-44.f, y, z}, {15.f, y, z});
        const float s = y > 0 ? 1.f : -1.f;
        for (float x = -42.8f; x < 15.f; x += 2.2f) {
            const V3 c{x, y - s * .1f, z - .42f}, aim = normalize(V3{0, -s * .52f, -1});
            p.rig.tube(c - aim * .16f, c + aim * .16f, .15f, srgb(.10f, .10f, .11f), 12, true);
            p.lamps.disc(c + aim * .166f, aim, .125f, srgb(1.f, .97f, .92f) * .9f, 14);
            p.beams.beam(c + aim * .17f, c + aim * 4.5f, .125f, .75f, V3{.085f, .078f, .068f});
        }
    }
    for (float x : {-44.f, -24.3f, -4.6f, 15.f}) {
        truss(p, {x, -12.f, z + .45f}, {x, 12.f, z + .45f});
        for (float y : {-10.f, -5.4f, 5.4f, 10.f}) p.rig.tube({x, y, z + .6f}, {x, y, roofZ(y)}, .014f, kBlack, 4);
    }
    for (float x : {-26.f, 0.f}) for (float s : {-1.f, 1.f}) for (int c = 0; c < 5; ++c)
        p.rig.pad({x - .4f, s * 10.2f - .22f, z - .5f - .30f * float(c)}, {.8f, 0, 0}, {0, .44f, 0}, {0, 0, .28f}, .02f, srgb(.10f, .10f, .11f));
    int f = 0;
    for (float s : {-1.f, 1.f}) for (float x = -41.f; x < 12.f; x += 6.9f, ++f) {
        const float w = 1.9f, h = 4.43f, y = s * 17.2f, z0 = 8.0f;
        const V3 r{s * w, 0, 0};
        for (int c = 0; c < 6; ++c) {
            auto P = [&](int q) { const float e = float(q) / 6; return V3{x, y, z0 - .6f} - r * .5f + r * e + V3{0, .05f * std::sin(e * 8.f + float(f)), 0}; };
            const UV t = nBanner(f * 2);
            p.pic.panel(P(c), P(c + 1) - P(c), {0, 0, h * .85f}, {t.u0 + (t.u1 - t.u0) * float(c) / 6, t.v0, t.u0 + (t.u1 - t.u0) * float(c + 1) / 6, t.v1});
        }
        p.rig.tube({x - w / 2 - .05f, y, z0 - .6f + h * .85f}, {x + w / 2 + .05f, y, z0 - .6f + h * .85f}, .025f, kBlack, 6);
    }
}

}  // namespace

void buildVenue(int v, std::vector<EnvPiece>& out) {
    if (v == kWorlds) { buildHall(out); return; }
    Room p;
    const char* atlas = v == kGym ? "gym.jpg" : v == kTownHall ? "town.jpg" : "national.jpg";
    if (v == kGym) gym(p); else if (v == kTownHall) town(p); else national(p);
    // textures the venues share are read once
    static GLuint tile[5] = {};
    static const char* names[5] = {"vinyl.jpg", "floor_wood.jpg", "brick.jpg", "block.jpg", "slats.jpg"};
    auto tiled = [&](int k) { if (!tile[k]) tile[k] = loadTexture(names[k], true); return tile[k]; };
    const GLuint pictures = loadTexture(atlas, false);
    auto add = [&](const Geo& g, int mat, float rough, bool twoSided, bool shadow, GLuint tex = 0, float emissive = 0) {
        if (g.i.empty()) return;
        EnvPiece e;
        e.mesh = g.build(); e.material = mat; e.roughness = rough; e.tex = tex; e.emissive = emissive; e.twoSided = twoSided; e.castShadow = shadow;
        out.push_back(e);
    };
    add(p.vinyl, MatTex, 0.45f, false, true, tiled(0));
    if (!p.bed.i.empty()) add(p.bed, MatTex, 0.75f, true, true, loadTexture("bed.jpg", false));
    add(p.steel, MatPlain, 0.30f, false, true);
    add(p.matt, MatPlain, 0.60f, true, true);
    add(p.over, MatPlain, 0.70f, true, false);
    add(p.dark, MatPlain, 0.50f, false, true);
    add(p.print, MatPlain, 0.90f, true, false);
    add(p.floor, MatFloor, v == kGym ? 0.30f : 0.60f, true, false);
    if (!p.wood.i.empty()) add(p.wood, MatTex, 0.15f, true, false, tiled(1));
    add(p.pic, MatTex, 0.85f, true, false, pictures, 0.06f);
    add(p.glow, MatTex, 0.35f, true, false, pictures, 0.75f);
    add(p.glass, MatTex, 0.30f, true, false, pictures, 1.0f);
    if (!p.brick.i.empty()) add(p.brick, MatTex, 0.95f, true, false, tiled(2));
    if (!p.block.i.empty()) add(p.block, MatTex, 0.90f, true, false, tiled(3));
    if (!p.slat.i.empty()) add(p.slat, MatTex, 0.90f, true, false, tiled(4));
    add(p.seats, MatPlain, 0.50f, false, false);
    add(p.stands, MatPlain, 0.90f, true, false);
    add(p.rig, MatPlain, 0.60f, false, false);
    add(p.lamps, MatEmissive, 1.0f, true, false);
    add(p.roof, MatPlain, 0.95f, true, false);
    add(p.beams, MatBeam, 1.0f, false, false);
    if (std::getenv("TUMBLE_HALL_INFO")) {
        size_t t = 0;
        for (const auto& e : out) t += size_t(e.mesh.count / 3);
        std::fprintf(stderr, "%s: %zu pieces, %zu triangles\n", venueLook(v).name, out.size(), t);
    }
}
