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

fs::path replayPath(const std::string& dir, uint32_t id) { return fs::path(dir) / ("pass_" + std::to_string(id) + ".replay"); }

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

namespace {
std::string base() {
    if (const char* d = std::getenv("TUMBLE_SAVE_DIR")) return d;
#ifdef _WIN32
    const char* roaming = std::getenv("APPDATA");
    const std::string in = roaming ? roaming : ".", name = "/Open Power Tumbler", before = "/Power Tumbling";
#else
    const char* home = std::getenv("HOME");
    const std::string h = home ? home : ".";
#ifdef __APPLE__
    const std::string in = h + "/Library/Application Support", name = "/Open Power Tumbler", before = "/Power Tumbling";
#else
    const char* x = std::getenv("XDG_DATA_HOME");
    const std::string in = x ? std::string(x) : h + "/.local/share", name = "/open-power-tumbler", before = "/power-tumbling";
#endif
#endif
    static const std::string dir = adopt(in + name, in + before);
    return dir;
}
}  // namespace

std::string adopt(const std::string& now, const std::string& before) {
    std::error_code ec;
    if (fs::exists(fs::path(now), ec) || !fs::exists(fs::path(before) / "progress.txt", ec)) return now;
    const fs::path half = now + ".new";   // renamed once it is whole
    fs::remove_all(half, ec);
    fs::create_directories(half, ec);
    for (fs::directory_iterator it(fs::path(before), ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename();
        if (name == "log.txt" || name == "update" || name == "update_pending.txt") continue;
        fs::copy(it->path(), half / name, fs::copy_options::recursive, ec);
        if (ec) break;
    }
    if (!ec) fs::rename(half, fs::path(now), ec);
    if (!ec) return now;
    std::error_code e2;
    fs::remove_all(half, e2);
    return before;                        // no room for a copy: go on where the progress is
}

std::string directory(int career) { return career > 0 ? base() + "/careers/" + std::to_string(career) : base(); }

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

namespace {
// One line of a file (its first word k is read already). False: not a line of a Book.
bool readBook(Book& b, const std::string& k, std::istream& is) {
    auto record = [&](Record& r) { is >> r.value >> std::ws; std::getline(is, r.skill); };
    if (k == "lessons") is >> b.lessonsDone;
    else if (k == "passes") is >> b.passes;
    else if (k == "stuck") is >> b.stuck;
    else if (k == "highest") record(b.highest);
    else if (k == "hardest") record(b.hardest);
    else if (k == "fastest") record(b.fastest);
    else if (k == "best_level") {   // on a line of its own: older versions still read the list
        uint32_t id = 0;
        int lv = -1;
        is >> id >> lv;
        for (auto& p : b.best) if (p.id == id && lv >= 0 && lv <= 2) p.level = lv;
    } else if (k == "best") {
        Best p;
        is >> p.total >> p.D >> p.E >> p.when >> p.id >> std::ws;
        if (is && std::isfinite(p.total)) { std::getline(is, p.skills); b.best.push_back(p); }
    } else return false;
    return true;
}

void readCareer(Career& c, const std::string& k, std::istream& is) {
    if (readBook(c, k, is)) return;
    if (k == "name") { std::string s; is >> std::ws; std::getline(is, s); c.name = cleanName(s); }
    else if (k == "places") { for (int i = career::kAirEvents; i < career::kEvents; ++i) is >> c.place[i]; }   // (as before there were the air track ones)
    else if (k == "air_places") { for (int i = 0; i < career::kAirEvents; ++i) is >> c.place[i]; }
    else if (k == "xp") is >> c.state.xp >> c.state.earned;
    else if (k == "air_track") is >> c.state.airTrack >> c.state.trackOpen;
    else if (k == "landed") { std::string s; is >> std::ws; std::getline(is, s); if (!s.empty()) c.state.landed.insert(s); }
    else if (k == "quality") {
        std::string q;
        int v = 0;
        is >> q >> v;
        for (int i = 0; i < career::kQualities; ++i) if (q == career::qualities()[i].key) c.state.steps[i] = std::clamp(v, 0, career::kSteps);
    }
}

void tidy(Book& b) {
    std::stable_sort(b.best.begin(), b.best.end(), [](const Best& x, const Best& y) { return x.total > y.total; });
    if (b.best.size() > kBest) b.best.resize(kBest);
}
void tidy(Career& c) {
    tidy(static_cast<Book&>(c));
    c.state.xp = std::max(0, c.state.xp);
    c.state.earned = std::max(c.state.earned, c.state.xp);
}

void writeBook(std::ostream& o, const Book& b) {
    o << "lessons " << b.lessonsDone << "\npasses " << b.passes << "\nstuck " << b.stuck << '\n';
    auto record = [&](const char* k, const Record& r) { if (r.value > 0) o << k << ' ' << r.value << ' ' << r.skill << '\n'; };
    record("highest", b.highest); record("hardest", b.hardest); record("fastest", b.fastest);
    for (const auto& p : b.best) o << "best " << p.total << ' ' << p.D << ' ' << p.E << ' ' << p.when << ' ' << p.id << ' ' << p.skills << '\n';
    for (const auto& p : b.best) if (p.level >= 0) o << "best_level " << p.id << ' ' << p.level << '\n';
}

int freeId(const Data& d) {
    int id = 1;
    for (const auto& c : d.careers) id = std::max(id, c.id + 1);
    std::error_code ec;
    while (fs::exists(directory(id), ec)) ++id;   // (a folder that could not be read is left alone)
    return id;
}

// One career and the free play of the same tumbler used to be in one file.
// All of it goes to the first career; the old file is kept beside the new one.
void moveOldProgress(Data& d, Career old) {
    const fs::path from = directory();
    std::error_code ec;
    fs::copy_file(from / "progress.txt", from / "progress_before_careers.txt", fs::copy_options::overwrite_existing, ec);
    old.id = freeId(d);
    old.name = "My career";
    d.current = old.id;
    d.free.lessonsDone = old.lessonsDone;
    d.careers.push_back(old);
    if (!store(old)) return;                      // (tried again next time: the old file is still there)
    std::vector<fs::path> moved;
    auto copy = [&](const std::string& name) {
        std::error_code e;
        return fs::copy_file(from / name, fs::path(directory(old.id)) / name, fs::copy_options::overwrite_existing, e) && !e;
    };
    copy("tumbler.txt");                          // free play keeps the same looks to begin with
    for (const auto& b : old.best) if (copy(replayPath("", b.id).string())) moved.push_back(replayPath(directory(), b.id));
    if (store(d)) for (const auto& p : moved) fs::remove(p, ec);
}
}  // namespace

std::string cleanName(const std::string& s) {
    std::string o;
    int n = 0;
    for (size_t i = 0; i < s.size() && n < kNameLength;) {
        const unsigned char c = s[i];
        // plain letters, and the two bytes of Latin-1 (hud.cpp has no others)
        const size_t len = c < 0x80 ? 1 : (c == 0xC2 || c == 0xC3) && i + 1 < s.size() && (s[i + 1] & 0xC0) == 0x80 ? 2 : 0;
        const bool good = len == 1 ? c >= 32 && c != 127 && !(c == ' ' && o.empty()) : len == 2 && !(c == 0xC2 && (unsigned char)s[i + 1] < 0xA1);
        if (good) { o += s.substr(i, len); ++n; }
        i += std::max<size_t>(len, 1);
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}

Data load() {
    Data d;
    Career old;                                   // what the file has of a pass: free play's, or all there was before the careers
    bool several = false, any = false;
    std::ifstream f(fs::path(directory()) / "progress.txt");
    for (std::string line; std::getline(f, line);) {
        std::istringstream is(line);
        std::string k;
        is >> k;
        any = true;
        if (k == "muted") is >> d.muted;
        else if (k == "elite") is >> d.elite;
        else if (k == "level") is >> d.level;
        else if (k == "key_help") is >> d.keyHelp;
        else if (k == "lesson_slow") is >> d.lessonSlow;
        else if (k == "updates") is >> d.updates;
        else if (k == "camera") is >> d.camera >> d.zoom;
        else if (k == "keys") { std::string s; is >> std::ws; std::getline(is, s); if (!s.empty()) d.keys.push_back(s); }
        else if (k == "career") { several = true; is >> d.current; }
        else if (k == "free_air") is >> d.freeAir;
        else readCareer(old, k, is);
    }
    f.close();
    if (d.level < 0 || d.level > 2) d.level = d.elite ? 2 : 1;
    tidy(old);

    std::error_code ec;
    for (fs::directory_iterator it(fs::path(directory()) / "careers", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = it->path().filename().string();
        if (n.empty() || n.size() > 6 || n.find_first_not_of("0123456789") != std::string::npos) continue;
        std::ifstream cf(it->path() / "progress.txt");
        if (!cf) continue;
        Career c;
        c.id = std::stoi(n);
        if (c.id < 1 || std::to_string(c.id) != n) continue;
        for (std::string line; std::getline(cf, line);) {
            std::istringstream is(line);
            std::string k;
            is >> k;
            readCareer(c, k, is);
        }
        tidy(c);
        if (c.name.empty()) c.name = "Career " + n;
        d.careers.push_back(std::move(c));
    }
    std::sort(d.careers.begin(), d.careers.end(), [](const Career& a, const Career& b) { return a.id < b.id; });

    const bool begun = old.passes > 0 || old.state.earned > 0 || career::stepsDone(old.state) > 0 || !old.best.empty() || old.place != career::Places{};
    if (any && !several && begun) moveOldProgress(d, old);
    else d.free = old;
    if (std::none_of(d.careers.begin(), d.careers.end(), [&](const Career& c) { return c.id == d.current; })) d.current = d.careers.empty() ? 0 : d.careers.back().id;
    return d;
}

bool store(const Data& d) {
    std::ostringstream o;
    o.precision(10);
    o << "muted " << d.muted << "\nelite " << d.elite << "\nlevel " << d.level << "\nkey_help " << d.keyHelp << "\nlesson_slow " << d.lessonSlow << "\nupdates " << d.updates
      << "\ncamera " << d.camera << ' ' << d.zoom << "\ncareer " << d.current << "\nfree_air " << d.freeAir << '\n';
    writeBook(o, d.free);
    for (const auto& s : d.keys) o << "keys " << s << '\n';
    return replaceFile(fs::path(directory()) / "progress.txt", o.str());
}

bool store(const Career& c) {
    std::ostringstream o;
    o.precision(10);
    o << "name " << c.name << '\n';
    writeBook(o, c);
    o << "places";
    for (int i = career::kAirEvents; i < career::kEvents; ++i) o << ' ' << c.place[i];
    o << "\nair_places";
    for (int i = 0; i < career::kAirEvents; ++i) o << ' ' << c.place[i];
    o << "\nxp " << c.state.xp << ' ' << c.state.earned << "\nair_track " << c.state.airTrack << ' ' << c.state.trackOpen << '\n';
    for (int i = 0; i < career::kQualities; ++i) o << "quality " << career::qualities()[i].key << ' ' << c.state.steps[i] << '\n';
    for (const auto& s : c.state.landed) o << "landed " << s << '\n';
    return replaceFile(fs::path(directory(c.id)) / "progress.txt", o.str());
}

Career& newCareer(Data& d, const std::string& name) {
    Career c;
    c.id = freeId(d);
    c.name = cleanName(name);
    if (c.name.empty()) c.name = "Career " + std::to_string(c.id);
    d.current = c.id;
    d.careers.push_back(std::move(c));
    store(d.careers.back());
    store(d);
    return d.careers.back();
}

void forget(Data& d, int id) {
    if (id < 1) return;
    std::error_code ec;
    fs::remove_all(directory(id), ec);
    d.careers.erase(std::remove_if(d.careers.begin(), d.careers.end(), [&](const Career& c) { return c.id == id; }), d.careers.end());
    if (d.current == id) d.current = d.careers.empty() ? 0 : d.careers.back().id;
    store(d);
}

bool writeReplay(const std::string& dir, uint32_t id, const Recording& r) {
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
    return replaceFile(replayPath(dir, id), o.b);
}

bool readReplay(const std::string& dir, uint32_t id, Recording& r) {
    std::ifstream f(replayPath(dir, id), std::ios::binary);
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

int addBest(Book& d, const std::string& dir, Best b, const Recording& r) {
    size_t at = 0;
    while (at < d.best.size() && d.best[at].total >= b.total) ++at;
    if (at >= size_t(kBest)) return -1;
    for (const auto& o : d.best) b.id = std::max(b.id, o.id + 1);
    if (!writeReplay(dir, b.id, r)) return -1;
    d.best.insert(d.best.begin() + at, b);
    while (d.best.size() > size_t(kBest)) {
        std::error_code ec;
        fs::remove(replayPath(dir, d.best.back().id), ec);
        d.best.pop_back();
    }
    return int(at);
}

}  // namespace save
