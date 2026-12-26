# Contributing

Thanks for helping. The aim is a tumbling game that looks and feels like the
real sport, so a change is judged by how he moves and how it plays, as well as by the code.

## Before you start

- **Bugs:** open an issue with the steps, your system, and the difficulty and
  keys you used. A screenshot or short film helps a lot.
- **Small fixes:** send a pull request straight away.
- **Anything bigger** (new skills, changes to controls, scoring, the look or the
  physics): open an issue first and wait for a yes. These shape the whole game,
  and the maintainer decides on them.

## How a change gets in

1. Fork the repository and make a branch from `main`.
2. Keep to one topic per pull request.
3. Build and run the tests (below).
4. Open a pull request against `main` and fill in the template. Say what the
   player will notice. If anything visible changed, add before and after pictures
   or a short film.
5. The checks have to pass, and the maintainer (@MadsAndersens) reviews and
   merges. Nobody pushes to `main` directly.

It is a hobby project, so a review can take some time.

## Build and test

```bash
# Engine and its tests
cmake -S code -B build-code -DCMAKE_BUILD_TYPE=Release
cmake --build build-code -j
ctest --test-dir build-code --output-on-failure

# Game and its tests
cmake -S game -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j --target tumbling_game score_test style_test update_test
ctest --test-dir build --output-on-failure
```

Fix the cause of a failing test. Do not loosen or skip a test to make it pass;
if you think a test is wrong, say why in the pull request.

## Style

- C++17, and no new dependencies without asking first.
- Match the code around you. Comments say why, and units go with numbers.
- Mark values that are not from a source with `[GUESS]`, and cite the source of those that are.
- Do not edit generated files by hand; [AGENTS.md](AGENTS.md) lists them and what makes them.

## What you may add

Only your own work, or work whose license is compatible with the GPL, version 3. Add its
origin to [ASSETS.md](ASSETS.md). No broadcast video, pictures or sound, and no
names or likenesses of real athletes.

By sending a pull request you agree that your contribution is under the
project's [license](LICENSE) (GPL-3.0), and that you have the right to give it.

## AI tools

You may use them. You are responsible for what you send: read it, run it and be
able to explain it. Point your agent to [AGENTS.md](AGENTS.md), and say in the
pull request that you used one.

## Conduct

Be friendly and stick to the matter. The maintainer may remove comments and
block people who are abusive or harass others.
