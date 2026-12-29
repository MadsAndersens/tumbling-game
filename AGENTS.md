# Instructions for coding agents

Read this before you change anything, and the coding practices in
[CONTRIBUTING.md](CONTRIBUTING.md#coding-practices) before you write code. They apply to you too.

## The project

A power tumbling game in C++17. The player controls a tumbler through a pass. It
should look like real tumbling and feel under control. When the two pull apart,
ask; do not decide it yourself.

| Path | What it is |
|---|---|
| `code/` | Engine library `tumble`. No dependencies and no graphics. `src/skills.cpp` holds `PassController`, which plays a pass |
| `code/clips/` | The movements, one text file per skill and per join |
| `game/` | The app: OpenGL 3.3 and GLFW. `src/main.cpp` window and input, `src/game.*` the live pass, `src/scene.*` rendering |
| `figure/` | The 3D gymnast; Python scripts build `out/gymnast.glb` |
| `anim/`, `clips/` | Python scripts that build the skill clips (`clips/*.json`) from video measurements in `anim/data/`, and tools that check them. `python3 anim/rebuild.py` remakes every clip and compares it with the published one |
| `packaging/` | Makes the downloads for Windows, Mac and Linux |
| `docs/` | `MAINTAINING.md`: releases and settings, for the maintainer |

Each folder's `README.md` explains it in depth. Read the one for the folder you work in.

## Build and test

Run from the repository root. Always build Release: the tests are timed, and
debug builds are far too slow.

```bash
cmake -S code -B build-code -DCMAKE_BUILD_TYPE=Release
cmake --build build-code -j
ctest --test-dir build-code --output-on-failure -j4 -E fly   # physics, freeplay, play, athlete, airtrack, setup, course
ctest --test-dir build-code --output-on-failure -R fly       # measures time: run it alone

cmake -S game -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j --target tumbling_game score_test style_test crash_test update_test bench_test roam_test menu_test
ctest --test-dir build --output-on-failure                   # score, style, crash, update, bench, roam, menu
```

The engine tests take about 5 minutes. While you work, run the one that covers your change;
run all of them once before the pull request.

Run one test with `ctest --test-dir build-code -R physics --output-on-failure`.

To see the game without a screen (Linux, needs `xvfb`):

```bash
mkdir -p /tmp/shots
xvfb-run -a ./build/tumbling_game --live --free --seq "whip,whip,layout" --fps 25 --size 960x540 --shots /tmp/shots
```

If you changed anything visible, look at the frames. Passing tests do not show
that a movement looks right.

## Generated files: do not edit by hand

| File | Made by |
|---|---|
| `code/src/default_clips.inc` | `python3 tools/clips2inc.py` in `code/`, from `clips/*.clip` |
| `code/src/round_off_motion.inc`, `game/src/run_up_motion.inc`, `game/src/run_stride_motion.inc` | `code/tools/clip2inc.py`, from a clip in JSON |
| `game/src/gait_motion.inc` | `game/tools/make_gait.py`, from motion capture that is downloaded first |
| `code/src/tuned_params.inc` | `code/tools/apply_tuned.py` |
| `figure/out/gymnast.glb` and `figure/out/shoulder_correction.bin` | `figure/tools/make_all.sh`. The two belong together: always commit both |
| `figure/out/looks/*` | `figure/tools/make_looks.sh` |
| `game/assets/hall/*.jpg` | the `make_*_textures.py` scripts in `game/tools/` |

A changed `.clip` file has no effect until `clips2inc.py` has run and the engine is rebuilt.

## Rules

- Make the smallest change that solves the task. No drive-by refactoring or reformatting.
- No new dependencies without the maintainer's yes.
- `code/` must not depend on `game/` or `figure/`.
- Never delete, skip or loosen a test to get it to pass.
- Never make up a measurement. Cite the source in the code, or mark the value `[GUESS]`.
- No joint may jump between two frames. Where two movements meet, both position and speed have to fit.
- Changes to keys, timing windows or scoring change the game for every player: get a yes in an issue first,
  then update `PLAY.md` and the lessons in `game/src/lessons.cpp` too.
- Update the README of the folder when you change how something in it works.

## Never commit

- Other people's video, animations, pictures, sound or other files, unless their license is compatible with the GPL, version 3, or
  the owner has agreed as [CONTRIBUTING.md](CONTRIBUTING.md#what-you-may-add) says. The person you work for has to tell you who gave
  permission and for what; never assume it. New assets need a row in `ASSETS.md`.
- Names or likenesses of real athletes, without that athlete's own permission.
- Secrets, email addresses, paths from someone's computer, or links to private chats and sessions.
- Build folders, rendered frames or replays.

## Git

- Branch from `main`, one topic per branch, and open a pull request against `main` with the template filled in.
- `production` holds what players have; releases are made only from it. Only `main` or an urgent `hotfix/` branch goes into
  it, when the maintainer says so ([docs/MAINTAINING.md](docs/MAINTAINING.md)).
- Never push to `main` or `production`, force-push a branch others use, approve or merge a pull request, push a tag, publish
  a release, or change the repository's settings, even if your account could. Only the maintainer,
  @MadsAndersens, does that.
- Show the person you work for the change before you open a pull request or issue or answer a review.
- State in the pull request what you ran and what you did not. Do not claim a check you did not make.
