# Downloads for players

Makes one file per system that runs without developer tools:

| System | Command | Result in `dist/` |
|---|---|---|
| macOS 11+, Apple and Intel | `packaging/pack.sh macos` on a Mac | `power-tumbling-<version>-macos.zip` with `Power Tumbling.app` |
| Windows 10 (1903)+, 64-bit | `packaging/pack.sh windows` on Linux with `g++-mingw-w64-x86-64-posix` | `...-windows.zip` with one program and its `data` folder |
| Linux, 64-bit x86 | `packaging/pack.sh linux`; build on the oldest system to support (CI: Ubuntu 22.04, glibc 2.35) | `...-linux.tar.gz` |

`packaging/check.sh <file>` unpacks a finished download into a folder with an odd name,
starts it with an empty home folder, lets it play all lessons by itself and takes pictures.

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

## Signing

The Mac app carries an ad-hoc signature that names nobody, so macOS stops the first start until the
player allows it in System Settings (steps in `macos/readme.txt.in`). With a paid Apple
Developer account: `MACOS_SIGN_ID="Developer ID Application: ..." packaging/pack.sh macos`, then
`xcrun notarytool submit ... --wait` and `xcrun stapler staple`. The Windows program is not signed,
so SmartScreen warns until enough people have downloaded it.
