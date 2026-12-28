// Looks after what stands on the floor at the Face Off: dark grey inflatable tracks with a
// white middle line, several of them on top of each other as a plateau, a red mat.
// Names, marks and patterns are our own.
#include "equipment.hpp"
#include "hall_kit.hpp"

using namespace hallkit;
using tumble::Piece;
using tumble::PieceKind;
using tumble::Setup;

namespace {

constexpr float kLayer = 0.30f;      // height of one inflated track
constexpr float kSoft = 0.28f;       // how thick the soft mat is (film: 0.25 to 0.30)
const V3 kGrey = srgb(0.40f, 0.40f, 0.42f), kSide = srgb(0.10f, 0.10f, 0.115f), kSeam = srgb(0.20f, 0.20f, 0.22f);
const V3 kRed = srgb(0.80f, 0.13f, 0.09f), kPads = srgb(0.10f, 0.11f, 0.14f), kBlueRim = srgb(0.12f, 0.20f, 0.62f);

struct Builder {
    std::vector<EnvPiece>& out;
    int piece = 0;

    EnvPiece& add(const MeshBuilder& b, int material, float rough) {
        out.push_back({b.build(), material, rough});
        out.back().piece = piece;
        return out.back();
    }
    // The surface he stands on: gives under him within x0..x1 and +-half, over `spread` metres,
    // not at all at its edge and fully `rim` metres in from it.
    void surface(const MeshBuilder& b, int material, float rough, float x0, float x1, float half, float spread, float rim) {
        EnvPiece& p = add(b, material, rough);
        p.castShadow = false;
        p.bends = true;
        p.x0 = x0; p.x1 = x1; p.half = half; p.spread = spread; p.rim = rim;
    }

    // One inflated track: rounded sides, a seam along the middle of each.
    void bag(Geo& g, float x0, float x1, float half, float z0, float z1) {
        constexpr int kArc = 8;
        const float h = z1 - z0, bulge = 0.125f * h;
        const auto ring = [&](int k) { const float a = kPi * float(k) / kArc; return std::pair<float, float>(bulge * std::sin(a), z0 + h * 0.5f + h * 0.5f * std::cos(a)); };
        for (int k = 0; k < kArc; ++k) {
            const auto [o0, za] = ring(k);
            const auto [o1, zb] = ring(k + 1);
            const float a = kPi * (k + 0.5f) / kArc;
            const float across = std::sin(a), up = std::cos(a) * 0.4f;
            const V3 c = k == kArc / 2 || k == kArc / 2 - 1 ? kSeam : kSide;
            for (float s : {-1.f, 1.f}) {
                const V3 n = normalize(V3{0, s * across, up}), m = normalize(V3{s * across, 0, up});
                g.quad4(g.vert({x0, s * (half + o0), za}, n, c), g.vert({x1, s * (half + o0), za}, n, c), g.vert({x1, s * (half + o1), zb}, n, c), g.vert({x0, s * (half + o1), zb}, n, c));
                const float x = s < 0 ? x0 : x1;   // the ends bulge less: the next piece stands against them
                g.quad4(g.vert({x + s * o0 * 0.2f, -half, za}, m, c), g.vert({x + s * o0 * 0.2f, half, za}, m, c), g.vert({x + s * o1 * 0.2f, half, zb}, m, c), g.vert({x + s * o1 * 0.2f, -half, zb}, m, c));
            }
        }
    }

    // Level top as a fine grid; uv: metres from its start, and across.
    MeshBuilder top(float x0, float x1, float half, float z, V3 c, float cell = 0.05f) {
        MeshBuilder b;
        b.gridZ(x0, x1, -half, half, z, std::max(1, int((x1 - x0) / cell)), std::max(1, int(2 * half / cell)), c);
        for (auto& v : b.v) { v.uv[0] = v.p[0] - x0; v.uv[1] = v.p[1]; }
        return b;
    }

    // The four sides under a surface that gives. No lid: his feet would press the surface through it.
    void sides(Geo& g, V3 a, V3 b, V3 c) {
        const auto wall = [&](V3 p, V3 q, V3 n) { g.quad4(g.vert({p.x, p.y, a.z}, n, c), g.vert({q.x, q.y, a.z}, n, c), g.vert({q.x, q.y, b.z}, n, c), g.vert({p.x, p.y, b.z}, n, c)); };
        wall({a.x, a.y, 0}, {b.x, a.y, 0}, {0, -1, 0});
        wall({b.x, b.y, 0}, {a.x, b.y, 0}, {0, 1, 0});
        wall({a.x, b.y, 0}, {a.x, a.y, 0}, {-1, 0, 0});
        wall({b.x, a.y, 0}, {b.x, b.y, 0}, {1, 0, 0});
    }

    void run(float x0, float x1, float half, float z) {
        surface(top(x0, x1, half, z, srgb(0.27f, 0.27f, 0.29f), 0.1f), MatFreeTrack, 0.8f, x0, x1, half, 0.3f, 0.02f);
        Geo g;
        sides(g, {x0, -half, F}, {x1, half, z}, kSide);
        add(g, MatPlain, 0.7f);
    }
    void airTrack(float x0, float x1, float half, float z) {
        surface(top(x0, x1, half, z, kGrey), MatFreeTrack, 0.42f, x0, x1, half, 0.75f, 0.15f);   // (as the air track of the beginners, shaders.cpp)
        Geo g;
        const int layers = std::max(1, int((z - F) / kLayer + 0.5f));
        const float h = (z - F) / float(layers);
        for (int k = 0; k < layers; ++k) {
            bag(g, x0, x1, half, F + h * float(k), F + h * float(k + 1));
            if (k + 1 < layers) g.flat(x0, -half, x1, half, F + h * float(k + 1) - 0.001f, kSide);
        }
        add(g, MatSafety, 0.45f);
    }
    // The sprung track of the competitions; higher up it stands on boxes.
    void rodTrack(float x0, float x1, float half, float z) {
        surface(top(x0, x1, half, z, srgb(0.80f, 0.27f, 0.14f)), MatTrack, 0.9f, x0, x1, half, 0.65f, 0.f);
        out.back().length = x1 - x0;
        Geo g;
        const V3 cloth = srgb(0.55f, 0.12f, 0.10f), box = srgb(0.42f, 0.33f, 0.24f);
        const float under = z - kLayer;
        sides(g, {x0, -half, under}, {x1, half, z}, cloth);
        for (float zz = F; zz < under - 0.01f; zz += kLayer)
            for (float x = x0; x < x1 - 0.01f; x += 1.f) g.padBox({x + 0.01f, -half + 0.03f, zz}, {std::min(x + 1.f, x1) - 0.01f, half - 0.03f, zz + kLayer}, 0.015f, box);
        add(g, MatSkirt, 0.9f);
    }
    void mat(float x0, float x1, float half, float z) {
        surface(top(x0, x1, half, z, kRed, 0.04f), MatSplash, 0.5f, x0, x1, half, 0.f, 0.f);
        out.back().length = x1 - x0;
        out.back().foam = true;
        Geo g;
        const float under = std::max(F, z - kSoft);
        const auto wall = [&](V3 p, V3 q, V3 n) {
            const int cells = std::max(1, int(length(q - p) / 0.08f));
            for (int k = 0; k < cells; ++k) {
                const V3 a = p + (q - p) * (float(k) / cells), b = p + (q - p) * (float(k + 1) / cells);
                g.quad4(g.vert({a.x, a.y, under}, n, kSide, 0, 0), g.vert({b.x, b.y, under}, n, kSide, 0, 0), g.vert({b.x, b.y, z}, n, kSide, 0, 1), g.vert({a.x, a.y, z}, n, kSide, 0, 1));
            }
        };
        wall({x0, -half, 0}, {x1, -half, 0}, {0, -1, 0});
        wall({x1, half, 0}, {x0, half, 0}, {0, 1, 0});
        wall({x0, half, 0}, {x0, -half, 0}, {-1, 0, 0});
        wall({x1, -half, 0}, {x1, half, 0}, {1, 0, 0});
        add(g, MatSafety, 0.5f);
        out.back().foam = true;
        if (under - F < 0.05f) return;
        // the base it lies on: only its rim, he sinks in deeper than the foam is thick
        Geo base;
        base.padBox({x0 + 0.01f, -half - 0.25f, F}, {x1 + 0.25f, -half + 0.02f, under}, 0.04f, kPads);
        base.padBox({x0 + 0.01f, half - 0.02f, F}, {x1 + 0.25f, half + 0.25f, under}, 0.04f, kPads);
        base.padBox({x1 - 0.02f, -half, F}, {x1 + 0.25f, half, under}, 0.04f, kPads);
        base.padBox({x0 + 0.01f, -half, F}, {x0 + 0.05f, half, under}, 0.01f, kPads);
        add(base, MatSafety, 0.5f);
    }

    // A woven bed between p (near edge) and q (far edge) with half its width, its springs out to `frame`, and pads.
    void bed(Geo& steel, Geo& pads, V3 p, V3 q, float half, float frameHalf, V3 weave) {
        const V3 e = q - p;
        const float len = length(e);
        MeshBuilder b;
        const int nx = std::max(8, int(len / 0.03f)), ny = std::max(8, int(2 * half / 0.03f));
        b.gridZ(0, 1, -half, half, 0, nx, ny, weave);
        const V3 n = normalize(cross(e, {0, 1, 0})) * -1.f;
        for (auto& v : b.v) {
            const float u = v.p[0];
            v.p[0] = p.x + e.x * u; v.p[2] = p.z + e.z * u;
            v.n[0] = n.x < 0 ? n.x : -std::fabs(n.x); v.n[1] = 0; v.n[2] = std::fabs(n.z);
            v.uv[0] = 2 * u - 1; v.uv[1] = v.p[1] / half;
        }
        surface(b, MatBed, 0.6f, p.x, q.x, half, 0.55f, std::min(half, 0.30f));
        const int springs = int(len / 0.07f);
        for (int k = 0; k < springs; ++k) for (float s : {-1.f, 1.f}) {
            const V3 m = p + e * ((k + 0.5f) / float(springs));
            steel.tube({m.x, s * half, m.z - 0.01f}, {m.x, s * frameHalf, m.z - 0.03f}, 0.008f, kSteel, 4);
        }
        for (float s : {-1.f, 1.f}) {
            const float in = half + 0.05f;
            pads.pad(p + V3{0, s * in, -0.03f}, e, {0, s * (frameHalf + 0.05f - in), 0}, {0, 0, 0.045f}, 0.018f, kPads);
            steel.tube(p + V3{0, s * frameHalf, -0.06f}, q + V3{0, s * frameHalf, -0.06f}, 0.026f, kSteel, 8);
        }
    }
    void leg(Geo& steel, float x, float z, float half, float lean) {
        for (float s : {-1.f, 1.f}) steel.tube({x, s * half, z - 0.06f}, {x + lean, s * half, F + 0.03f}, 0.024f, kSteel, 8);
        steel.tube({x + lean, -half, F + 0.03f}, {x + lean, half, F + 0.03f}, 0.024f, kSteel, 8);
    }

    // The bed lies in the middle of the frame, on the slope from the near to the far edge.
    void miniTramp(float x0, float x1, float half, float front, float back) {
        Geo steel, pads;
        const auto on = [&](float u) { return V3{x0 + (x1 - x0) * u, 0, front + (back - front) * u}; };
        const float share = (1 - float(tumble::kMiniBed / tumble::pieceSpec(PieceKind::MiniTramp).length)) / 2;
        const float bh = float(tumble::kMiniBed) / 2;
        bed(steel, pads, on(share), on(1 - share), bh, half - 0.04f, srgb(0.82f, 0.82f, 0.80f));
        const V3 step = on(1) - on(0);
        for (float u : {0.02f, 1 - share + 0.03f}) pads.pad(on(u) + V3{0, -half + 0.01f, -0.03f}, step * (share - 0.05f), {0, 2 * half - 0.02f, 0}, {0, 0, 0.05f}, 0.02f, kPads);
        const V3 mark = srgb(0.75f, 0.77f, 0.80f);
        for (float s : {-1.f, 1.f}) pads.panel(on(0.15f) + V3{0, s * (half - 0.16f) - 0.03f, 0.019f}, step * 0.70f, {0, 0.06f, 0}, {}, mark);
        for (int k = 0; k < 10; ++k) for (float s : {-1.f, 1.f}) {
            const float y = -bh + 2 * bh * (k + 0.5f) / 10.f;
            const V3 a = on(s < 0 ? share : 1 - share), c = on(s < 0 ? 0.08f : 0.92f);
            steel.tube({a.x, y, a.z - 0.01f}, {c.x, y, c.z - 0.03f}, 0.008f, kSteel, 4);
        }
        for (float u : {0.03f, 0.97f}) steel.tube(on(u) + V3{0, -half + 0.04f, -0.06f}, on(u) + V3{0, half - 0.04f, -0.06f}, 0.026f, kSteel, 8);
        leg(steel, on(0.05f).x, on(0.05f).z, half - 0.06f, 0.f);
        leg(steel, on(0.93f).x, on(0.93f).z, half - 0.06f, -0.10f);
        add(steel, MatPlain, 0.35f);
        add(pads, MatSafety, 0.45f);
    }
    void doubleMini(float x0, float x1, float half, float front, float back, float bend) {
        Geo steel, pads;
        const float bh = float(tumble::kDoubleBed) / 2, zf = front, zb = back;
        const V3 a{x0 + 0.22f, 0, zf + (zb - zf) * 0.22f / bend}, b{x0 + bend, 0, zb}, c{x1 - 0.28f, 0, zb};
        bed(steel, pads, a, b, bh, half - 0.10f, srgb(0.80f, 0.42f, 0.32f));
        bed(steel, pads, b, c, bh, half - 0.10f, srgb(0.80f, 0.42f, 0.32f));
        pads.pad({x0 + 0.01f, -half + 0.05f, zf - 0.03f}, {0.23f, 0, a.z - zf}, {0, 2 * half - 0.10f, 0}, {0, 0, 0.05f}, 0.02f, kBlueRim);
        pads.pad({c.x - 0.01f, -half + 0.05f, zb - 0.03f}, {0.28f, 0, 0}, {0, 2 * half - 0.10f, 0}, {0, 0, 0.05f}, 0.02f, kBlueRim);
        const V3 mark = srgb(0.86f, 0.86f, 0.88f);
        for (float s : {-1.f, 1.f}) {
            pads.panel(a + V3{0.1f, s * (bh + 0.15f) - 0.02f, 0.020f + (b.z - a.z) * 0.1f / (b.x - a.x)}, (b - a) * 0.88f, {0, 0.04f, 0}, {}, mark);
            pads.panel(b + V3{0.1f, s * (bh + 0.15f) - 0.02f, 0.020f}, (c - b) * 0.88f, {0, 0.04f, 0}, {}, mark);
        }
        leg(steel, x0 + 0.35f, zf + 0.03f, half - 0.12f, -0.12f);
        leg(steel, x0 + bend, zb, half - 0.12f, 0.f);
        leg(steel, x1 - 0.30f, zb, half - 0.12f, 0.12f);
        add(steel, MatPlain, 0.35f);
        add(pads, MatSafety, 0.45f);
    }
};

}  // namespace

void buildEquipment(const Setup& s, float x0, std::vector<EnvPiece>& out) {
    Builder b{out};
    for (int i = 0; i < int(s.pieces.size()); ++i) {
        const Piece& p = s.pieces[size_t(i)];
        const auto& spec = tumble::pieceSpec(p.kind);
        b.piece = i;
        const float a = x0 + float(s.start(i)), e = a + float(p.length), half = float(spec.width) / 2;
        const float z = float(p.height - tumble::kTrackTop), front = float(spec.front - tumble::kTrackTop);
        switch (p.kind) {
            case PieceKind::Run: if (!s.runOnFloor()) b.run(a, e, half, z); break;
            case PieceKind::Track: b.rodTrack(a, e, half, z); break;
            case PieceKind::AirTrack: b.airTrack(a, e, half, z); break;
            case PieceKind::MiniTramp: b.miniTramp(a, e, half, front, z); break;
            case PieceKind::DoubleMini: b.doubleMini(a, e, half, front, z, float(p.length * tumble::kDoubleSlope)); break;
            case PieceKind::Mat: b.mat(a, e, half, z); break;
            case PieceKind::Count: break;
        }
    }
}
