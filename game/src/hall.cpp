#include "hall.hpp"
#include <algorithm>
#include <cmath>

using namespace gfx;

void buildHall(std::vector<EnvPiece>& out) {
    const float x0 = kHallStart, x1 = 0.f, xm = kHallMatEnd, floorZ = kFloorZ;
    const float hallX0 = x0 - 12, hallX1 = xm + 16, hallY = 22, hallH = 14;
    (void)hallH; (void)hallY; (void)hallX0; (void)hallX1; (void)x1;
    // Arena floor: competition carpet
    {
        MeshBuilder b;
        b.gridZ(hallX0, hallX1, -hallY, hallY, floorZ, 8, 8, srgb(0.46f, 0.46f, 0.48f));
        out.push_back({b.build(), MatFloor, 0.9f});
    }
    // LED advertising boards behind the track (far side) - emissive, abstract pattern
    {
        MeshBuilder b;
        const float y = -7.5f, h = 0.8f;
        b.quad({x0 - 2, y, floorZ}, {xm + 8, y, floorZ}, {xm + 8, y, floorZ + h}, {x0 - 2, y, floorZ + h}, srgb(0.15f, 0.45f, 0.95f));
        for (auto& v : b.v) { v.uv[0] = v.p[0]; v.uv[1] = v.p[2] - floorZ; }
        out.push_back({b.build(), MatLED, 1.0f});
        MeshBuilder f;   // board frames / backs
        f.box({x0 - 2, y - 0.25f, floorZ}, {xm + 8, y - 0.01f, floorZ + h + 0.02f}, srgb(0.03f, 0.03f, 0.04f));
        out.push_back({f.build(), MatPlain, 0.6f});
    }
    // Stands with a dim crowd behind the boards, and walls/ceiling in darkness.
    {
        MeshBuilder b;
        const V3 st = srgb(0.22f, 0.23f, 0.27f);
        for (int r = 0; r < 14; ++r) {
            const float yA = -9.0f - 0.85f * r, z = floorZ + 1.0f + 0.45f * r;
            b.box({hallX0 + 4, yA - 0.85f, floorZ}, {hallX1 - 4, yA, z}, st);
        }
        for (auto& v : b.v) { v.uv[0] = v.p[0]; v.uv[1] = v.p[2]; }
        out.push_back({b.build(), MatCrowd, 0.9f});
        MeshBuilder w;
        const V3 wc = srgb(0.07f, 0.07f, 0.10f);
        const float zt = floorZ + hallH, zb = floorZ;
        w.quad({hallX0, -hallY, zb}, {hallX1, -hallY, zb}, {hallX1, -hallY, zt}, {hallX0, -hallY, zt}, wc);
        w.quad({hallX1, hallY, zb}, {hallX0, hallY, zb}, {hallX0, hallY, zt}, {hallX1, hallY, zt}, wc);
        w.quad({hallX0, hallY, zb}, {hallX0, -hallY, zb}, {hallX0, -hallY, zt}, {hallX0, hallY, zt}, wc);
        w.quad({hallX1, -hallY, zb}, {hallX1, hallY, zb}, {hallX1, hallY, zt}, {hallX1, -hallY, zt}, wc);
        w.quad({hallX0, -hallY, zt}, {hallX0, hallY, zt}, {hallX1, hallY, zt}, {hallX1, -hallY, zt}, srgb(0.12f, 0.12f, 0.14f));
        out.push_back({w.build(), MatWall, 0.9f});
    }
    // Back of the hall behind the run-up: black stage curtain with a wide
    // generic wave banner across its foot (no text or logos).
    {
        MeshBuilder c;
        const float xc = x0 - 9.0f;   // behind the down-the-track camera at the start
        c.quad({xc, hallY, floorZ}, {xc, -hallY, floorZ}, {xc, -hallY, floorZ + 11}, {xc, hallY, floorZ + 11}, srgb(0.03f, 0.03f, 0.03f));
        for (auto& v : c.v) { v.uv[0] = v.p[1]; v.uv[1] = v.p[2]; }
        out.push_back({c.build(), MatCurtain, 0.95f});
        MeshBuilder w;   // banner: a gently curved strip in front of the curtain
        const int n = 40;
        for (int i = 0; i < n; ++i) {
            const float ya = -14.f + 28.f * i / n, yb = -14.f + 28.f * (i + 1) / n;
            auto top = [&](float y) { return floorZ + 2.2f + 0.9f * std::sin(y * 0.22f + 0.6f) + 0.5f * std::sin(y * 0.5f); };
            w.quad({xc + 0.3f, yb, floorZ + 0.6f}, {xc + 0.3f, ya, floorZ + 0.6f}, {xc + 0.3f, ya, top(ya)}, {xc + 0.3f, yb, top(yb)}, srgb(1, 1, 1));
        }
        for (auto& v : w.v) { v.uv[0] = -v.p[1] * 1.6f; v.uv[1] = (v.p[2] - floorZ - 0.6f) * 0.5f; }
        out.push_back({w.build(), MatLED, 1.0f});
    }
    // Trampolines along both sides (blue frame pads, black bed, legs), the
    // way the Worlds hall shares the floor with the trampoline event.
    {
        MeshBuilder b, bed;
        const V3 blue = srgb(0.10f, 0.28f, 0.70f), steel = srgb(0.55f, 0.56f, 0.60f), black = srgb(0.03f, 0.03f, 0.035f);
        auto tramp = [&](float cx, float cy) {
            const float hx = 2.6f, hy = 1.5f, z = floorZ + 1.15f, pad = 0.38f;
            b.box({cx - hx, cy - hy, z - 0.08f}, {cx + hx, cy - hy + pad, z}, blue);
            b.box({cx - hx, cy + hy - pad, z - 0.08f}, {cx + hx, cy + hy, z}, blue);
            b.box({cx - hx, cy - hy + pad, z - 0.08f}, {cx - hx + pad, cy + hy - pad, z}, blue);
            b.box({cx + hx - pad, cy - hy + pad, z - 0.08f}, {cx + hx, cy + hy - pad, z}, blue);
            bed.box({cx - hx + pad, cy - hy + pad, z - 0.06f}, {cx + hx - pad, cy + hy - pad, z - 0.04f}, black);
            for (float sx : {-1.f, 1.f}) for (float sy : {-1.f, 1.f})
                b.box({cx + sx * (hx - 0.3f) - 0.04f, cy + sy * (hy - 0.15f) - 0.04f, floorZ}, {cx + sx * (hx - 0.3f) + 0.04f, cy + sy * (hy - 0.15f) + 0.04f, z - 0.08f}, steel);
            // end decks (blue safety platforms)
            b.box({cx - hx - 2.0f, cy - 1.0f, floorZ}, {cx - hx - 0.05f, cy + 1.0f, z - 0.1f}, blue);
            b.box({cx - hx - 2.0f, cy - 1.0f - 1.0f, floorZ}, {cx + hx + 1.0f, cy - 1.6f, floorZ + 0.2f}, srgb(0.16f, 0.36f, 0.78f));
        };
        for (float cx : {x0 + 3.5f, x0 + 11.f, x1 - 3.0f}) tramp(cx, 7.0f);
        for (float cx : {x0 + 6.f, x1 + 1.0f}) tramp(cx, -6.4f);
        out.push_back({b.build(), MatPlain, 0.6f});
        out.push_back({bed.build(), MatPlain, 0.85f});
    }
    // Floor prints beside the track: "TUMBLING" in grey block letters on
    // the safety mats, reading along the run (5x7 dot font).
    {
        static const char* glyph[8][7] = {
            {"11111", "00100", "00100", "00100", "00100", "00100", "00100"},   // T
            {"10001", "10001", "10001", "10001", "10001", "10001", "01110"},   // U
            {"10001", "11011", "10101", "10101", "10001", "10001", "10001"},   // M
            {"11110", "10001", "10001", "11110", "10001", "10001", "11110"},   // B
            {"10000", "10000", "10000", "10000", "10000", "10000", "11111"},   // L
            {"01110", "00100", "00100", "00100", "00100", "00100", "01110"},   // I
            {"10001", "11001", "10101", "10011", "10001", "10001", "10001"},   // N
            {"01110", "10001", "10000", "10111", "10001", "10001", "01110"},   // G
        };
        const int word[8] = {0, 1, 2, 3, 4, 5, 6, 7};
        MeshBuilder b;
        const V3 ink = srgb(0.30f, 0.30f, 0.33f);
        const float px = 0.16f, z = floorZ + 0.052f;
        for (float side : {-1.f, 1.f}) {
            const float yc = side * 2.0f;
            // letters run along +x; their "up" points away from the track
            float xs = x1 - 12.0f;
            for (int li = 0; li < 8; ++li, xs += 6 * px) {
                const auto& g = glyph[word[li]];
                for (int r = 0; r < 7; ++r) for (int c = 0; c < 5; ++c) {
                    if (g[r][c] != '1') continue;
                    const float xa = xs + c * px, ya = yc + side * (3.5f - r) * px;
                    const float yb = ya - side * px;
                    const float ylo = std::min(ya, yb), yhi = std::max(ya, yb);
                    b.quad({xa, ylo, z}, {xa + px, ylo, z}, {xa + px, yhi, z}, {xa, yhi, z}, ink);
                }
            }
        }
        out.push_back({b.build(), MatPlain, 0.9f});
    }
    // Lighting rig: rows of fixtures high above the floor (emissive).
    {
        MeshBuilder b;
        const float zt = floorZ + hallH - 1.5f;
        for (float x = hallX0 + 4; x < hallX1 - 4; x += 4.0f)
            for (float y : {-10.f, -4.f, 3.f, 9.f})
                b.quad({x, y + 0.35f, zt}, {x, y - 0.35f, zt}, {x + 0.7f, y - 0.35f, zt}, {x + 0.7f, y + 0.35f, zt}, srgb(1.0f, 0.97f, 0.92f));
        out.push_back({b.build(), MatEmissive, 1.0f});
    }
}
