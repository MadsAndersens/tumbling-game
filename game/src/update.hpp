// New versions from the download page. A packaged game asks at the start whether
// there is a newer release, and the title screen then has a button that downloads
// and installs it. How the pieces fit together: "Updates" in packaging/README.md.
//
// The release holds update.txt, written and signed by packaging/sign_update.sh:
//   power-tumbling update 1
//   version 0.4.0
//   file Power-Tumbling-Setup.exe 98123456 <BLAKE2b-256, hex>
//   signature <EdDSA of all lines above, hex>
// Nothing is installed that isn't in a list signed with the maintainer's key.
#pragma once
#include <memory>
#include <string>
#include <vector>

namespace update {

struct File { std::string name, hash; long long size = 0; };
struct Release { std::string version; std::vector<File> files; };

bool newer(const std::string& a, const std::string& b);          // a is a later version than b ("0.10.0" than "0.9.2")
bool readRelease(const std::string& text, const std::string& publicKey, Release& r);   // false: not ours, or damaged
std::string hashFile(const std::string& path);                   // "" if it can't be read
// Puts `fresh` where `old` is and the other way round; false: nothing has changed.
bool swapPaths(const std::string& fresh, const std::string& old);
// Only the game's own files are in this folder, so that it can be replaced whole.
bool onlyOurs(const std::string& folder);

class Updater {
public:
    enum class State { Off, Looking, Current, Available, Loading, Ready, Failed };
    Updater();
    ~Updater();
    bool possible() const;           // this copy came from the download page (not a build from source)
    void look();                     // asks in the background; no answer = Current
    State state() const;
    std::string version() const;     // the new one
    bool byHand() const;             // this copy can't replace itself: the button opens the download page
    double progress() const;         // 0..1 while loading
    std::string said() const;        // what to tell the player about the last update, or why one failed
    void load();                     // downloads, checks and unpacks in the background, then Ready. Also after a failed download
    bool install();                  // from Ready: true = quit now, the new version starts by itself
    void openPage() const;

    struct Shared;                   // outlives the game when it quits during a download
private:
    std::shared_ptr<Shared> s_;
};

std::string ownVersion();
// Asks a web address and waits for the answer (not in the thread that draws). With a body it is sent there. false: no answer.
bool ask(const std::string& url, const std::string& body, std::string& answer);
}  // namespace update
