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
gives a weak whip (shown as Late / Missed) and costs speed. A big skill
pressed too late is not lost: the weak whip goes first and the skill is
taken at the next landing ("Late: Double layout next"). Speed in decides
how high the next big skill goes. The pass goes on until the landing mat;
a half twist (he lands facing forward) or a fall also ends it.

## What works (checked headless on Linux, built on macOS in CI)

- Run-up, round-off, whips and handsprings from the video clips.
- Decide at each landing: Space in the air picks the skill that takes off
  from the coming landing (press as the feet come down).
- Any skill after any skill: all 156 combinations of the 12 elements (each
  into each, then a whip and a layout) land in a scripted Perfect run, except a
  triple straight out of the round-off, which comes up short (too little
  height, as in real life); some
  single twists mid-pass end on a different amount (see below).
- Big skills mid-pass and at the end: double layout, triple back, full-full
  (straight and tuck), Miller, double back, also straight out of the round-off.
- Speed builds with good whips and drops after big skills; an early miss in a
  double layout comes down short into a higher whip, a late one over-rotates
  into a handspring.
- Hold-to-twist with the counter and sound; Coach rounds to whole turns.
- On screen: element strip, speed with the gain or loss per takeoff, distance
  to the landing mat, result panel; also in replays and videos.

## Known not working yet

- A press just after a salto's landing ends the pass ("Too late: landed");
  press before the feet come down. Engine change asked for.
- Without holding Shift, a double full or full twist mid-pass often ends on
  1 1/2 or 1/2 (named so); half twists land facing forward and the pass ends.
- A badly timed last takeoff at high speed can bounce on the mat.
- After 5 whips the last skill lands just short of the mat (on the track).
- Not tested on a real graphics card or with live keyboard play by a person
  yet (all checks are scripted and rendered headless); the new figure, the
  lighting change and the sound have only run on the build machine.
