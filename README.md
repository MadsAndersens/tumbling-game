# Tumbling game

A power tumbling game in C++. You control a tumbler through a whole pass: run-up,
round-off, whips, and the saltos you choose and shape in the air, from a simple
layout to a triple back or a Miller. Realism comes first: the movements follow
real tumbling, and speed, height and timing decide what he can do.

![A back layout in the World final hall](docs/screenshot.jpg)

## Play

You need CMake 3.16 or newer, a C++17 compiler and OpenGL 3.3.

```bash
# macOS:   xcode-select --install && brew install cmake
# Ubuntu:  sudo apt install cmake g++ libglfw3-dev libgl1-mesa-dev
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

How well the physics matches published measurements, including where it does
not, is in [code/VALIDATION.md](code/VALIDATION.md).

## Contributing

Bug reports, ideas and pull requests are welcome. Read
[CONTRIBUTING.md](CONTRIBUTING.md) first; coding agents also follow
[AGENTS.md](AGENTS.md). Every change to `main` goes through a pull request that
the maintainer reviews.

## License

Copyright (C) 2026 MadsAndersens and contributors. The game is free software under
the [GNU General Public License, version 3](LICENSE), without any warranty: you may use,
change and share it, but if you share a changed version you have to share its source
under the same license. Models, fonts, libraries and movement data have their own
origins and terms: see [ASSETS.md](ASSETS.md).

This is a hobby project. It is not connected to or endorsed by the FIG, any
federation, or any athlete.
