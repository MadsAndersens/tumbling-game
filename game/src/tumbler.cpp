#include "tumbler.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

bool Look::operator==(const Look& o) const {
    return body == o.body && head == o.head && hair == o.hair && skin == o.skin && top == o.top && legs == o.legs && socks == o.socks &&
           wrists == o.wrists && pattern == o.pattern && main == o.main && second == o.second && third == o.third;
}
bool Style::operator==(const Style& o) const {
    return whipHeight == o.whipHeight && whipArch == o.whipArch && layoutArch == o.layoutArch && pike == o.pike && tuck == o.tuck && knees == o.knees && arms == o.arms;
}

namespace tumbler {

const std::vector<Colour>& kitColours() {
    static const std::vector<Colour> c = {
        {"Navy", 0.07f, 0.11f, 0.27f},   {"White", 0.93f, 0.93f, 0.92f},  {"Black", 0.045f, 0.045f, 0.055f}, {"Red", 0.76f, 0.06f, 0.10f},
        {"Royal blue", 0.07f, 0.27f, 0.74f}, {"Sky blue", 0.36f, 0.70f, 0.91f}, {"Teal", 0.02f, 0.49f, 0.50f}, {"Green", 0.06f, 0.45f, 0.22f},
        {"Yellow", 0.97f, 0.79f, 0.10f}, {"Orange", 0.95f, 0.42f, 0.07f}, {"Pink", 0.93f, 0.36f, 0.58f},  {"Purple", 0.35f, 0.13f, 0.56f},
        {"Burgundy", 0.38f, 0.04f, 0.13f}, {"Grey", 0.44f, 0.46f, 0.49f}};
    return c;
}
const std::vector<Colour>& skinTones() {
    static const std::vector<Colour> c = {
        {"As it is", 0, 0, 0},           {"Porcelain", 0.90f, 0.74f, 0.66f}, {"Fair", 0.84f, 0.66f, 0.56f}, {"Tanned", 0.74f, 0.55f, 0.43f},
        {"Olive", 0.66f, 0.49f, 0.36f},  {"Light brown", 0.55f, 0.38f, 0.27f}, {"Brown", 0.42f, 0.28f, 0.20f}, {"Dark brown", 0.29f, 0.19f, 0.14f}};
    return c;
}
const std::vector<Colour>& hairColours() {
    static const std::vector<Colour> c = {
        {"As it is", 0, 0, 0},           {"Black", 0.075f, 0.065f, 0.065f}, {"Dark brown", 0.17f, 0.115f, 0.085f}, {"Brown", 0.31f, 0.20f, 0.13f},
        {"Auburn", 0.42f, 0.17f, 0.09f}, {"Ginger", 0.66f, 0.30f, 0.12f},  {"Dark blond", 0.55f, 0.42f, 0.27f}, {"Blond", 0.80f, 0.66f, 0.42f},
        {"Platinum", 0.89f, 0.85f, 0.76f}, {"Pink", 0.85f, 0.32f, 0.55f},   {"Blue", 0.14f, 0.32f, 0.70f}};
    return c;
}
const std::vector<Head>& heads(int body) {
    static const std::vector<Head> man = {{"Short", ""}, {"Side parting", "man_messy"}, {"Neat", "man_clean"}, {"Wavy", "man_ginger"},
                                          {"Mohawk", "man_mohawk"}, {"Afro and beard", "man_afro"}, {"Dreadlocks", "man_dreads"}};
    static const std::vector<Head> woman = {{"Bun", ""}, {"Ponytail", "woman_ponytail"}, {"High bun", "woman_dark"}, {"Fringe and ponytail", "woman_fringe"},
                                            {"Short", "woman_short"}, {"Curls, tied back", "woman_curls"}, {"Sporty ponytail", "woman_sport"}};
    return body ? woman : man;
}
const std::vector<const char*>& tops(int body) {
    static const std::vector<const char*> man = {"Team singlet", "Tank top", "Short sleeves", "Long sleeves"};
    static const std::vector<const char*> woman = {"Leotard", "Leotard, long sleeves", "Tank top", "Short sleeves", "Long sleeves"};
    return body ? woman : man;
}
const std::vector<const char*>& legs(int body) {
    static const std::vector<const char*> man = {"Team shorts", "Shorts", "Long shorts", "Tights"};
    static const std::vector<const char*> woman = {"Shorts", "Long shorts", "Tights", "None, only a leotard"};
    return body ? woman : man;
}
const std::vector<const char*>& patterns() {
    static const std::vector<const char*> p = {"Plain", "Side panels", "Chevron", "Sash", "Fade", "Hoops", "Rays", "Two halves", "Crystals"};
    return p;
}
const std::vector<const char*>& socks() {
    static const std::vector<const char*> p = {"Barefoot", "Ankle socks", "High socks"};
    return p;
}
const std::vector<const char*>& wrists() {
    static const std::vector<const char*> p = {"Bare", "Wristbands"};
    return p;
}
const std::vector<Preset>& presets() {
    auto s = [](float wh, float wa, float la, float pi, float tu, float kn, float ar) {
        Style q;
        q.whipHeight = wh; q.whipArch = wa; q.layoutArch = la; q.pike = pi; q.tuck = tu; q.knees = kn; q.arms = ar;
        return q;
    };
    static const std::vector<Preset> p = {
        {"Classic", "The tumbler as he comes.", s(0, 0, 0, 0, 0, 0, 0)},
        {"Low and fast", "Whips close to the floor, small and tight shapes.", s(-1, -0.5f, -0.3f, 0.6f, 0.7f, 0.5f, 0.6f)},
        {"Big and floaty", "High whips and open, arched shapes.", s(0.9f, 0.5f, 0.7f, -0.6f, -0.6f, 0, -0.5f)},
        {"Arched", "A clear arch in every whip and layout.", s(0, 1, 1, 0, 0, 0, -0.2f)},
        {"Hollow and tight", "Straight as a board, closed pikes and tucks.", s(-0.3f, -1, -1, 1, 1, 1, 1)},
        {"Cowboy", "Knees apart in the tuck to spin faster.", s(0.2f, 0.2f, 0.2f, 0.4f, 0.9f, -1, 0)}};
    return p;
}

std::string words(const char* low, const char* high, float v) {
    const float a = std::fabs(v);
    if (a < 0.05f) return "Normal";
    const std::string w = v < 0 ? low : high;
    return a < 0.4f ? "A little " + w : a < 0.8f ? std::string(1, char(std::toupper(w[0]))) + w.substr(1) : "Very " + w;
}

Look standard(int body) {
    Look l;
    l.body = body;
    if (body) { l.pattern = 8; l.main = 12; l.second = 1; l.third = 2; }
    return l;
}

void repair(Look& l) {
    auto fit = [](int& v, size_t n) { if (v < 0 || v >= int(n)) v = 0; };
    fit(l.body, 2);
    fit(l.head, heads(l.body).size());
    fit(l.hair, hairColours().size());
    fit(l.skin, skinTones().size());
    fit(l.top, tops(l.body).size());
    fit(l.legs, legs(l.body).size());
    fit(l.socks, socks().size());
    fit(l.wrists, wrists().size());
    fit(l.pattern, patterns().size());
    for (int* c : {&l.main, &l.second, &l.third}) fit(*c, kitColours().size());
}

namespace {
struct Entry { const char* key; int Look::*i; float Style::*f; };
const Entry kEntries[] = {
    {"body", &Look::body, nullptr},       {"head", &Look::head, nullptr},   {"hair", &Look::hair, nullptr},     {"skin", &Look::skin, nullptr},
    {"top", &Look::top, nullptr},         {"legs", &Look::legs, nullptr},   {"socks", &Look::socks, nullptr},   {"wrists", &Look::wrists, nullptr},
    {"pattern", &Look::pattern, nullptr}, {"main", &Look::main, nullptr},   {"second", &Look::second, nullptr}, {"third", &Look::third, nullptr},
    {"whip_height", nullptr, &Style::whipHeight}, {"whip_arch", nullptr, &Style::whipArch}, {"layout_arch", nullptr, &Style::layoutArch},
    {"pike", nullptr, &Style::pike},      {"tuck", nullptr, &Style::tuck},  {"knees", nullptr, &Style::knees},  {"arms", nullptr, &Style::arms}};
std::filesystem::path file(const std::string& dir) { return std::filesystem::path(dir) / "tumbler.txt"; }
}  // namespace

Tumbler load(const std::string& dir) {
    Tumbler t;
    auto read = [&](std::istream& in) {
        for (std::string line; std::getline(in, line);) {
            std::istringstream is(line);
            std::string key;
            double v = 0;
            if (!(is >> key >> v) || !std::isfinite(v)) continue;
            for (const Entry& e : kEntries) {
                if (key != e.key) continue;
                if (e.i == &Look::body) t.look = standard(v == 1);   // (comes first)
                else if (e.i) t.look.*e.i = int(std::clamp(v, -1.0, 1000.0));
                else t.style.*e.f = float(std::clamp(v, -1.0, 1.0));
            }
        }
    };
    std::ifstream in(file(dir));
    read(in);
    if (const char* e = std::getenv("TUMBLE_TUMBLER")) {   // tests: "body 1,top 2,layout_arch 0.5"
        std::string s = e;
        std::replace(s.begin(), s.end(), ',', '\n');
        std::istringstream is(s);
        read(is);
    }
    repair(t.look);
    return t;
}

bool store(const Tumbler& t, const std::string& dir) {
    std::error_code ec;
    const auto to = file(dir), tmp = std::filesystem::path(to.string() + ".new");
    std::filesystem::create_directories(to.parent_path(), ec);
    {
        std::ofstream o(tmp);
        for (const Entry& e : kEntries) {
            o << e.key << ' ';
            if (e.i) o << t.look.*e.i; else o << t.style.*e.f;
            o << '\n';
        }
        if (!o) return false;
    }
    std::filesystem::rename(tmp, to, ec);
    return !ec;
}

}  // namespace tumbler
