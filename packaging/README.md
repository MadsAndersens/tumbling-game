# Downloads for players

Makes one file per system that runs without developer tools:

| System | Command | Result in `dist/` |
|---|---|---|
| macOS 11+, Apple and Intel | `packaging/pack.sh macos` on a Mac | `Open-Power-Tumbler.dmg`: drag the app to Applications |
| Windows 10 (1903)+, 64-bit | `packaging/pack.sh windows` on Linux with `g++-mingw-w64-x86-64-posix` and `nsis` | `Open-Power-Tumbler-Setup.exe`: Start menu entry and uninstaller, no administrator needed |
| Linux, 64-bit x86 | `packaging/pack.sh linux`; build on the oldest system to support (CI: Ubuntu 22.04, glibc 2.35) | `Open-Power-Tumbler.deb` for Ubuntu, Debian and Mint, `Open-Power-Tumbler-linux.tar.gz` for the rest |

The names carry no version, so the links in the main README (`releases/latest/download/<name>`)
always give the newest release. Do not rename the files.

`packaging/check.sh <file>` installs or unpacks a finished download, starts it with an empty home
folder, lets it play all lessons by itself and takes pictures. On Windows it uninstalls it again.
The Windows setup is 32-bit: testing it under Wine needs `wine32` as well.

The `package` workflow does both for all three systems and keeps the files for 14 days as artifacts of the
run. It runs on every push to `production`, and a release uses the files of that run. For a try, start it on any
branch (Actions tab, "Run workflow"). It does not publish anything: a release is made by hand.
GitHub's Macs have no graphics chip that OpenGL can use, so `macos/software_gl.m` lets the check, and only
the check, draw in software. The files players get are the ones checked.

## Making a release

The steps are in [docs/MAINTAINING.md](../docs/MAINTAINING.md#making-a-release). The artifacts `windows`, `macos` and
`linux` of a run come as zip files: unpack all three into `dist/`. The files themselves keep their names.

## What is in the files

- Version: `project(... VERSION ...)` in `game/CMakeLists.txt`.
- Source address in the read-me files: `TUMBLE_SOURCE_URL` in `package.cmake`.
- What goes in: `package.cmake`. A file the game reads through `platform::gameFile` or
  `platform::figureFile` must be installed there; `assets/`, `fonts/` and `figure/out/looks/` go in whole.
- `game/sounds/*.wav` are cut from a broadcast and are not ours. To take them out, delete the folder: the
  game then makes its own impact sounds (`thud` in `game/src/audio.cpp`), and new recordings with the same names take
  their place. Copies already downloaded keep what they have until they are updated.
- Freestyle is not on the title screen of a download yet: `TUMBLE_FREESTYLE` in `game/CMakeLists.txt`. To try a package with it,
  add `-DTUMBLE_FREESTYLE=ON` to `pack.sh`.
- New library, typeface or model: add it to `THIRD_PARTY.txt`.
- Icon: `make_icon.py` (Pillow) writes `icon.png`, `.ico` and `.icns`.
- A packaged game writes `log.txt` in the player's progress folder and shows start-up errors in a dialog.

## The Windows setup

`windows/setup.nsi` installs for the current user in `%LOCALAPPDATA%\Programs\Open Power Tumbler`.
The player's progress is in `%APPDATA%\Open Power Tumbler`; neither an update nor an uninstall touches it.

`/S /UPDATE` updates without questions: it waits up to 60 s for the game to close, unpacks beside the
old version, swaps the two by renaming and starts the game again. If anything fails the old version
stays. The exit code is 0 only when the new version is in place.

## Updates

A packaged game asks `releases/latest/download/update.txt` at the start for a newer version (Settings turns that
off). If there is one, the title screen has an "Update game" button. The code is `game/src/update.*`.

- `update.txt` lists version, size and BLAKE2b hash of each file and is signed with the maintainer's key. The game
  knows only the public half (`game/src/update_key.inc`) and installs nothing that isn't in a signed list, so a
  swapped file on the page or a look-alike page does no harm. While `update_key.inc` is empty the game never looks.
- The file is checked first. On Mac and Linux the new version is then unpacked beside the old one, started once with
  `--version`, and swapped in by renaming. On Windows the setup does the same with `/S /UPDATE`. If any step fails,
  the old version stays, and the button tries again or opens the download page.
- `data/package.txt` says how a copy was installed: `windows-setup`, `macos-dmg`, `linux-tar`, or `linux-deb`, where
  the button only opens the download page. Without it (a build from source) there is no button.
- Progress is in another folder and is not touched.

Once, on the maintainer's own computer: `packaging/sign_update.sh key`, commit `update_key.inc`, and keep a copy of
the private key. For each release: `packaging/sign_update.sh dist` when all files are in `dist/`, and `update.txt`
goes on the release with them. The tag must be `v<version>`. Never rename the files: games out there ask for these names.

To try it: build with `-DTUMBLE_UPDATE_KEY=<another public key>` and start the game with
`TUMBLE_UPDATE_URL=http://127.0.0.1:8000`, a folder laid out as `latest/download/update.txt` and `download/v<version>/`.

## Signing

The Mac app carries an ad-hoc signature that names nobody, so macOS stops the first start until the
player allows it in System Settings (steps in `macos/readme.txt.in`). With a paid Apple
Developer account: `MACOS_SIGN_ID="Developer ID Application: ..." packaging/pack.sh macos`, then
`xcrun notarytool submit ... --wait` and `xcrun stapler staple`. The Windows program is not signed,
so SmartScreen warns until enough people have downloaded it.
