#include "tumble/setup.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <sstream>

namespace tumble {
namespace {

// Trampet: European Gymnastics TeamGym directives for equipment 2023: frame 1.20 m square, front 0.25 m,
// back 0.65 to 0.80 m high. Double mini: floor space 3.39 x 1.90 m from the data sheet of the Eurotramp 23200;
// its heights are a [GUESS]. Track 26 x 2 m, mat 6 x 3 x 0.3 m: FIG, as in the rest of the game. Air tracks, the
// heights of plateaus and all limits for the player: [GUESS].
const PieceSpec kSpecs[int(PieceKind::Count)] = {
    // key           name             width  length  min   max  step   height  min   max  step   front
    {"run",        "Run-up",          1.5,   14.0, 10.0, 22.0, 1.0,   0.30,  0.30, 0.30, 0.0,   0.0},
    {"track",      "Track",           2.0,   12.0,  4.0, 26.0, 1.0,   0.30,  0.30, 1.20, 0.30,  0.0},
    {"airtrack",   "Air track",       2.8,   12.0,  4.0, 26.0, 1.0,   0.30,  0.30, 1.20, 0.30,  0.0},
    {"minitramp",  "Mini-tramp",      1.2,    1.2,  1.2,  1.2, 0.0,   0.70,  0.70, 0.70, 0.0,   0.25},
    {"doublemini", "Double mini",     1.9,   3.39, 3.39, 3.39, 0.0,   0.70,  0.70, 0.70, 0.0,   0.45},
    {"mat",        "Landing mat",     3.0,    6.0,  6.0, 10.0, 1.0,   0.30,  0.30, 0.60, 0.30,  0.0},
};
constexpr double kMostLength = 54;   // so that it fits into the smallest hall
constexpr double kSlopeShare = 0.5;  // of the double mini's length that slopes [GUESS]

bool bouncy(PieceKind k) { return k == PieceKind::MiniTramp || k == PieceKind::DoubleMini; }
bool isTrack(PieceKind k) { return k == PieceKind::Track || k == PieceKind::AirTrack; }

double fit(double v, double lo, double hi, double step) {
    if (step > 0) v = lo + step * std::round((v - lo) / step);
    return std::clamp(v, lo, hi);
}

}  // namespace

const PieceSpec& pieceSpec(PieceKind k) { return kSpecs[int(k)]; }

Piece makePiece(PieceKind k) { return {k, pieceSpec(k).length, pieceSpec(k).height}; }

double Setup::start(int i) const {
    double x = 0;
    for (int j = 0; j < i && j < int(pieces.size()); ++j) x += pieces[j].length;
    return x;
}

int Setup::at(double x) const {
    if (x < 0) return -1;
    double end = 0;
    for (int i = 0; i < int(pieces.size()); ++i) {
        end += pieces[i].length;
        if (x < end) return i;
    }
    return -1;
}

double Setup::topAt(double x) const {
    const int i = at(x);
    if (i < 0) return 0;
    const Piece& p = pieces[i];
    if (!bouncy(p.kind)) return p.height;
    const double front = pieceSpec(p.kind).front;
    const double slope = p.length * (p.kind == PieceKind::DoubleMini ? kSlopeShare : 1.0);
    return front + (p.height - front) * std::min(1.0, (x - start(i)) / slope);
}

int Setup::next(PieceKind k, int from) const {
    for (int i = std::max(0, from); i < int(pieces.size()); ++i) if (pieces[i].kind == k) return i;
    return -1;
}

std::string setupProblem(const Setup& s) {
    const auto& p = s.pieces;
    if (p.empty()) return "Put down a run-up first";
    if (p.front().kind != PieceKind::Run) return "It has to begin with a run-up";
    if (p.back().kind != PieceKind::Mat) return "It has to end on a landing mat";
    if (p.size() < 3) return "Put a track or a trampoline between the run-up and the mat";
    if (s.length() > kMostLength + 1e-6) return "Too long for the hall";
    for (int i = 1; i < int(p.size()); ++i) {
        const Piece &a = p[i - 1], &b = p[i];
        if (b.kind == PieceKind::Run) return "Only one run-up, at the beginning";
        if (a.kind == PieceKind::Mat) return "Nothing can come after the mat";
        if (bouncy(a.kind) && bouncy(b.kind)) return "Two trampolines need a track between them";
        if (bouncy(b.kind) && isTrack(a.kind) && a.height > kTrackTop + 1e-6) return "A trampoline can't stand behind a raised track";
        if (!bouncy(a.kind) && !bouncy(b.kind) && b.height > a.height + 1e-6) return "He needs a trampoline to get up there";
        if (!bouncy(b.kind) && a.height - b.height > 0.9 + 1e-6 && !bouncy(a.kind)) return "That is too far down";
    }
    return "";
}

const std::vector<Setup>& readySetups() {
    using K = PieceKind;
    // After the disciplines of the Face Off League final 2025; lengths and heights judged by eye. [GUESS]
    static const std::vector<Setup> v = {
        {"Long track", {{K::Run, 14, 0.3}, {K::AirTrack, 26, 0.3}, {K::Mat, 6, 0.3}}},
        {"Stick it", {{K::Run, 20, 0.3}, makePiece(K::MiniTramp), {K::Mat, 7, 0.3}}},
        {"Double mini", {{K::Run, 18, 0.3}, makePiece(K::DoubleMini), {K::Mat, 6, 0.3}}},
        {"Over and on", {{K::Run, 15, 0.3}, makePiece(K::MiniTramp), {K::AirTrack, 18, 0.3}, {K::Mat, 6, 0.3}}},
        {"Plateau", {{K::Run, 14, 0.3}, makePiece(K::MiniTramp), {K::AirTrack, 9, 0.9}, {K::AirTrack, 14, 0.3}, makePiece(K::DoubleMini), {K::Mat, 6, 0.3}}},
        {"Steps", {{K::Run, 14, 0.3}, makePiece(K::MiniTramp), {K::AirTrack, 8, 1.2}, {K::AirTrack, 8, 0.6}, {K::AirTrack, 10, 0.3}, {K::Mat, 6, 0.3}}},
    };
    return v;
}

Setup randomSetup(unsigned seed) {
    using K = PieceKind;
    std::minstd_rand rng(seed * 2654435761u % 2147483646u + 1u);
    const auto pick = [&](int n) { return int(rng() / 7 % unsigned(n)); };   // (not a std distribution: those differ from one compiler to the next)
    for (;;) {
        Setup s;
        s.name = "Random";
        s.pieces.push_back({K::Run, 14.0 + pick(5), 0.3});
        const K track = pick(3) ? K::AirTrack : K::Track;
        if (pick(4)) {
            s.pieces.push_back(makePiece(K::MiniTramp));
            const int layers = pick(4);                       // 0 to 3 more on top of each other
            if (layers) s.pieces.push_back({track, 7.0 + pick(5), 0.3 + 0.3 * layers});
            if (layers == 3) s.pieces.push_back({track, 6.0 + pick(4), 0.6});
        }
        if (pick(5)) s.pieces.push_back({track, 10.0 + pick(17), 0.3});
        const K last = s.pieces.back().kind;
        if (last != K::MiniTramp && s.pieces.back().height < 0.31 && pick(2)) s.pieces.push_back(makePiece(pick(2) ? K::DoubleMini : K::MiniTramp));
        s.pieces.push_back({K::Mat, 6.0 + pick(2), 0.3});
        if (setupProblem(s).empty()) return s;
    }
}

std::string setupText(const Setup& s) {
    std::string out = s.name + ":";
    for (size_t i = 0; i < s.pieces.size(); ++i) {
        const Piece& p = s.pieces[i];
        char b[64];
        std::snprintf(b, sizeof b, "%s %s %g %g", i ? ";" : "", pieceSpec(p.kind).key, p.length, p.height);
        out += b;
    }
    return out;
}

bool setupFromText(const std::string& text, Setup& out) {
    const size_t colon = text.rfind(':');
    if (colon == std::string::npos) return false;
    Setup s;
    s.name = text.substr(0, colon);
    std::istringstream all(text.substr(colon + 1));
    std::string part;
    while (std::getline(all, part, ';')) {
        std::istringstream is(part);
        std::string key;
        if (!(is >> key)) continue;
        int k = 0;
        while (k < int(PieceKind::Count) && key != kSpecs[k].key) ++k;
        if (k == int(PieceKind::Count) || s.pieces.size() >= 16) return false;
        Piece p = makePiece(PieceKind(k));
        double v;
        if (is >> v) {
            if (!std::isfinite(v)) return false;
            p.length = fit(v, kSpecs[k].minLength, kSpecs[k].maxLength, kSpecs[k].stepLength);
            if (is >> v) {
                if (!std::isfinite(v)) return false;
                p.height = fit(v, kSpecs[k].minHeight, kSpecs[k].maxHeight, kSpecs[k].stepHeight);
            }
        }
        s.pieces.push_back(p);
    }
    if (s.pieces.empty()) return false;
    out = std::move(s);
    return true;
}

}  // namespace tumble
