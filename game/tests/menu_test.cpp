// Deleting in the menus asks every time: the setups of freestyle, and the careers. What the scoreboard
// answers is read with care. Without a window.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "frontend.hpp"

namespace fs = std::filesystem;

namespace {
int failed = 0;
void check(bool ok, const std::string& what) {
    if (!ok) ++failed;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

void press(Frontend& f, int key, int times = 1) {
    for (int i = 0; i < times; ++i) { f.key(key, true); f.key(key, false); }
}

// The front end as the game starts it, on its title screen, with nothing behind it.
std::unique_ptr<Frontend> start() {
    Frontend::Host h;
    h.stand = h.run = h.quit = h.fullscreen = h.nextCamera = [] {};
    h.track = [](double, double, bool) {};
    h.speed = [](double) {};
    h.muted = h.elite = h.keyHelp = [](bool) {};
    h.level = [](int) {};
    h.camera = [](int, double) {};
    h.cameraName = [] { return std::string(); };
    h.tumbler = [](const Tumbler&) {};
    h.lay = [](const tumble::Setup&, double) {};
    h.setupStart = [] { return 0.0; };
    h.running = [] { return false; };
    auto f = std::make_unique<Frontend>();
    f->init(h);
    return f;
}

std::string setups() {
    std::string names;
    for (const auto& s : save::loadSetups(8)) names += s.name;
    return names;
}
std::string careers() {
    std::string names;
    for (const auto& c : save::load().careers) names += c.name;
    return names;
}

#ifdef TUMBLE_FREESTYLE
// The list of setups, on the first of his own.
std::unique_ptr<Frontend> ownSetups() {
    std::vector<tumble::Setup> own;
    for (const char* name : {"A", "B", "C"}) {
        own.push_back(tumble::readySetups().front());
        own.back().name = name;
    }
    save::storeSetups(own);
    auto f = start();
    press(*f, GLFW_KEY_DOWN, 3);   // Learn the controls, Career, Free play, Freestyle
    press(*f, GLFW_KEY_ENTER);
    press(*f, GLFW_KEY_DOWN, int(tumble::readySetups().size()));
    return f;
}

void deletesSetups() {
    auto f = ownSetups();
    press(*f, GLFW_KEY_BACKSPACE);
    check(setups() == "ABC", "Backspace asks before a setup goes");
    press(*f, GLFW_KEY_BACKSPACE);
    check(setups() == "BC", "the second one deletes it");
    press(*f, GLFW_KEY_BACKSPACE);
    check(setups() == "BC", "and asks again for the one that moved up into its line");
    press(*f, GLFW_KEY_BACKSPACE);
    check(setups() == "C", "which the next one deletes");

    f = ownSetups();
    press(*f, GLFW_KEY_BACKSPACE);
    press(*f, GLFW_KEY_DOWN);
    press(*f, GLFW_KEY_UP);
    press(*f, GLFW_KEY_BACKSPACE);
    check(setups() == "ABC", "it asks again after he has looked at another one");
}
#endif

void deletesCareers() {
    save::Data d = save::load();
    for (const char* name : {"A", "B", "C"}) save::newCareer(d, name);
    save::store(d);
    auto f = start();
    press(*f, GLFW_KEY_ENTER);   // Career: the list, on the one played last
    press(*f, GLFW_KEY_BACKSPACE, 3);
    check(careers() == "ABC", "Backspace alone never deletes a career");
    press(*f, GLFW_KEY_ENTER);
    check(careers() == "ABC", "\"Keep it\" is what he is on when asked");
    press(*f, GLFW_KEY_BACKSPACE);
    press(*f, GLFW_KEY_DOWN);
    press(*f, GLFW_KEY_ENTER);
    check(careers() == "AB", "\"Delete it\" deletes the one");
    press(*f, GLFW_KEY_BACKSPACE, 3);
    press(*f, GLFW_KEY_ENTER);
    check(careers() == "AB", "and he is asked again for the next");
}
void readsTheScoreboard() {
    std::string all;
    for (int i = 0; i < 40; ++i) all += board::text({i, i, 1}) + "\n";
    check(all.find("Somebody") == std::string::npos && board::text({5, 25, 42}) == "Clever Otter 42", "every nickname has its words");
    check(board::text({40, 0, 1}) == "Somebody" && board::text({0, -1, 1}) == "Somebody", "and there are no others");
    const auto rows = board::readRows("7 2250 700 1550 5 25 42 0.5.0 1798671897 6 whips, Miller\nrubbish\n8 1 1 1 99 1 1 0.5.0 1 Whip\n\n");
    check(rows.size() == 1 && rows[0].id == 7 && rows[0].total == 22.5 && rows[0].skills == "6 whips, Miller", "lines that make no sense are left out");
}
}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / "tumble_menu_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
#ifdef _WIN32
    _putenv_s("TUMBLE_SAVE_DIR", dir.string().c_str());
#else
    setenv("TUMBLE_SAVE_DIR", dir.string().c_str(), 1);
#endif
#ifdef TUMBLE_FREESTYLE
    deletesSetups();
#endif
    deletesCareers();
    readsTheScoreboard();
    fs::remove_all(dir);
    std::printf("%d failed\n", failed);
    return failed != 0;
}
