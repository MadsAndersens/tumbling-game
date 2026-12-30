#include "update.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <thread>
#include "monocypher/monocypher.h"
#include "platform.hpp"
#include "save.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#else
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#define environ (*_NSGetEnviron())
#else
#include <sys/syscall.h>
extern char** environ;
#endif
#endif

namespace fs = std::filesystem;

namespace update {
namespace {
// The key of the maintainer: only releases signed with its other half are installed. Empty = no updates.
#ifdef TUMBLE_UPDATE_KEY
constexpr char kKey[] = TUMBLE_UPDATE_KEY;
#else
constexpr char kKey[] =
#include "update_key.inc"
    ;
#endif
constexpr long long kMaxList = 64 * 1024, kMaxFile = 2'000'000'000;
constexpr char kStage[] = ".Power Tumbling update";   // beside the game while it is being replaced
using Clock = std::chrono::steady_clock;

fs::path path(const std::string& s) { return fs::u8path(s); }
fs::path downloads() { return path(save::directory()) / "update"; }
fs::path pendingFile() { return path(save::directory()) / "update_pending.txt"; }

bool fromHex(const std::string& s, uint8_t* out, size_t n) {
    if (s.size() != 2 * n) return false;
    for (size_t i = 0; i < 2 * n; ++i) {
        const char c = s[i];
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return false;
        out[i / 2] = uint8_t(i % 2 ? out[i / 2] | v : v << 4);
    }
    return true;
}

bool parseVersion(const std::string& s, int (&v)[3]) {
    int end = 0;
    if (s.empty() || s.size() > 20 || s.find_first_not_of("0123456789.") != std::string::npos) return false;
    return std::sscanf(s.c_str(), "%5d.%5d.%5d%n", &v[0], &v[1], &v[2], &end) == 3 && size_t(end) == s.size();
}

std::string releases() {   // TUMBLE_UPDATE_URL: a stand-in for the download page, for tests. It needs the same signature.
    const char* s = std::getenv("TUMBLE_UPDATE_URL");
    return s ? s : TUMBLE_RELEASES_URL;
}

std::string slurp(const fs::path& p, size_t most) {
    std::ifstream f(p, std::ios::binary);
    std::string s(most, '\0');
    f.read(s.data(), std::streamsize(most));
    s.resize(size_t(std::max<std::streamsize>(0, f.gcount())));
    return s;
}

// How this copy was installed: written by the packaging next to the game's files.
std::string packageKind() {
    std::istringstream is(slurp(path(platform::gameFile("package.txt")), 100));
    std::string k;
    is >> k;
    return k;
}
const char* fileFor(const std::string& kind) {
    return kind == "windows-setup" ? "Power-Tumbling-Setup.exe" : kind == "macos-dmg" ? "Power-Tumbling.dmg"
         : kind == "linux-tar" ? "Power-Tumbling-linux.tar.gz" : kind == "linux-deb" ? "Power-Tumbling.deb" : "";
}
// What is replaced: the app on a Mac, the folder on Linux.
fs::path installed() {
#ifdef __APPLE__
    return path(platform::programDir()).parent_path().parent_path();
#else
    return path(platform::programDir());
#endif
}
fs::path stage() { return installed().parent_path() / kStage; }

#ifdef _WIN32
std::wstring wide(const std::string& s) { return path(s).wstring(); }

// body: a file to send there (POST).
bool fetch(const std::string& url, const fs::path& to, long long most, const std::atomic<bool>& stop, std::atomic<long long>& got, const fs::path& body = {}) {
    struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } };
    const std::wstring u = wide(url);
    wchar_t host[256], file[2048];
    URL_COMPONENTS c{};
    c.dwStructSize = sizeof c;
    c.lpszHostName = host; c.dwHostNameLength = 256;
    c.lpszUrlPath = file; c.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(u.c_str(), 0, 0, &c)) return false;
    const bool https = c.nScheme == INTERNET_SCHEME_HTTPS;
    Handle s{WinHttpOpen(L"Power Tumbling", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!s.h) return false;
    WinHttpSetTimeouts(s.h, 10000, 10000, 15000, 30000);
    Handle n{WinHttpConnect(s.h, host, c.nPort, 0)};
    if (!n.h) return false;
    Handle r{WinHttpOpenRequest(n.h, body.empty() ? L"GET" : L"POST", file, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, https ? WINHTTP_FLAG_SECURE : 0)};
    std::string send = body.empty() ? "" : slurp(body, size_t(kMaxList));
    if (!r.h || !WinHttpSendRequest(r.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, send.empty() ? nullptr : send.data(), DWORD(send.size()), DWORD(send.size()), 0) || !WinHttpReceiveResponse(r.h, nullptr)) return false;
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr) || status != 200) return false;
    std::ofstream f(to, std::ios::binary);
    std::vector<char> b(256 * 1024);
    got = 0;
    for (;;) {
        DWORD k = 0;
        if (stop || !WinHttpReadData(r.h, b.data(), DWORD(b.size()), &k)) return false;
        if (!k) break;
        if ((got += k) > most) return false;
        if (!f.write(b.data(), k)) return false;
    }
    f.close();
    return bool(f);
}

bool startSetup(const fs::path& exe) {
    std::wstring cmd = L"\"" + exe.wstring() + L"\" /S /UPDATE";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    // not in the game's own folder: that one is about to be renamed
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
#else
pid_t start(const std::vector<std::string>& args, const std::string& out, bool own) {
    std::vector<char*> a;
    for (const auto& s : args) a.push_back(const_cast<char*>(s.c_str()));
    a.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, out.empty() ? "/dev/null" : out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    if (own) posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID);   // lives on when the game quits
    pid_t pid = 0;
    const int e = posix_spawnp(&pid, a[0], &fa, &at, a.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    return e ? 0 : pid;
}

// Runs a program to its end; false if it fails, is missing, takes too long, or `still` says no.
bool run(const std::vector<std::string>& args, double seconds, const std::function<bool()>& still, const std::string& out = "") {
    const pid_t pid = start(args, out, false);
    if (!pid) return false;
    const auto t0 = Clock::now();
    for (;;) {
        int st = 0;
        const pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid) return WIFEXITED(st) && WEXITSTATUS(st) == 0;
        if (w < 0 && errno != EINTR) return false;
        if (!still() || std::chrono::duration<double>(Clock::now() - t0).count() > seconds) {
            kill(pid, SIGKILL);
            waitpid(pid, &st, 0);
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
}

bool have(const char* tool) { return run({"sh", "-c", std::string("command -v ") + tool}, 5, [] { return true; }); }

// curl comes with macOS; a Linux desktop has curl or wget.
bool fetch(const std::string& url, const fs::path& to, long long most, const std::atomic<bool>& stop, std::atomic<long long>& got, const fs::path& body = {}) {
    std::error_code ec;
    fs::remove(to, ec);
    auto still = [&] {
        std::error_code e;
        const auto n = fs::file_size(to, e);
        got = e ? 0 : (long long)n;
        return !stop && got <= most;
    };
    std::vector<std::string> args;
    if (have("curl")) {
        args = {"curl", "-q", "-fsSL", "--connect-timeout", "10", "--speed-limit", "500", "--speed-time", "30", "-o", to.string()};
        if (url.rfind("https:", 0) == 0) args.insert(args.end(), {"--proto", "=https", "--proto-redir", "=https"});
        if (!body.empty()) args.insert(args.end(), {"--data-binary", "@" + body.string(), "-H", "Content-Type: text/plain"});
        args.push_back(url);
    } else {
        args = {"wget", "--no-config", "-q", "--timeout=30", "--tries=2", "-O", to.string()};
        if (!body.empty()) args.insert(args.end(), {"--post-file=" + body.string(), "--header=Content-Type: text/plain"});
        args.push_back(url);
    }
    return run(args, 3600, still) && still();
}
#endif

bool always() { return true; }

// Can this copy be replaced from here? (An app opened straight from the disk image can't.)
bool replaceable(const std::string& kind) {
#ifdef _WIN32
    return kind == "windows-setup";
#else
    const fs::path at = installed();
    if (access(at.c_str(), W_OK) || access(at.parent_path().c_str(), W_OK)) return false;
#ifdef __APPLE__
    return kind == "macos-dmg" && at.extension() == ".app";
#else
    return kind == "linux-tar" && onlyOurs(at.string());
#endif
#endif
}
}  // namespace

std::string ownVersion() { return TUMBLE_VERSION; }

bool ask(const std::string& url, const std::string& body, std::string& answer) {
    static std::atomic<int> count{0};
    const std::string name = "ask_" + std::to_string(Clock::now().time_since_epoch().count()) + "_" + std::to_string(count++);
    const fs::path dir = path(save::directory()), out = dir / (name + ".out"), in = dir / (name + ".in");
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (!body.empty()) std::ofstream(out, std::ios::binary) << body;
    const std::atomic<bool> stop{false};
    std::atomic<long long> got{0};
    const bool ok = fetch(url, in, kMaxList, stop, got, body.empty() ? fs::path() : out);
    if (ok) answer = slurp(in, size_t(kMaxList));
    fs::remove(in, ec);
    fs::remove(out, ec);
    return ok;
}

bool newer(const std::string& a, const std::string& b) {
    int x[3], y[3];
    return parseVersion(a, x) && parseVersion(b, y) && std::lexicographical_compare(y, y + 3, x, x + 3);
}

bool readRelease(const std::string& text, const std::string& publicKey, Release& r) {
    const std::string mark = "\nsignature ";
    const size_t at = text.rfind(mark);
    uint8_t key[32], sig[64];
    if (at == std::string::npos || !fromHex(publicKey, key, 32)) return false;
    std::string hex = text.substr(at + mark.size());
    while (!hex.empty() && (hex.back() == '\n' || hex.back() == '\r')) hex.pop_back();
    if (!fromHex(hex, sig, 64)) return false;
    const std::string body = text.substr(0, at + 1);
    if (crypto_eddsa_check(sig, key, reinterpret_cast<const uint8_t*>(body.data()), body.size()) != 0) return false;
    // from here on it is what the maintainer wrote
    std::istringstream is(body);
    std::string line;
    Release n;
    if (!std::getline(is, line) || line != "power-tumbling update 1") return false;
    while (std::getline(is, line)) {
        std::istringstream ls(line);
        std::string k;
        ls >> k;
        if (k == "version") ls >> n.version;
        else if (k == "file") {
            File f;
            if (!(ls >> f.name >> f.size >> f.hash) || f.size <= 0 || f.size > kMaxFile || f.hash.size() != 64) return false;
            n.files.push_back(f);
        }
    }
    int v[3];
    if (!parseVersion(n.version, v)) return false;
    r = std::move(n);
    return true;
}

std::string hashFile(const std::string& p) {
    std::ifstream f(path(p), std::ios::binary);
    if (!f) return "";
    crypto_blake2b_ctx c;
    crypto_blake2b_init(&c, 32);
    std::vector<char> b(1 << 20);
    while (f.read(b.data(), std::streamsize(b.size())), f.gcount() > 0) crypto_blake2b_update(&c, reinterpret_cast<const uint8_t*>(b.data()), size_t(f.gcount()));
    if (f.bad()) return "";
    uint8_t h[32];
    crypto_blake2b_final(&c, h);
    std::string s;
    char two[3];
    for (uint8_t x : h) { std::snprintf(two, sizeof two, "%02x", x); s += two; }
    return s;
}

bool swapPaths(const std::string& a, const std::string& b) {
    // in one step where the system can: then there is no moment without a game
#ifdef __APPLE__
    if (renamex_np(a.c_str(), b.c_str(), RENAME_SWAP) == 0) return true;
#elif defined(__linux__) && defined(SYS_renameat2)
    if (syscall(SYS_renameat2, AT_FDCWD, a.c_str(), AT_FDCWD, b.c_str(), 2 /* RENAME_EXCHANGE */) == 0) return true;
#endif
    const fs::path x = path(a), y = path(b), aside = path(a + ".old");
    std::error_code ec, e2;
    if (!fs::exists(x, ec)) return false;
    fs::rename(y, aside, ec);
    if (ec) return false;
    fs::rename(x, y, ec);
    if (ec) { fs::rename(aside, y, e2); return false; }
    fs::rename(aside, x, e2);
    return true;
}

bool onlyOurs(const std::string& folder) {
    static const char* ours[] = {"power-tumbling", "data", "README.txt", "icon.png", "LICENSE.txt", "THIRD_PARTY.txt"};
    std::error_code ec;
    bool program = false;
    for (fs::directory_iterator i(path(folder), ec), end; !ec && i != end; i.increment(ec)) {
        const std::string n = i->path().filename().u8string();
        if (std::none_of(std::begin(ours), std::end(ours), [&](const char* o) { return n == o; })) return false;
        program |= n == ours[0];
    }
    return !ec && program;
}

// ---------------------------------------------------------------- the updater
struct Updater::Shared {
    std::atomic<State> state{State::Off};
    std::atomic<bool> stop{false}, byHand{false}, busy{false};
    std::atomic<long long> got{0};
    std::string kind, tried;         // set before the first thread starts
    std::mutex m;                    // for those below
    Release rel;
    File file;
    std::string said;

    void fail(const std::string& why, bool again) {
        std::fprintf(stderr, "update: %s\n", why.c_str());
        { std::lock_guard<std::mutex> l(m); said = why; }
        byHand = !again;             // the button tries once more, or opens the download page
        state = State::Failed;
    }
    void look();
    void load();
    std::string unpack(const fs::path& got, const std::string& version);
};

void Updater::Shared::look() {
    std::error_code ec;
    const fs::path dir = downloads(), list = dir / "update.txt";
    for (int i = 0; i < 10 && !stop; ++i) {   // what the last update left behind; its setup may still be closing
#ifndef _WIN32
        fs::remove_all(stage(), ec);
#endif
        if (fs::remove_all(dir, ec); !ec) break;
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    fs::create_directories(dir, ec);
    Release r;
    const bool ok = fetch(releases() + "/latest/download/update.txt", list, kMaxList, stop, got) && readRelease(slurp(list, size_t(kMaxList)), kKey, r);
    if (stop) return;
    if (ok && newer(r.version, ownVersion()))
        for (const auto& f : r.files) if (f.name == fileFor(kind)) {
            { std::lock_guard<std::mutex> l(m); rel = r; file = f; }
            byHand = !replaceable(kind) || r.version == tried;   // tried already, and we are still the old one
            state = State::Available;
            return;
        }
    state = State::Current;
}

// Makes the new version ready beside the old one. Returns what went wrong, or "".
std::string Updater::Shared::unpack(const fs::path& from, const std::string& version) {
#ifdef _WIN32
    (void)from; (void)version;       // the setup does it, after the game has closed
#else
    auto still = [this] { return !stop; };
    const fs::path to = stage();
    std::error_code ec;
    fs::remove_all(to, ec);
    if (!fs::create_directory(to, ec)) return "The new version could not be put beside the old one.";
#ifdef __APPLE__
    const fs::path disk = downloads() / "disk", app = to / "Power Tumbling.app", program = app / "Contents/MacOS/Power Tumbling";
    fs::create_directories(disk, ec);
    if (!run({"/usr/bin/hdiutil", "attach", "-nobrowse", "-readonly", "-noautoopen", "-mountpoint", disk.string(), from.string()}, 120, still)) return "The download could not be opened.";
    const bool copied = run({"/usr/bin/ditto", (disk / "Power Tumbling.app").string(), app.string()}, 300, still);
    run({"/usr/bin/hdiutil", "detach", "-force", disk.string()}, 60, always);
    if (!copied || !run({"/usr/bin/codesign", "--verify", "--deep", "--strict", app.string()}, 120, still)) return "The new version could not be unpacked.";
#else
    const fs::path program = to / "power-tumbling/power-tumbling";
    if (!run({"tar", "-xzf", from.string(), "--no-same-owner", "-C", to.string()}, 300, still)) return "The new version could not be unpacked.";
#endif
    // does it start on this computer, and is it the version it should be?
    const fs::path says = downloads() / "version.txt";
    if (!run({program.string(), "--version"}, 60, still, says.string()) || slurp(says, 30) != version + "\n") return "The new version does not run on this computer.";
#endif
    return "";
}

void Updater::Shared::load() {
    std::string version;
    File f;
    { std::lock_guard<std::mutex> l(m); version = rel.version; f = file; }
    const fs::path dir = downloads(), to = dir / f.name;
    std::error_code ec;
    fs::create_directories(dir, ec);
    const bool got_ = fetch(releases() + "/download/v" + version + "/" + f.name, to, f.size, stop, got);
    if (stop) return;
    std::string why;
    bool again = true;
    if (!got_) why = "The download did not finish.";
    else if ((long long)fs::file_size(to, ec) != f.size || ec || hashFile(to.u8string()) != f.hash) why = "The download was damaged.";
    else { again = false; why = unpack(to, version); }
    if (stop) return;
    if (why.empty()) { state = State::Ready; return; }
    fs::remove_all(dir, ec);
#ifndef _WIN32
    fs::remove_all(stage(), ec);
#endif
    fail(why, again);
}

Updater::Updater() : s_(std::make_shared<Shared>()) {
    if (kKey[0]) s_->kind = packageKind();
    if (!possible()) return;
    std::istringstream is(slurp(pendingFile(), 40));   // written by install(), below
    if (is >> s_->tried) {
        std::error_code ec;
        fs::remove(pendingFile(), ec);
        s_->said = newer(s_->tried, ownVersion()) ? "The update to version " + s_->tried + " did not work. You still have version " + ownVersion() + "." : "Updated to version " + ownVersion() + ".";
    }
}
Updater::~Updater() {
    s_->stop = true;                 // ends a download, and with it curl
    for (int i = 0; i < 50 && s_->busy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

bool Updater::possible() const { return *fileFor(s_->kind); }
Updater::State Updater::state() const { return s_->state; }
bool Updater::byHand() const { return s_->byHand; }
std::string Updater::version() const { std::lock_guard<std::mutex> l(s_->m); return s_->rel.version; }
std::string Updater::said() const { std::lock_guard<std::mutex> l(s_->m); return s_->said; }
double Updater::progress() const {
    std::lock_guard<std::mutex> l(s_->m);
    return s_->file.size ? std::clamp(double(s_->got) / double(s_->file.size), 0.0, 1.0) : 0;
}

void Updater::look() {
    if (!possible() || s_->busy || (s_->state != State::Off && s_->state != State::Current)) return;
    s_->state = State::Looking;
    s_->busy = true;
    std::thread([s = s_] { s->look(); s->busy = false; }).detach();
}

void Updater::load() {
    if ((s_->state != State::Available && s_->state != State::Failed) || s_->byHand || s_->busy) return;
    { std::lock_guard<std::mutex> l(s_->m); s_->said.clear(); }
    s_->got = 0;
    s_->state = State::Loading;
    s_->busy = true;
    std::thread([s = s_] { s->load(); s->busy = false; }).detach();
}

bool Updater::install() {
    if (s_->state != State::Ready) return false;
    std::error_code ec;
    {
        std::ofstream f(pendingFile());
        f << version() << '\n';
    }
#ifdef _WIN32
    const bool ok = startSetup(downloads() / s_->file.name);
#else
    // the old version stays in stage() until the new one has started
#ifdef __APPLE__
    const fs::path fresh = stage() / "Power Tumbling.app";
    const std::vector<std::string> again = {"/usr/bin/open", installed().string()};
#else
    const fs::path fresh = stage() / "power-tumbling";
    const std::vector<std::string> again = {(installed() / "power-tumbling").string()};
#endif
    const fs::path at = installed();
    const bool ok = swapPaths(fresh.string(), at.string());
    if (ok) {                        // starts the new one when this one has closed
        std::vector<std::string> sh = {"/bin/sh", "-c", "cd /; i=0; while kill -0 \"$1\" 2>/dev/null && [ $i -lt 150 ]; do sleep 0.1; i=$((i+1)); done; shift; exec \"$@\"", "sh", std::to_string(getpid())};
        sh.insert(sh.end(), again.begin(), again.end());
        start(sh, "", true);
    }
#endif
    if (!ok) {
        fs::remove(pendingFile(), ec);
        s_->fail("The new version could not be put in place.", false);
    }
    return ok;
}

void Updater::openPage() const {
    const std::string url = releases() + "/latest";
#ifdef _WIN32
    ShellExecuteW(nullptr, L"open", wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    run({"/usr/bin/open", url}, 10, always);
#else
    start({"xdg-open", url}, "", true);
#endif
}
}  // namespace update
