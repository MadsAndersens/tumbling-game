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
| Run-up | Space | ask for the round-off (he does it at the next step that fits; keys held with it pick the skill after it, nothing = whip). No press: two more steps, then the round-off anyway |
| Each landing | Space + Down | whip |
| | Space + Up | back handspring |
| | Space | back layout (straight) |
| | Space + Left | back tuck |
| | Space + Left + Down | back pike |
| | Space + Shift | full twist (keep Shift held for a double full) |
| | Space + 2 (or Ctrl) | double layout |
| | Space + 2 + Left | double back tuck |
| | Space + 2 + Shift | full-full (straight) |
| | Space + 2 + Left + Shift | full-full (tuck) |
| | Space + 3 | triple back tuck |
| | Space + 3 + Shift | Miller (double straight, three twists) |
| In the air (doubles) | hold Shift | after Space+2 (straight) or 2+Left (tuck): let go early = one twist (full-in), hold = full-full, hold long in a high flight = Miller (straight). Shift pressed late in the air = full-out |
| In the air | hold Shift | twist on a straight salto; let go and he opens on the next turn (counter top right shows what letting go gives). Coach rounds a 1 1/2 up to the double full; a quick tap from a layout is a half twist, which ends the pass |
| Any time | A | assist: Coach (default: a released twist is rounded to whole turns) / Elite (no rounding) |
| | P / T / C / R / H / Esc | replay at 0.35x / slow motion 0.4x / camera (5 views) / back to ready / help / quit |
| | F1-F8 | demo passes |

Timing: press Space as the feet come down (Perfect: up to 0.10 s before to
about 0.02 s after the touchdown; a little later is Good, then Late: a late salto
over-rotates, with little speed it comes up short). Perfect whips add speed, a late or missed press
gives a weak whip (shown as Late / Missed) and costs speed. A big skill
pressed too late is not lost: the weak whip goes first and the skill is
taken at the next landing ("Late: Double layout next"), unless that
landing is the mat ("No room for ..."). Speed in decides
how high the next big skill goes. The pass goes on until the landing mat,
also after a salto (no press = a weak whip, until about two whips before the
mat, where he comes in to stand); a half twist (he lands facing forward) or
a fall also ends it.

## What works (checked headless on Linux, built on macOS in CI)

- Run-up, round-off, whips and handsprings from the video clips.
- Decide at each landing: Space in the air picks the skill that takes off
  from the coming landing (press as the feet come down).
- Any skill after any skill: all 272 pairs of the 17 elements (each into
  each, then a whip and a layout) stick in a scripted Perfect run. Out of the
  round-off a triple, Miller or straight full-full only sticks when well
  timed; otherwise he comes up short (too little speed, as in real life).
- Big skills mid-pass and at the end: double layout, triple back, full-full
  (straight and tuck), Miller, double back, also straight out of the round-off.
- A fall plays out (hands, then he sits down) before the result shows.
- Speed builds with good whips and drops after big skills; an early miss in a
  double layout comes down short into a higher whip, a late one over-rotates
  into a handspring.
- Hold-to-twist on straight saltos (half, full, double full), with the counter
  and a tick per half turn; doubles and the Miller take their twist from Space.
- On screen: element strip, speed with the gain or loss per takeoff, distance
  to the landing mat, result panel; also in replays and videos.

## Known not working yet

- A final salto after 5 whips lands on the track about 2 m before the mat
  (the pass ends there, stuck); 6 whips reach the mat.
- A badly timed last takeoff at high speed can bounce on the mat.
- Not tested on a real graphics card or with live keyboard play by a person
  yet (all checks are scripted and rendered headless); the new figure, the
  lighting change and the sound have only run on the build machine.
