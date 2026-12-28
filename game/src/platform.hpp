#pragma once
// What differs between a build in the source tree and a packaged game, and
// between the systems: where the game's files are, and how to tell a player
// without a terminal that something went wrong.
#include <string>

namespace platform {
// A file of the game (fonts/..., assets/hall/..., sounds/...), or of the figure
// (gymnast.glb, props/people.bin). A packaged game (TUMBLE_PACKAGED) looks next to
// its own program, a development build in the source tree. TUMBLE_DATA_DIR overrides both.
std::string gameFile(const std::string& name);
std::string figureFile(const std::string& name);
std::string programDir();             // the folder the program itself is in

// Windows asks about Sticky Keys after five taps of Shift, and about Filter Keys
// when it is held for long: both are twists here. false: not while the game has
// the keyboard; true: as the player had it. Elsewhere it does nothing.
void shiftShortcuts(bool on);

void setEnv(const char* name, const char* value);

// A packaged game has no terminal: send messages to log.txt in this folder.
void logTo(const std::string& dir);
// Prints the message and, with a window, shows it in a dialog.
void fatal(const std::string& message, bool dialog);
}
