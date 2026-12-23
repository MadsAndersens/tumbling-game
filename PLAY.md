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
| Run-up | Space | round-off at the next step that fits (no press: two more steps, then he goes anyway) |
| Whips | nothing | whips run by themselves and build speed |
| Before a landing | Space | take off into a salto from that landing |
| | Space + Up | back handspring instead |
| In the salto | nothing | layout: he opens and kills the rotation (a single) |
| | hold Left | tuck: he keeps turning; let go = kick-out. Single if let go early, double at about 0.6-0.75 s, triple at about 1.0 s (needs 5 whips, or straight out of a clean double) |
| | hold Up | tight straight with a slight arch: more rotation, double layout at about 0.85-0.95 s (needs 3 whips) |
| | hold Left + Down | pike (held long: double back pike) |
| | hold Shift | twist (on a layout: half / full / double by how long; on top of a tuck or tight double: full-in, full-out, full-full, Miller) |
| | KICK OUT cue | let go then: mid-track he lands a little over-rotated and keeps his speed into the whips; on the end mat he lands square |
| Any time | A | assist Coach / Elite (twist rounding) |
| | P / T / C / M / R / H / Esc | replay at 0.35x / slow motion / camera / sound off and on / back to ready / help / quit |
| | F1-F8 | demo passes |

Kick-out: on the beat = clean (best speed after). Too early = short: a high,
wobbly whip and less speed. Too late = over: a forced back handspring. Only right
between two counts is it a fall. The counter top right shows the somersaults
so far and what he lands if you let go now (short / over, red "fall"). The pass ends on the landing mat, on a half twist or
a fall. (The old pick-at-Space keys with 2/3: TUMBLE_PICK_AT_SPACE=1.)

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
