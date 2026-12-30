#include "board.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <sstream>
#include <thread>
#include "score.hpp"
#include "update.hpp"

namespace fs = std::filesystem;

namespace board {
namespace {
// 40 each (kWords in ../../scoreboard/worker.js), fine in any combination. Only add
// at the end, never change the order: the service stores the numbers.
constexpr int kWords = 40;
const char* const kFirst[kWords] = {"Bouncy", "Brave", "Bright", "Calm", "Cheerful", "Clever", "Cosmic", "Curious", "Daring", "Dizzy",
                                    "Electric", "Flying", "Friendly", "Gentle", "Golden", "Happy", "Jolly", "Jumping", "Kind", "Lively",
                                    "Lucky", "Mighty", "Nimble", "Proud", "Quick", "Quiet", "Rapid", "Shiny", "Silver", "Sleepy",
                                    "Smiling", "Snappy", "Speedy", "Spinning", "Springy", "Starry", "Sunny", "Swift", "Turbo", "Zippy"};
const char* const kSecond[kWords] = {"Badger", "Bear", "Cat", "Cheetah", "Comet", "Crane", "Dolphin", "Dragon", "Eagle", "Falcon",
                                     "Fox", "Frog", "Gazelle", "Gecko", "Giraffe", "Hare", "Hawk", "Hedgehog", "Kangaroo", "Koala",
                                     "Lemur", "Leopard", "Lion", "Lynx", "Meteor", "Otter", "Owl", "Panda", "Panther", "Penguin",
                                     "Puffin", "Rabbit", "Robin", "Rocket", "Seal", "Sparrow", "Squirrel", "Swan", "Tiger", "Turtle"};

std::string address() {   // TUMBLE_SCOREBOARD: a stand-in for the service, for tests
    const char* s = std::getenv("TUMBLE_SCOREBOARD");
    return s ? s : TUMBLE_SCOREBOARD_URL;
}
fs::path file() { return fs::path(save::directory()) / "scoreboard.txt"; }
bool good(const Name& n) { return n.word1 >= 0 && n.word1 < kWords && n.word2 >= 0 && n.word2 < kWords && n.number >= 1 && n.number <= 99; }
long long seconds() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// "ok" and what follows it; otherwise false, and what to tell the player.
bool request(const std::string& path, const std::string& body, std::string& answer) {
    if (!update::ask(address() + path, body, answer)) { answer = "The scoreboard can't be reached right now."; return false; }
    const size_t end = answer.find('\n');
    if (end != std::string::npos && answer.substr(0, end) == "ok") { answer.erase(0, end + 1); return true; }
    answer = answer.rfind("no ", 0) == 0 && answer.size() < 200 ? answer.substr(3, end == std::string::npos ? end : end - 3) : "The scoreboard gave no answer that makes sense.";
    return false;
}
}  // namespace

std::string text(const Name& n) { return good(n) ? std::string(kFirst[n.word1]) + " " + kSecond[n.word2] + " " + std::to_string(n.number) : "Somebody"; }

Name anyName() {
    std::random_device r;
    return {int(r() % kWords), int(r() % kWords), 1 + int(r() % 99)};
}

std::vector<Row> readRows(const std::string& answer) {
    std::vector<Row> v;
    std::istringstream in(answer);
    for (std::string line; std::getline(in, line) && v.size() < 200;) {
        std::istringstream is(line);
        Row r;
        long long total = 0, d = 0, e = 0;
        if (!(is >> r.id >> total >> d >> e >> r.name.word1 >> r.name.word2 >> r.name.number >> r.version >> r.sent >> std::ws)) continue;
        std::getline(is, r.skills);
        if (!good(r.name) || r.version.size() > 12 || r.skills.size() > 200) continue;
        r.total = double(total) / 100; r.D = double(d) / 100; r.E = double(e) / 100;
        v.push_back(r);
    }
    return v;
}

struct Board::Shared {
    struct Own { long long id = 0; int state = 0, level = 0, place = 0; double total = 0; std::string why; };   // state 0 waits, 1 on the board, 2 refused
    mutable std::mutex m;            // for all below
    std::vector<Row> rows[3];
    bool loaded[3] = {};
    long long asked[3] = {-1000, -1000, -1000};   // s
    std::vector<Own> own;
    std::string said;
    Recording rec;
    bool ready = false;
    std::atomic<int> changes{0}, busy{0};
    void say(const std::string& s) { { std::lock_guard<std::mutex> l(m); said = s; } ++changes; }
};

namespace {
void behind(const std::shared_ptr<Board::Shared>& s, std::function<void(Board::Shared&)> f) {
    ++s->busy;
    std::thread([s, f] { f(*s); --s->busy; }).detach();
}
}  // namespace

Board::Board() : s_(std::make_shared<Shared>()) {
    std::ifstream f(file());
    for (std::string k; f >> k;) {
        if (k == "player") f >> player_;
        else if (k == "name") f >> name_.word1 >> name_.word2 >> name_.number;
    }
    if (player_.size() != 32) player_.clear();
    if (player_.empty() || !good(name_)) name_ = anyName();
}
Board::~Board() { for (int i = 0; i < 50 && s_->busy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10)); }

bool Board::there() { return !address().empty(); }

void Board::look(int level) {
    level = std::clamp(level, 0, 2);
    {
        std::lock_guard<std::mutex> l(s_->m);
        if (seconds() - s_->asked[level] < 30) return;   // (leafing through the levels)
        s_->asked[level] = seconds();
        s_->said.clear();
    }
    behind(s_, [level, player = player_](Shared& s) {
        std::string a, b;
        const bool ok = request("/best?level=" + std::to_string(level), "", a), mine = ok && !player.empty() && request("/mine", player, b);
        {
            std::lock_guard<std::mutex> l(s.m);
            if (mine) {
                s.own.clear();
                std::istringstream in(b);
                for (std::string line; std::getline(in, line);) {
                    std::istringstream is(line);
                    Shared::Own o;
                    long long total = 0;
                    if (!(is >> o.id >> o.state >> o.level >> total >> o.place)) continue;
                    is >> std::ws;
                    std::getline(is, o.why);
                    o.total = double(total) / 100;
                    s.own.push_back(o);
                }
            }
            if (ok) { s.rows[level] = readRows(a); s.loaded[level] = true; }
            else { s.said = a; s.asked[level] = -1000; }
            for (auto& r : s.rows[level]) r.you = std::any_of(s.own.begin(), s.own.end(), [&](const auto& o) { return o.id == r.id; });
        }
        ++s.changes;
    });
}

std::vector<Row> Board::rows(int level) const { std::lock_guard<std::mutex> l(s_->m); return s_->rows[std::clamp(level, 0, 2)]; }
bool Board::loaded(int level) const { std::lock_guard<std::mutex> l(s_->m); return s_->loaded[std::clamp(level, 0, 2)]; }
std::string Board::said() const { std::lock_guard<std::mutex> l(s_->m); return s_->said; }
int Board::changes() const { return s_->changes; }

std::string Board::news(int level) const {
    std::lock_guard<std::mutex> l(s_->m);
    std::string on, last;
    for (const auto& o : s_->own) {   // newest first
        if (o.level != level) continue;
        if (o.state == 1) on = "You are number " + std::to_string(o.place) + " with " + score::fixed(o.total, 1) + ".";
        else if (last.empty() && on.empty()) last = o.state == 0 ? "Your last pass has not been judged yet." : "Your last pass: " + o.why;
    }
    return on.empty() ? last : last.empty() ? on : on + " " + last;
}

void Board::send(const std::string& keys) {
    if (player_.empty()) {
        std::random_device r;
        for (int i = 0; i < 32; ++i) player_ += "0123456789abcdef"[r() % 16];
    }
    std::error_code ec;
    fs::create_directories(file().parent_path(), ec);
    std::ofstream(file()) << "player " << player_ << "\nname " << name_.word1 << ' ' << name_.word2 << ' ' << name_.number << '\n';
    std::ostringstream o;
    o << "scoreboard 1\nversion " << update::ownVersion() << "\nplayer " << player_ << "\nname " << name_.word1 << ' ' << name_.word2 << ' ' << name_.number << '\n' << keys;
    s_->say("Sending ...");
    behind(s_, [body = o.str()](Shared& s) {
        std::string a;
        const bool ok = request("/send", body, a);
        if (ok) { std::lock_guard<std::mutex> l(s.m); for (auto& t : s.asked) t = -1000; }
        s.say(ok ? "Sent. It is on the scoreboard once it has been judged there, usually within an hour." : a);
    });
}

void Board::forget() {
    if (player_.empty()) return;
    s_->say("Deleting ...");
    behind(s_, [body = player_](Shared& s) {
        std::string a;
        const bool ok = request("/forget", body, a);
        if (ok) {
            std::lock_guard<std::mutex> l(s.m);
            s.own.clear();
            for (auto& list : s.rows) list.erase(std::remove_if(list.begin(), list.end(), [](const Row& r) { return r.you; }), list.end());
        }
        s.say(ok ? "Your passes are deleted from the scoreboard." : a);
    });
}

void Board::play(const Row& row) {
    if (s_->busy) return;
    s_->say("Getting the pass ...");
    behind(s_, [row](Shared& s) {
        std::string a;
        KeyLog k;
        if (!request("/keys?id=" + std::to_string(row.id), "", a)) { s.say(a); return; }
        if (!readKeyLog(a, k)) { s.say("This pass can't be shown."); return; }
        const score::Replayed p = score::replay(k);
        // the movement changes from version to version: only show what was really done
        if (!p.done || std::fabs(p.card.total - row.total) > 0.06) { 
            s.say(row.version == update::ownVersion() ? "This pass can't be shown on this computer." : "This pass was done in version " + row.version + " and can't be shown in version " + update::ownVersion() + ".");
            return;
        }
        Recording r;
        r.tl = p.tl; r.out = p.out; r.trackEnd = p.trackEnd; r.extraRun = p.extraRun;
        r.seed = score::kFreePlayJudges;
        r.venue = kGym;
        { std::lock_guard<std::mutex> l(s.m); s.rec = std::move(r); s.ready = true; s.said.clear(); }
        ++s.changes;
    });
}

bool Board::played(Recording& r) {
    std::lock_guard<std::mutex> l(s_->m);
    if (!s_->ready) return false;
    s_->ready = false;
    r = std::move(s_->rec);
    return true;
}

}  // namespace board
