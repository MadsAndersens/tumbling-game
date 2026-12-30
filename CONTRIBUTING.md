# Contributing

Thanks for helping. The aim is a tumbling game that looks and feels like the
real sport, so a change is judged by how he moves and how it plays, as well as by the code.

## Before you start

- **Bugs:** open an issue with the steps, your system, and the difficulty and
  keys you used. A screenshot or short film helps a lot.
- **Changes, small or big:** send a pull request straight away. The maintainer reviews it and decides.
- **Something big** (new skills, changes to controls, scoring, the look or the physics)? You may open an
  issue first, to hear whether it fits before you put the work in. You don't have to.

## How a change gets in

1. Fork the repository and make a branch from `main`.
2. Keep to one topic per pull request.
3. Build and run the tests (below).
4. Open a pull request against `main`, never `production`, and fill in the template. Say what the
   player will notice. If anything visible changed, add before and after pictures
   or a short film.
5. The checks have to pass. The maintainer (@MadsAndersens) reviews every change and is the
   only one who merges, tags versions and publishes releases.
6. Players get it with the next release: then the maintainer merges `main` into `production`,
   the branch all releases are made from.

It is a hobby project, so a review can take some time.

## Build and test

You need CMake 3.16, a C++17 compiler (GCC and Clang are used) and Git. macOS and Linux
are set up in the [README](README.md#build-it-yourself). On Windows, work in WSL2 with
the Linux steps; building with Visual Studio has not been tried.

Clone your fork with `git clone --filter=blob:none <address>`: about 170 MB instead of 700, because Git then fetches
old versions of the big files only when you ask for them. The checked-out files take about 200 MB more.

```bash
# Engine and its tests. "fly" measures time, so it runs by itself. About 5 minutes on 4 cores.
cmake -S code -B build-code -DCMAKE_BUILD_TYPE=Release
cmake --build build-code -j
ctest --test-dir build-code --output-on-failure -j4 -E fly
ctest --test-dir build-code --output-on-failure -R fly

# Game and its tests
cmake -S game -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j --target tumbling_game score_test style_test crash_test update_test bench_test menu_test
ctest --test-dir build --output-on-failure
```

Always build Release: debug builds are far too slow. If you touched only `game/`, the
engine tests can be left to the automatic checks.

Fix the cause of a failing test. Do not loosen or skip a test to make it pass;
if you think a test is wrong, say why in the pull request.

## Where to look

| You want to change | Start in |
|---|---|
| How a pass is played, flights, twists, landings | `code/src/skills.cpp`, explained in [code/README.md](code/README.md) |
| A movement | `code/clips/`, one file per skill and per join; most are built by the scripts in [`anim/`](anim/README.md) |
| Freestyle: trampolines, setups, the builder | `code/src/front.cpp`, `course.cpp`, `setup.cpp`; `game/src/builder.cpp`, `bench.cpp`, `equipment.cpp` |
| Keys, timing, what the player sees in a pass | `game/src/controls.cpp`, `game.cpp`, `main.cpp`, `hud.cpp` |
| Menus, lessons, competitions, careers and upgrades, saved progress | `game/src/frontend.cpp`, `lessons.cpp`, `compete.cpp`, `career.cpp`, `save.cpp` |
| Judging | `game/src/score.cpp` |
| Falls | `code/src/ragdoll.cpp` |
| Sounds | `game/src/audio.cpp`, `impacts.cpp`; [recording new ones](#record-track-sounds) |
| Halls, people, light | `game/src/venues.cpp`, `hall.cpp`, `crowd.cpp`, `scene.cpp`, `shaders.cpp` |
| The gymnast's body, hair, clothes | `figure/`, explained in [figure/README.md](figure/README.md); in the game `game/src/wardrobe.cpp` |
| The downloads and the update button | [packaging/README.md](packaging/README.md), `game/src/update.cpp` |

New here? Look for issues marked `good first issue`. Known gaps are listed at the end of [PLAY.md](PLAY.md) and in
[code/README.md](code/README.md#known-limitations).

## Coding practices

**Shape of the code**

- C++17, no new dependencies without asking first. The engine (`code/`) needs nothing but the
  standard library and knows nothing about the game or the figure.
- Make the smallest change that does the job. Leave code you are not changing alone, its layout too:
  there is no automatic formatter on purpose, because it would touch every line.
- Match the file you are in: 4 spaces, `{` on the same line, lines up to about 120 characters.
- Names: `TypesLikeThis`, `functionsAndVariables`, `privateMembers_` with a trailing underscore,
  `kConstants`. Headers start with `#pragma once` and a few lines on what the file is for.
- Include what you use. Code that builds on one compiler by luck fails on another.
- Plain values and standard containers rather than `new` and `delete`.

**Numbers and movement**

- The world is right-handed: X along the track, Y to his left at the start, Z up. Metres, seconds,
  kilograms and radians; degrees only where people read them, converted with `rad()` and `deg()`.
- Say where a number comes from: cite the source, or mark it `[GUESS]`, or `[APPROXIMATION]` when it is
  a shortcut on purpose. Never present a guess as a measurement.
- Nothing jumps. Where two movements meet, position and speed have to fit. Planted feet and hands stay put.
- The same keys at the same times give the same pass. No unseeded randomness and no clock in the engine.

**The game**

- Drawing must not wait for the engine: heavy planning runs in the background (`PassPlanner`).
- Files the game reads go through `platform::gameFile` or `platform::figureFile`, or they will be missing
  from the downloads. Code for one system only belongs in `platform.cpp`.
- Players keep their progress: a new version has to read the save files and replays of older ones.
- When keys, timing windows or scoring change, `PLAY.md` and the lessons change with them.

**Comments and tests**

- Comments say why, in plain English. The code already says what.
- A fix comes with a test that fails without it, when the fault can be tested. The tests are plain
  programs without a framework, in `code/tests/` and `game/tests/`: add to the one that fits.
- Changed how something in a folder works? Update that folder's README in the same pull request.
- Do not edit generated files by hand; [AGENTS.md](AGENTS.md#generated-files-do-not-edit-by-hand) lists them and what makes them.

**Commits**

- One step per commit. The first line says what changed for the reader of the history, such as
  "Landing: he breathes from the moment he stands".

## What you may add

- Your own work.
- Work whose license is compatible with the GPL, version 3.
- Other people's videos, animations, sounds, pictures or anything else, **if you have cleared it with the owner**.
  That means the owner agrees that it is public in this project, and that others may use, change and
  share it under the project's license.
- Names or likenesses of real athletes, if the athlete has agreed to the same.

Add the origin to [ASSETS.md](ASSETS.md#adding-something). For anything you had to clear, write there and in the
pull request who gave permission and for what. Leave out private messages and contact details.
Finding something on the internet or on television is not permission.

By sending a pull request you agree that your contribution is under the
project's [license](LICENSE) (GPL-3.0), and that you have the right to give it.

## Record track sounds

The sounds of feet and hands on the track are cut from a broadcast and are not ours
([ASSETS.md](ASSETS.md#impact-sounds)). If you train on a tumbling track, you can help replace them. A phone is enough.

| Name | What to record |
|---|---|
| `step` | running steps on the way to the round-off |
| `hand` | hands in a round-off or back handspring |
| `feet` | feet after a round-off and in whips |
| `big` | feet back on the track after a double or another big salto |
| `mat` | the last landing, on the end mat |
| `air` | hands and feet on an air track |

- Put the phone close to the track, one or two metres from where the tumbler lands, on something that does not shake with it.
- Record in an empty or quiet hall: no music, no voices, nothing else that can be heard. Several takes of each kind.
- Best is WAV with 48 kHz, without noise reduction or other effects. Check that the loudest hits do not crackle.
- Record it yourself, or [clear it with whoever did](#what-you-may-add). Ask the tumbler and the gym first. Say in the issue that we
  may use it under the GPL, version 3.

Open an issue, attach the recording as a zip file, and say which kinds are in it and on what sort of track. You do not
have to cut it. If you want to: one hit per file, starting right at the hit, 0.2 to 0.6 s long, mono, 16-bit, 48 kHz, named
`step_1.wav`, `step_2.wav` and so on without gaps, in `game/sounds/`. The game picks them up by itself.

## AI tools and coding agents

You may use them, and the rules are the same as for code you typed yourself: you are responsible for
what you send. Read it, run it, play it, and be able to explain it.

- Every agent should follow [AGENTS.md](AGENTS.md). Most tools read it by themselves; Claude Code,
  Gemini CLI and Aider are pointed to it by `CLAUDE.md`, `GEMINI.md` and `.aider.conf.yml`. If yours does
  not, tell it to read the file first. Rules for one tool only do not belong in the repository.
- Say in the pull request which tool you used.
- Do not let an agent open pull requests or issues, or answer reviews, without you reading them first.
  Pull requests nobody has read or run are closed.

## Conduct

Be friendly and stick to the matter. The maintainer may remove comments and
block people who are abusive or harass others.
