// Writes and signs update.txt, the list the game trusts (see game/src/update.hpp).
// Used through sign_update.sh.
//   sign_update key <private key file> <update_key.inc>
//   sign_update sign <private key file> <update_key.inc> <version> <update.txt> <file>...
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "../game/third_party/monocypher/monocypher.h"

static std::string hex(const uint8_t* b, size_t n) {
    std::string s;
    char two[3];
    for (size_t i = 0; i < n; ++i) { std::snprintf(two, sizeof two, "%02x", b[i]); s += two; }
    return s;
}
static std::string read(const std::string& p, bool& ok) {
    std::ifstream f(p, std::ios::binary);
    ok = bool(f);
    return {std::istreambuf_iterator<char>(f), {}};
}
static int fail(const std::string& why) { std::fprintf(stderr, "%s\n", why.c_str()); return 1; }

int main(int argc, char** argv) {
    const std::vector<std::string> a(argv + 1, argv + argc);
    if (a.size() < 3 || (a[0] == "key") != (a.size() == 3) || (a[0] != "key" && (a[0] != "sign" || a.size() < 6))) return fail("see the top of sign_update.cpp");
    uint8_t seed[32], secret[64], pub[32];
    bool ok;
    if (a[0] == "key") {
        std::ifstream r("/dev/urandom", std::ios::binary);
        if (!r.read(reinterpret_cast<char*>(seed), 32)) return fail("no random numbers");
        std::ofstream k(a[1], std::ios::binary);
        k << hex(seed, 32) << "\n";
        k.close();
        if (!k) return fail("cannot write " + a[1]);
    } else {
        const std::string k = read(a[1], ok);
        if (!ok || k.size() < 64) return fail("cannot read the key " + a[1]);
        for (int i = 0; i < 32; ++i) { unsigned v; if (std::sscanf(k.c_str() + 2 * i, "%2x", &v) != 1) return fail("this is no key: " + a[1]); seed[i] = uint8_t(v); }
    }
    crypto_eddsa_key_pair(secret, pub, seed);
    const std::string inc = "\"" + hex(pub, 32) + "\"\n";
    if (a[0] == "key") {
        std::ofstream f(a[2], std::ios::binary);
        f << inc;
        f.close();
        return f ? 0 : fail("cannot write " + a[2]);
    }
    if (read(a[2], ok) != inc) return fail("The games out there would refuse this: the key does not belong to " + a[2] + ".");
    std::string text = "open-power-tumbler update 1\nversion " + a[3] + "\n";
    for (size_t i = 5; i < a.size(); ++i) {
        const std::string b = read(a[i], ok);
        if (!ok || b.empty()) return fail("cannot read " + a[i]);
        uint8_t h[32];
        crypto_blake2b(h, 32, reinterpret_cast<const uint8_t*>(b.data()), b.size());
        text += "file " + a[i].substr(a[i].find_last_of('/') + 1) + " " + std::to_string(b.size()) + " " + hex(h, 32) + "\n";
    }
    uint8_t sig[64];
    crypto_eddsa_sign(sig, secret, reinterpret_cast<const uint8_t*>(text.data()), text.size());
    std::ofstream f(a[4], std::ios::binary);
    f << text << "signature " << hex(sig, 64) << "\n";
    f.close();
    return f ? 0 : fail("cannot write " + a[4]);
}
