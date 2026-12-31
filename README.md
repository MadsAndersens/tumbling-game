# Open Power Tumbler

A power tumbling game in C++. You control a tumbler through a whole pass: run-up,
round-off, whips, and the saltos you choose and shape in the air, from a simple
layout to a triple back or a Miller. We try to make it somewhat realistic, the movements follow
real tumbling, and speed, height and timing decide what he can do.

![A whole pass in the World final hall, seen from behind the tumbler](docs/pass.webp)

*One of the maintainer's own passes, 33.4 points on Easy: full-full straight, two whips, Miller, two whips and a full-in triffis.*

## Download

One file, installed like any other program. You need no account and no other software.

### [Windows: download the setup](https://github.com/MadsAndersens/tumbling-game/releases/latest/download/Open-Power-Tumbler-Setup.exe)

For Windows 10 (version 1903) or newer, 64-bit.

1. Your browser may say that the file isn't commonly downloaded. In Edge: click **...** next to the file,
   **Keep**, **Show more**, **Keep anyway**. In other browsers, choose to keep the file.
2. Open `Open-Power-Tumbler-Setup.exe` from your downloads.
3. Windows may say "Windows protected your PC". Click **More info**, then **Run anyway**.
4. Click **Install**. The game is then in the Start menu and on the desktop.

Does the message say **Smart App Control**, with no way to run it anyway? That Windows 11 setting blocks every
program without a certificate, and has no exception for a single one. The game can't run while it is on.

To remove it: Settings > Apps > Installed apps > Open Power Tumbler > Uninstall.

### [Mac: download the disk image](https://github.com/MadsAndersens/tumbling-game/releases/latest/download/Open-Power-Tumbler.dmg)

For macOS 11 or newer, on Apple and Intel Macs.

1. Open `Open-Power-Tumbler.dmg` and drag **Open Power Tumbler** onto **Applications**.
2. Open the game from Applications. The Mac stops it the first time: click **Done**, not Move to Trash.
3. Within an hour, open System Settings > **Privacy & Security** and scroll down to Open Power Tumbler. Click
   **Open Anyway**, confirm, and enter your password. From then on it opens normally.

To remove it, move it from Applications to the Trash.

### [Linux: download the package](https://github.com/MadsAndersens/tumbling-game/releases/latest/download/Open-Power-Tumbler.deb)

For 64-bit Ubuntu 22.04, Debian 12, Linux Mint 21 or newer. Open a terminal and run:

```bash
sudo apt install ~/Downloads/Open-Power-Tumbler.deb
```

The game is then among your apps. On many systems you can also open the file and click **Install**.
To remove it: `sudo apt remove open-power-tumbler`.

Another Linux? Unpack [Open-Power-Tumbler-linux.tar.gz](https://github.com/MadsAndersens/tumbling-game/releases/latest/download/Open-Power-Tumbler-linux.tar.gz)
and start `open-power-tumbler` in the folder (glibc 2.35 or newer).

### Why the warning?

Windows and macOS warn about every program whose maker has not paid for a certificate. This game is
free and has none. Download it only from this page. All of its source code is here to read.

Installing a newer version replaces the old one. Your progress is kept, also when you remove the game.

## Build it yourself

You need Git, CMake 3.16 or newer, a C++17 compiler and OpenGL 3.3.

```bash
# macOS:   xcode-select --install && brew install cmake
# Ubuntu:  sudo apt install git cmake g++ libglfw3-dev libgl1-mesa-dev
git clone --filter=blob:none https://github.com/MadsAndersens/tumbling-game.git   # skips old versions of big files
cd tumbling-game
cmake -S game -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/tumbling_game
```

GLFW is downloaded during configuration if it is not installed. Start with
**Learn the controls** in the menu. All keys, and an honest list of what does and
does not work yet, are in [PLAY.md](PLAY.md).

## What is where

| Folder | Contents |
|---|---|
| [`code/`](code/README.md) | The engine: body model, physics, skills, the clips the movements come from, tests |
| [`game/`](game/README.md) | The game: window, input, camera, hall, sound, menus, lessons, scoring, replays |
| [`figure/`](figure/README.md) | The 3D gymnast, and the scripts that build him |
| [`packaging/`](packaging/README.md) | Makes the downloads for macOS, Windows and Linux |
| [`anim/`](anim/README.md) | Builds the skill clips from what was measured in video of real tumblers, and checks them in the engine and the game |
| `clips/` | The skill clips those scripts make, one JSON file per skill, before they become the engine's tables |
| `tumbling_reference_data.json` | Published measurements of the sport that the engine is compared with |

The physics is checked against exact laws and published measurements in
[code/VALIDATION.md](code/VALIDATION.md), which also says where it does not match.

## Contributing

Bug reports, ideas and pull requests are welcome. Read
[CONTRIBUTING.md](CONTRIBUTING.md) first; coding agents also follow
[AGENTS.md](AGENTS.md). Every change to `main` goes through a pull request that
the maintainer reviews and merges. Found a security problem? See [SECURITY.md](SECURITY.md).

## License

Copyright (C) 2026 MadsAndersens and contributors. The game is free software under
the [GNU General Public License, version 3](LICENSE), without any warranty: you may use,
change and share it, but if you share a changed version you have to share its source
under the same license. Models, fonts, libraries and movement data have their own
origins and terms: see [ASSETS.md](ASSETS.md).

**Is something of yours in here against your will?** If I used your video, files or anything else by
accident, contact me, Mads, and I will remove it immediately:
[open an issue](https://github.com/MadsAndersens/tumbling-game/issues/new) or reach me through
[my GitHub profile](https://github.com/MadsAndersens).

This is just a hobby project.
