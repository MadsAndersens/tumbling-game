# Play the power tumbling MVP

## Start it on a Mac

Once (if not done before): `xcode-select --install` and `brew install cmake`.

```bash
cd tumbling-game                       # your clone
git fetch origin
git checkout claude/twist-hold         # the playable build (main has not been updated yet)
git pull
cmake -S game -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/tumbling_game
```

After a later `git pull` the last two build lines are enough. If CMake
complains after a pull, delete `build/` and run the three lines again.

## Keys

| When | Keys | What happens |
|---|---|---|
| Ready | Space | start the run-up |
| Run-up | Space | ask for the round-off (he does it at the next step that fits) |
| Each landing | Space + Down | whip |
| | Space + Up | back handspring |
| | Space | back layout (straight) |
| | Space + Left | back tuck |
| | Space + Shift | twisting salto (hold Shift in the air for the amount) |
| | Space + 2 (or Ctrl) | double layout |
| | Space + 2 + Left | double back tuck |
| | Space + 2 + Shift | full-full (straight) |
| | Space + 2 + Left + Shift | full-full (tuck) |
| | Space + 3 | triple back tuck |
| | Space + 3 + Shift | Miller (double straight, three twists) |
| In the air | hold Shift | twist; let go and he finishes the turn he is in (counter top right, a tick per half turn) |
| | hold Left | tuck; let go to open (Elite) |
| Any time | A | assist: Coach (default) / Elite |
| | P / T / C / R / H | replay slow / slow motion / camera / reset / help |
| | F1-F8 | demo passes |

Timing: press Space as the feet come down (Perfect: about 0.08 s before to
0.07 s after the touchdown). Perfect whips add speed, a late or missed press
gives a weak whip (shown as Late / Missed) and costs speed. Speed in decides
how high the next big skill goes. The pass goes on until the landing mat;
a half twist (he lands facing forward) or a fall also ends it.

## What works (checked headless on Linux, built on macOS in CI)

- Run-up, round-off, whips and handsprings from the video clips.
- Any skill after any skill: 151 of 156 combinations of the 12 elements
  land (see `game` notes in project files, combo_matrix_58a717a.md).
- Big skills mid-pass and at the end: double layout, triple back, full-full,
  Miller, double back, also straight out of the round-off.
- Speed builds with good whips and drops after big skills.
- Hold-to-twist with the counter and sound; Coach rounds to whole turns.

## Known not working yet

- A Miller followed directly by another big skill falls.
- A double full without holding Shift often ends on 1 1/2 (named so).
- Half twists land facing forward and usually bounce (pass ends there).
- A badly timed last takeoff at high speed can bounce on the mat.
- Not tested on a real graphics card or with live keyboard play by a person
  yet (all checks are scripted and rendered headless); the new figure and
  the sound have only run on the build machine.
