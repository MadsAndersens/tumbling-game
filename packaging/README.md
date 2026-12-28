# Downloads for players

Makes one file per system that runs without developer tools:

| System | Command | Result in `dist/` |
|---|---|---|
| macOS 11+, Apple and Intel | `packaging/pack.sh macos` on a Mac | `Power-Tumbling.dmg`: drag the app to Applications |
| Windows 10 (1903)+, 64-bit | `packaging/pack.sh windows` on Linux with `g++-mingw-w64-x86-64-posix` and `nsis` | `Power-Tumbling-Setup.exe`: Start menu entry and uninstaller, no administrator needed |
| Linux, 64-bit x86 | `packaging/pack.sh linux`; build on the oldest system to support (CI: Ubuntu 22.04, glibc 2.35) | `Power-Tumbling.deb` for Ubuntu, Debian and Mint, `Power-Tumbling-linux.tar.gz` for the rest |

The names carry no version, so the links in the main README (`releases/latest/download/<name>`)
always give the newest release. Do not rename the files.

`packaging/check.sh <file>` installs or unpacks a finished download, starts it with an empty home
folder, lets it play all lessons by itself and takes pictures. On Windows it uninstalls it again.
The Windows setup is 32-bit: testing it under Wine needs `wine32` as well.

The `package` workflow (Actions tab, "Run workflow") does both for all three systems and keeps
the files for 14 days as artifacts of the run. It does not publish anything: a release is made by hand.

- Version: `project(... VERSION ...)` in `game/CMakeLists.txt`.
- Source address in the read-me files: `TUMBLE_SOURCE_URL` in `package.cmake`.
- What goes in: `package.cmake`. A file the game reads through `platform::gameFile` or
  `platform::figureFile` must be installed there; `assets/`, `fonts/` and `figure/out/looks/` go in whole.
- Left out on purpose: `game/sounds/*.wav`, cut from a broadcast. Without them the game makes
  its own impact sounds (`thud` in `game/src/audio.cpp`).
- New library, typeface or model: add it to `THIRD_PARTY.txt`.
- Icon: `make_icon.py` (Pillow) writes `icon.png`, `.ico` and `.icns`.
- A packaged game writes `log.txt` in the player's progress folder and shows start-up errors in a dialog.

## The Windows setup

`windows/setup.nsi` installs for the current user in `%LOCALAPPDATA%\Programs\Power Tumbling`.
The player's progress is in `%APPDATA%\Power Tumbling`; neither an update nor an uninstall touches it.

`/S /UPDATE` updates without questions: it waits up to 60 s for the game to close, unpacks beside the
old version, swaps the two by renaming and starts the game again. If anything fails the old version
stays. The exit code is 0 only when the new version is in place.

`data/package.txt` tells the game which download it came from: `windows-setup`, `macos-dmg`,
`linux-deb` or `linux-tar`.

## Signing

The Mac app carries an ad-hoc signature that names nobody, so macOS stops the first start until the
player allows it in System Settings (steps in `macos/readme.txt.in`). With a paid Apple
Developer account: `MACOS_SIGN_ID="Developer ID Application: ..." packaging/pack.sh macos`, then
`xcrun notarytool submit ... --wait` and `xcrun stapler staple`. The Windows program is not signed,
so SmartScreen warns until enough people have downloaded it.
