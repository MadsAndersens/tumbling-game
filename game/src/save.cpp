#include "save.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;
using namespace tumble;

namespace save {
namespace {
constexpr char kMagic[8] = {'P', 'T', 'R', 'E', 'P', 'L', 'A', '1'};

fs::path replayPath(uint32_t id) { return fs::path(directory()) / ("pass_" + std::to_string(id) + ".replay"); }

// written next to the old file and put in its place, so a crash can't leave half a file
bool replaceFile(const fs::path& to, const std::string& bytes) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    const fs::path tmp = to.string() + ".new";
    {
        std::ofstream f(tmp, std::ios::binary);
        f.write(bytes.data(), std::streamsize(bytes.size()));
        if (!f) return false;
    }
    fs::rename(tmp, to, ec);
    return !ec;
}

struct Out {
    std::string b;
    template <class T> void put(const T& v) { b.append(reinterpret_cast<const char*>(&v), sizeof v); }
    void str(const std::string& s) { put(uint32_t(s.size())); b += s; }
    void num(double v) { put(float(v)); }
};
struct In {
    const std::string& b;
    size_t at = 0;
    bool ok = true;
    template <class T> T get() {
        T v{};
        if (at + sizeof v > b.size()) { ok = false; return v; }
        std::memcpy(&v, b.data() + at, sizeof v);
        at += sizeof v;
        return v;
    }
    std::string str() {
        const uint32_t n = get<uint32_t>();
        if (!ok || n > b.size() - at) { ok = false; return {}; }
        at += n;
        return b.substr(at - n, n);
    }
    double num() { return get<float>(); }
};
}  // namespace

std::vector<tumble::Setup> loadSetups(size_t most) {
    std::vector<tumble::Setup> v;
    std::ifstream f(fs::path(directory()) / "setups.txt");
    tumble::Setup s;
    for (std::string line; v.size() < most && std::getline(f, line);)
        if (tumble::setupFromText(line, s)) v.push_back(s);
    return v;
}

bool storeSetups(const std::vector<tumble::Setup>& s) {
    std::string all;
    for (const auto& one : s) all += tumble::setupText(one) + "\n";
    return replaceFile(fs::path(directory()) / "setups.txt", all);
}

std::string directory() {
    if (const char* d = std::getenv("TUMBLE_SAVE_DIR")) return d;
#ifdef _WIN32
    const char* roaming = std::getenv("APPDATA");
    return std::string(roaming ? roaming : ".") + "/Power Tumbling";
#else
    const char* home = std::getenv("HOME");
    const std::string h = home ? home : ".";
#ifdef __APPLE__
    return h + "/Library/Application Support/Power Tumbling";
#else
    if (const char* x = std::getenv("XDG_DATA_HOME")) return std::string(x) + "/power-tumbling";
    return h + "/.local/share/power-tumbling";
#endif
#endif
}

Data load() {
    Data d;
    std::ifstream f(fs::path(directory()) / "progress.txt");
    for (std::string line; std::getline(f, line);) {
        std::istringstream is(line);
        std::string k;
        is >> k;
        auto record = [&](Record& r) { is >> r.value >> std::ws; std::getline(is, r.skill); };
        if (k == "muted") is >> d.muted;
        else if (k == "elite") is >> d.elite;
        else if (k == "level") is >> d.level;
        else if (k == "key_help") is >> d.keyHelp;
        else if (k == "lesson_slow") is >> d.lessonSlow;
        else if (k == "updates") is >> d.updates;
        else if (k == "camera") is >> d.camera >> d.zoom;
        else if (k == "lessons") is >> d.lessonsDone;
        else if (k == "passes") is >> d.passes;
        else if (k == "stuck") is >> d.stuck;
        else if (k == "places") { for (int i = career::kAirEvents; i < career::kEvents; ++i) is >> d.place[i]; }   // (as before there were the air track ones)
        else if (k == "air_places") { for (int i = 0; i < career::kAirEvents; ++i) is >> d.place[i]; }
        else if (k == "highest") record(d.highest);
        else if (k == "hardest") record(d.hardest);
        else if (k == "fastest") record(d.fastest);
        else if (k == "xp") is >> d.career.xp >> d.career.earned;
        else if (k == "guest") is >> d.career.guest;
        else if (k == "air_track") is >> d.career.airTrack >> d.career.trackOpen;
        else if (k == "keys") { std::string s; is >> std::ws; std::getline(is, s); if (!s.empty()) d.keys.push_back(s); }
        else if (k == "landed") { std::string s; is >> std::ws; std::getline(is, s); if (!s.empty()) d.career.landed.insert(s); }
        else if (k == "quality") {
            std::string q;
            int v = 0;
            is >> q >> v;
            for (int i = 0; i < career::kQualities; ++i) if (q == career::qualities()[i].key) d.career.steps[i] = std::clamp(v, 0, career::kSteps);
        }
        else if (k == "best_level") {   // on a line of its own: older versions still read the list
            uint32_t id = 0;
            int lv = -1;
            is >> id >> lv;
            for (auto& b : d.best) if (b.id == id && lv >= 0 && lv <= 2) b.level = lv;
        } else if (k == "best") {
            Best b;
            is >> b.total >> b.D >> b.E >> b.when >> b.id >> std::ws;
            if (is && std::isfinite(b.total)) { std::getline(is, b.skills); d.best.push_back(b); }
        }
    }
    if (d.level < 0 || d.level > 2) d.level = d.elite ? 2 : 1;
    d.career.xp = std::max(0, d.career.xp);
    d.career.earned = std::max(d.career.earned, d.career.xp);
    std::stable_sort(d.best.begin(), d.best.end(), [](const Best& a, const Best& b) { return a.total > b.total; });
    if (d.best.size() > kBest) d.best.resize(kBest);
    return d;
}

bool store(const Data& d) {
    std::ostringstream o;
    o.precision(10);
    o << "muted " << d.muted << "\nelite " << d.elite << "\nlevel " << d.level << "\nkey_help " << d.keyHelp << "\nlesson_slow " << d.lessonSlow << "\nupdates " << d.updates
      << "\ncamera " << d.camera << ' ' << d.zoom << "\nlessons " << d.lessonsDone << "\npasses " << d.passes << "\nstuck " << d.stuck << "\nplaces";
    for (int i = career::kAirEvents; i < career::kEvents; ++i) o << ' ' << d.place[i];
    o << "\nair_places";
    for (int i = 0; i < career::kAirEvents; ++i) o << ' ' << d.place[i];
    o << '\n';
    auto record = [&](const char* k, const Record& r) { if (r.value > 0) o << k << ' ' << r.value << ' ' << r.skill << '\n'; };
    record("highest", d.highest); record("hardest", d.hardest); record("fastest", d.fastest);
    for (const auto& b : d.best) o << "best " << b.total << ' ' << b.D << ' ' << b.E << ' ' << b.when << ' ' << b.id << ' ' << b.skills << '\n';
    for (const auto& b : d.best) if (b.level >= 0) o << "best_level " << b.id << ' ' << b.level << '\n';
    o << "xp " << d.career.xp << ' ' << d.career.earned << "\nair_track " << d.career.airTrack << ' ' << d.career.trackOpen << "\nguest " << d.career.guest << '\n';
    for (int i = 0; i < career::kQualities; ++i) o << "quality " << career::qualities()[i].key << ' ' << d.career.steps[i] << '\n';
    for (const auto& s : d.career.landed) o << "landed " << s << '\n';
    for (const auto& s : d.keys) o << "keys " << s << '\n';
    return replaceFile(fs::path(directory()) / "progress.txt", o.str());
}

bool writeReplay(uint32_t id, const Recording& r) {
    Out o;
    o.b.append(kMagic, sizeof kMagic);
    o.put(uint32_t(kNumSeg));
    o.num(r.trackEnd); o.num(r.extraRun); o.put(r.seed);
    o.put(uint8_t(r.out.crashed)); o.put(uint8_t(r.out.stuck)); o.str(r.out.reason); o.str(r.out.note);
    o.put(uint32_t(r.out.elements.size()));
    for (const auto& e : r.out.elements) {
        o.str(e.name); o.str(e.technique); o.str(e.timing);
        for (double v : {e.somersault, e.twist, e.peakCom, e.flight, e.vz, e.tTakeoff, e.vx, e.distance, e.kickOut}) o.num(v);
        o.put(uint8_t(e.kind)); o.put(uint8_t(e.shape)); o.put(int8_t(e.came));
    }
    // every other sample: 120 a second
    std::vector<const Sample*> s;
    for (size_t i = 0; i < r.tl.s.size(); ++i) if (i % 2 == 0 || i + 1 == r.tl.s.size()) s.push_back(&r.tl.s[i]);
    o.put(uint32_t(s.size()));
    for (const Sample* q : s) {
        o.num(q->t);
        for (int i = 0; i < kNumSeg; ++i) {
            for (int k = 0; k < 2; ++k) for (int c = 0; c < 3; ++c) o.num(q->R[i](c, k));   // two axes; the third is their cross product
            o.num(q->o[i].x); o.num(q->o[i].y); o.num(q->o[i].z);
        }
        o.num(q->com.x); o.num(q->com.y); o.num(q->com.z); o.num(q->vcom.x); o.num(q->vcom.y); o.num(q->vcom.z);
        o.num(q->sMat); o.num(q->fist); o.num(q->twist); o.num(q->airSom);
        o.put(uint16_t(q->cp.size()));
        for (size_t j = 0; j < q->cp.size(); ++j) { o.num(q->cp[j].x); o.num(q->cp[j].y); o.num(q->cp[j].z); o.num(j < q->cpForce.size() ? q->cpForce[j] : 0); }
    }
    o.put(uint8_t(r.venue));   // these last, so that older versions still read the file
    o.num(r.out.step); o.put(uint8_t(r.out.hands)); o.put(uint8_t(r.airTrack));
    for (const auto& e : r.out.elements) o.num(e.style);
    return replaceFile(replayPath(id), o.b);
}

bool readReplay(uint32_t id, Recording& r) {
    std::ifstream f(replayPath(id), std::ios::binary);
    const std::string b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (b.size() < sizeof kMagic || std::memcmp(b.data(), kMagic, sizeof kMagic)) return false;
    In in{b, sizeof kMagic};
    if (in.get<uint32_t>() != kNumSeg) return false;   // another body model
    Recording q;
    q.trackEnd = in.num(); q.extraRun = in.num(); q.seed = in.get<uint32_t>();
    q.out.finished = true;
    q.out.crashed = in.get<uint8_t>(); q.out.stuck = in.get<uint8_t>(); q.out.reason = in.str(); q.out.note = in.str();
    for (uint32_t n = in.get<uint32_t>(); n > 0 && in.ok; --n) {
        ElementResult e;
        e.name = in.str(); e.technique = in.str(); e.timing = in.str();
        for (double* v : {&e.somersault, &e.twist, &e.peakCom, &e.flight, &e.vz, &e.tTakeoff, &e.vx, &e.distance, &e.kickOut}) *v = in.num();
        e.kind = in.get<uint8_t>(); e.shape = Shape(in.get<uint8_t>()); e.came = in.get<int8_t>();
        q.out.elements.push_back(e);
    }
    for (uint32_t n = in.get<uint32_t>(); n > 0 && in.ok; --n) {
        Sample s;
        s.t = in.num();
        for (int i = 0; i < kNumSeg; ++i) {
            for (int k = 0; k < 2; ++k) for (int c = 0; c < 3; ++c) s.R[i](c, k) = in.num();
            const Vec3 a{s.R[i](0, 0), s.R[i](1, 0), s.R[i](2, 0)}, c{s.R[i](0, 1), s.R[i](1, 1), s.R[i](2, 1)}, z = cross(a, c);
            s.R[i](0, 2) = z.x; s.R[i](1, 2) = z.y; s.R[i](2, 2) = z.z;
            s.o[i] = {in.num(), 0, 0}; s.o[i].y = in.num(); s.o[i].z = in.num();
        }
        for (double* v : {&s.com.x, &s.com.y, &s.com.z, &s.vcom.x, &s.vcom.y, &s.vcom.z}) *v = in.num();
        s.sMat = float(in.num()); s.fist = float(in.num()); s.twist = float(in.num()); s.airSom = float(in.num());
        const int cps = in.get<uint16_t>();
        for (int j = 0; j < cps && in.ok; ++j) {
            Vec3 p; p.x = in.num(); p.y = in.num(); p.z = in.num();
            s.cp.push_back(p);
            s.cpForce.push_back(float(in.num()));
        }
        q.tl.s.push_back(std::move(s));
    }
    if (!in.ok || q.tl.s.size() < 2) return false;
    if (const int v = in.get<uint8_t>(); in.ok && v < kVenues) q.venue = v;   // (older files end before this, or after it)
    if (const double step = in.num(); in.ok) q.out.step = step;
    q.out.hands = in.get<uint8_t>() && in.ok;
    q.airTrack = in.get<uint8_t>() && in.ok;
    for (auto& e : q.out.elements) if (const double v = in.num(); in.ok) e.style = v;
    for (size_t i = 0, k = 0; i < q.tl.s.size() && !q.out.elements.empty(); ++i) {
        while (k + 1 < q.out.elements.size() && q.tl.s[i].t >= q.out.elements[k + 1].tTakeoff) ++k;
        q.tl.s[i].form = float(q.out.elements[k].style);
    }
    r = std::move(q);
    return true;
}

int addBest(Data& d, Best b, const Recording& r) {
    size_t at = 0;
    while (at < d.best.size() && d.best[at].total >= b.total) ++at;
    if (at >= size_t(kBest)) return -1;
    for (const auto& o : d.best) b.id = std::max(b.id, o.id + 1);
    if (!writeReplay(b.id, r)) return -1;
    d.best.insert(d.best.begin() + at, b);
    while (d.best.size() > size_t(kBest)) {
        std::error_code ec;
        fs::remove(replayPath(d.best.back().id), ec);
        d.best.pop_back();
    }
    return int(at);
}

}  // namespace save
