// Updates: which list of files the game trusts, and putting a new version in the place of the old one.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include "monocypher/monocypher.h"
#include "update.hpp"

namespace fs = std::filesystem;
static int fails = 0;
static void yes(const char* what, bool ok) { if (!ok) { std::printf("FAIL %s\n", what); ++fails; } }
static std::string hex(const uint8_t* b, size_t n) {
    std::string s;
    char two[3];
    for (size_t i = 0; i < n; ++i) { std::snprintf(two, sizeof two, "%02x", b[i]); s += two; }
    return s;
}
static void write(const fs::path& p, const std::string& s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }
static std::string read(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

int main() {
    using namespace update;
    yes("0.10.0 after 0.9.2", newer("0.10.0", "0.9.2"));
    yes("1.0.0 after 0.9.9", newer("1.0.0", "0.9.9"));
    yes("not after itself", !newer("0.3.1", "0.3.1"));
    yes("not an older one", !newer("0.3.0", "0.3.1"));
    for (const char* bad : {"", "1", "1.2", "1.2.3.4", "1.2.3-beta", "../1.2.3", "9999999.0.0"}) yes(bad, !newer(bad, "0.0.1"));

    uint8_t seed[32], other[32], secret[64], pub[32], secret2[64], pub2[32], sig[64];
    for (int i = 0; i < 32; ++i) { seed[i] = uint8_t(i); other[i] = uint8_t(i + 1); }
    crypto_eddsa_key_pair(secret, pub, seed);
    crypto_eddsa_key_pair(secret2, pub2, other);
    const std::string key = hex(pub, 32), h(64, 'a');
    auto sign = [&](const std::string& s, const uint8_t* sk) {
        crypto_eddsa_sign(sig, sk, reinterpret_cast<const uint8_t*>(s.data()), s.size());
        return s + "signature " + hex(sig, 64) + "\n";
    };
    const std::string body = "open-power-tumbler update 1\nversion 0.4.0\nfile Open-Power-Tumbler.dmg 1234 " + h + "\nfile Open-Power-Tumbler-Setup.exe 99 " + h + "\n";
    const std::string good = sign(body, secret);
    Release r;
    yes("a good list", readRelease(good, key, r) && r.version == "0.4.0" && r.files.size() == 2 && r.files[0].name == "Open-Power-Tumbler.dmg" && r.files[0].size == 1234 && r.files[0].hash == h);
    Release n;
    for (size_t i = 0; i < good.size() - 1; ++i) {   // one bit changed anywhere
        std::string b = good;
        b[i] = char(b[i] ^ 1);
        if (readRelease(b, key, n)) { std::printf("FAIL accepted with byte %d changed\n", int(i)); ++fails; }
    }
    for (size_t i = 0; i < good.size() - 1; ++i) if (readRelease(good.substr(0, i), key, n)) { std::printf("FAIL accepted cut off at %d\n", int(i)); ++fails; }
    yes("signed by someone else", !readRelease(sign(body, secret2), key, n));
    yes("no key", !readRelease(good, "", n));
    yes("no signature", !readRelease(body, key, n));
    yes("a page instead of the list", !readRelease("<html>Not found</html>", key, n));
    yes("something added after it", !readRelease(good + "file x 1 " + h + "\n", key, n));
    yes("another kind of list", !readRelease(sign("open-power-tumbler update 2\nversion 0.4.0\n", secret), key, n));
    yes("a wrong size", !readRelease(sign("open-power-tumbler update 1\nversion 0.4.0\nfile a -1 " + h + "\n", secret), key, n));
    yes("nothing taken from a bad one", n.version.empty());

    const fs::path dir = fs::temp_directory_path() / "tumbling update tést";
    fs::remove_all(dir);
    write(dir / "abc", "abc");
    yes("hash", hashFile((dir / "abc").u8string()) == "bddd813c634239723171ef3fee98579b94964e3bb1cb3e427262c8c068d52319");   // python3: hashlib.blake2b(b"abc", digest_size=32)
    yes("hash of nothing there", hashFile((dir / "no").u8string()).empty());

    const fs::path game = dir / "game", fresh = dir / "fresh";
    write(game / "open-power-tumbler", "old");
    write(game / "data/a", "old");
    write(fresh / "open-power-tumbler", "new");
    yes("only ours", onlyOurs(game.u8string()));
    yes("swap", swapPaths(fresh.string(), game.string()) && read(game / "open-power-tumbler") == "new" && read(fresh / "open-power-tumbler") == "old" && read(fresh / "data/a") == "old");
    fs::remove_all(fresh);
    yes("nothing to swap in", !swapPaths(fresh.string(), game.string()) && read(game / "open-power-tumbler") == "new");
    write(game / "my holiday.jpg", "x");
    yes("someone's own files beside it", !onlyOurs(game.u8string()));
    yes("not a game", !onlyOurs((dir / "nothing").u8string()));
    fs::remove_all(dir);
    std::printf(fails ? "%d failed\n" : "updates: all good\n", fails);
    return fails != 0;
}
