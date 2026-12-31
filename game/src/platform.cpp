#include "platform.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

#ifdef _WIN32
// laptops with two graphics chips: ask for the fast one
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace platform {
namespace {
#ifdef _WIN32
std::wstring wide(const std::string& s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
#endif

fs::path ownDir() {
#if defined(_WIN32)
    std::wstring b(32768, L'\0');
    b.resize(GetModuleFileNameW(nullptr, b.data(), DWORD(b.size())));
    return fs::path(b).parent_path();
#elif defined(__APPLE__)
    uint32_t n = 0;
    _NSGetExecutablePath(nullptr, &n);
    std::string b(n, '\0');
    _NSGetExecutablePath(b.data(), &n);
    std::error_code ec;
    const fs::path p = fs::canonical(b.c_str(), ec);
    return (ec ? fs::path(b.c_str()) : p).parent_path();
#else
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

#ifdef TUMBLE_PACKAGED

std::string packagedDir() {
#ifdef __APPLE__
    return (ownDir().parent_path() / "Resources" / "data").generic_u8string();   // Open Power Tumbler.app/Contents
#else
    return (ownDir() / "data").generic_u8string();
#endif
}
#endif

std::string find(const char* packagedSub, const char* sourceDir, const std::string& name) {
    static const char* set = std::getenv("TUMBLE_DATA_DIR");
#ifdef TUMBLE_PACKAGED
    (void)sourceDir;
    static const std::string root = set ? set : packagedDir();
    return root + packagedSub + "/" + name;
#else
    return (set ? std::string(set) + packagedSub : std::string(sourceDir)) + "/" + name;
#endif
}
}  // namespace

#ifdef TUMBLE_PACKAGED   // the builder's own folders stay out of the program
std::string gameFile(const std::string& name) { return find("", "", name); }
std::string figureFile(const std::string& name) { return find("/figure", "", name); }
#else
std::string gameFile(const std::string& name) { return find("", TUMBLE_SOURCE_GAME_DIR, name); }
std::string figureFile(const std::string& name) { return find("/figure", TUMBLE_SOURCE_FIGURE_DIR, name); }
#endif

std::string programDir() { return ownDir().u8string(); }

void setEnv(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

void shiftShortcuts(bool on) {
#ifdef _WIN32
    // (as in Microsoft's "Disabling Shortcut Keys in Games"; the change ends with the Windows session at the latest)
    static const STICKYKEYS sticky = [] { STICKYKEYS k{sizeof(STICKYKEYS), 0}; SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof k, &k, 0); return k; }();
    static const FILTERKEYS filter = [] { FILTERKEYS k{}; k.cbSize = sizeof k; SystemParametersInfoW(SPI_GETFILTERKEYS, sizeof k, &k, 0); return k; }();
    STICKYKEYS s = sticky;
    FILTERKEYS f = filter;
    // whoever uses these aids keeps them as they are
    if (!on && !(s.dwFlags & SKF_STICKYKEYSON)) s.dwFlags &= ~DWORD(SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
    if (!on && !(f.dwFlags & FKF_FILTERKEYSON)) f.dwFlags &= ~DWORD(FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY);
    SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof s, &s, 0);
    SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof f, &f, 0);
#else
    (void)on;
#endif
}

void logTo(const std::string& dir) {
    std::error_code ec;
    fs::create_directories(fs::u8path(dir), ec);
    const fs::path p = fs::u8path(dir) / "log.txt";
#ifdef _WIN32
    if (!_wfreopen(p.c_str(), L"w", stderr)) return;
#else
    if (!std::freopen(p.c_str(), "w", stderr)) return;
#endif
    std::setvbuf(stderr, nullptr, _IONBF, 0);   // the last line before a crash is the one that counts
}

void fatal(const std::string& message, bool dialog) {
    std::fprintf(stderr, "%s\n", message.c_str());
    if (!dialog) return;
#if defined(_WIN32)
    MessageBoxW(nullptr, wide(message).c_str(), L"Open Power Tumbler", MB_OK | MB_ICONERROR);
#elif defined(__APPLE__)
    if (CFStringRef text = CFStringCreateWithCString(nullptr, message.c_str(), kCFStringEncodingUTF8)) {
        CFOptionFlags answer = 0;
        CFUserNotificationDisplayAlert(0, kCFUserNotificationStopAlertLevel, nullptr, nullptr, nullptr, CFSTR("Open Power Tumbler cannot start"), text, nullptr, nullptr, nullptr, &answer);
        CFRelease(text);
    }
#endif
}
}  // namespace platform
