# Power tumbling: 3D game front end

A real-time C++/OpenGL 3.3 window app. The tumbler is the physics engine in
`../code` (16-segment multibody sim), drawn with the skinned figure from
`../figure` (one bone per physics segment, set every frame, no animation
clips). Nothing in `code/` or `figure/` is modified: the game links them.

## Build and run

Needs CMake 3.16+, a C++17 compiler and OpenGL 3.3. GLFW is used from the
system if found, otherwise fetched from GitHub. GLAD, cgltf and stb are
vendored in `third_party/`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/tumbling_game
```

### macOS (Apple Silicon or Intel)

```bash
xcode-select --install            # compiler, once
brew install cmake glfw           # glfw optional: CMake fetches it if missing
cd tumbling-game/game
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/tumbling_game
```

macOS supports OpenGL up to 4.1 core, enough for the 3.3 core context used
here (it asks for a forward-compatible context, which macOS requires). OpenGL
is deprecated on macOS but still works; the deprecation warnings are harmless.
On a Retina screen the framebuffer is sized in pixels, so the HUD scales with it.

### Linux

`sudo apt install cmake libglfw3-dev libgl1-mesa-dev` then the same commands.
Install `libglfw3-dev`: CMake then uses the system GLFW. Without it CMake
builds GLFW from source (X11 only), which needs the X11 headers:
`sudo apt install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev`.

The figure mesh path is baked in at configure time (`../figure/out/gymnast.glb`).
Override the engine/figure locations with `-DTUMBLE_CODE_DIR=... -DTUMBLE_FIGURE_DIR=...`.
Always build Release: the physics is ~10x slower in Debug.

## Controls (Mads chose "shape at Space" 2026-12-20)

Space starts a pass: animated run-up, round-off, back handspring, then the
salto picked by the keys held with Space (all simulated live from the
round-off hand contact on).

| Held with Space | Salto |
|---|---|
| nothing | back layout |
| Left | back tuck |
| Shift | full twist |
| Ctrl + Left | double back tuck |
| Ctrl + Shift | double full |

In the salto's flight: hold Left = tuck (release opens), Left+Down within
60 ms = pike, hold Shift = twist (release unwraps), Down = open (in a layout:
hand the spotting and landing to the autopilot from that moment).

**Free play** (8 elements, Space in each element picks the next; Up =
handspring, Down = whip, no Space = land) is built and switches on by itself
when the engine gets `PassController::chooseNext` (CMake checks for it,
`TUMBLE_HAS_CHOOSE_NEXT`). Until then the pass is the fixed round-off,
handspring, salto above.

**Timing (free play, v1).** Space for each element is graded by how long
before the touchdown that starts it was pressed: **Perfect** 0.12-0.28 s
(calling the next skill as the feet come down), **Good** up to 0.5 s,
**Early** before that, **Late** under 0.12 s (engine 41f6bcb falls then; the
physics thread is asked to make a late choice safe). The grade shows next to
each done element in the strip and in the result ("Timing N / M", 2 per
Perfect, 1 per Good). Planned with the physics thread: the grade becomes
override `punch` (1 / 0.5 / 0) so good timing gives a slightly stronger
contact within physical limits, and a twist assist snaps the twist to the
nearest half or full turn in Coach.

| Key | |
|---|---|
| A | assist: **Coach** (default; the autopilot times the opening and the landing) / **Elite** (you time the opening) |
| 1-8 | demo: round-off + handspring + {layout, tuck, full twist, double back, double full}, handspring + layout, back tuck, double back |
| P | replay the last attempt at 0.35x |
| T | slow motion 0.4x for live play |
| C | camera: broadcast side, three-quarter, low, down the track, judges (end-on from behind the landing mat) |
| R | reset, H help, F12 screenshot, Esc quit |

Key presses are applied at their exact time inside the 0.4 ms physics step,
not at the next frame. If the physics can't keep up (slow CPU), time slows
down instead of jumping.

## Headless capture (visual checks)

```bash
# demo pass, 30 fps PNG frames (works under Xvfb)
./build/tumbling_game --demo "double_back_tuck" --shots out/ --fps 30 --size 1280x720
# scripted live pass: salto keys held at Space + "time:key:down" events in sim
# seconds (0 = round-off hand contact; the salto leaves the floor at ~1.25 s)
./build/tumbling_game --live --elite --takeoff left --script "1.26:left:1,1.55:left:0" --shots out/
# free play (once the engine has chooseNext): "t:space+left:1" = Space with Left held
./build/tumbling_game --live --free --takeoff up --script "0.6:space+left:1" --shots out/
# options: --cam 0-4 (4 = judges end-on), --slow 0.35, --from/--to t, --no-hud, --elite,
#          --no-plan (live pass without the planned technique), --fps 0 = simulate only
```

## What is drawn

* **Arena**: lit stands with a crowd, LED boards, overhead lighting aimed
  at the track (key light with soft shadow map, fill, strong rim, hemisphere ambient),
  distance haze, broadcast depth of field, ACES tone mapping, 4x MSAA.
* **Rod floor track**: FIG 25 m x 2 m plus 10 m run-up, top at z = 0, 0.3 m
  platform, lane lines 1.5 m apart, 1.2 m panels. The surface dips under the
  feet by the sim's contact depth, spread over ~0.65 m (rods spread the load).
* **Landing mat**: FIG 6 x 3 x 0.3 m with the 4 x 2 m landing zone marked. The
  cover dishes around the feet (~0.55 m beyond them) by the engine's mat
  surface depression (`xstate().sMat`, up to ~5 cm on a double back), with a
  local dent under each sole point, and shallow creases radiate from the
  feet in the bowl. Its edge is placed right behind the heel at the final
  takeoff contact. In free play it is fixed at the end of a 25 m track.
* **Gymnast**: `gymnast.glb` (MakeHuman-based mesh, singlet, shorts, hair),
  24 bones from `tumble_figure::skinMatrices`. glTF textures are used when
  present (baseColor sRGB, normal map +Y, ORM with R=AO G=roughness, alphaMode
  MASK for the hairline, doubleSided kit); missing textures fall back to the
  material factors. Skin has wrapped diffuse with a red subsurface tint whose
  strength follows the body texture's alpha (thinness), plus light through
  ears and fingers from behind; kit has a fabric sheen.
  `TUMBLE_FIGURE_GLB=path` loads another figure (e.g. `figure/out_next`).
* **Run-up and hurdle** (`leadin.cpp`, visual only): a planned sprint gait.
  Footfalls are planned back from the hurdle and the round-off lunge and the
  legs are solved by two-link IK, so stance feet stay planted and never sink.
  Explosive start, forward lean, knee drive, arm drive from the shoulder;
  long low hurdle with the arms swinging from behind to overhead.
* **Standing**: before and after a pass the athlete breathes (deeper after
  the pass), the head drifts, and after the salute the arms come down to the
  sides. Upper body only; feet stay put. `TUMBLE_NO_LIFE=1` turns it off.
* **Cameras**: height follows slowly so views don't nod on landings; the
  judges view is a fixed tripod with a slow zoom. Recorded at 240 Hz and drawn
  with slerped segment rotations, so playback at any speed is smooth.
* **Skinning**: dual-quaternion (DQS). Each bone's dual quaternion is
  flipped on the CPU to agree with its parent along the helper chain (thorax ->
  shoulder helper -> upper arm -> elbow helper -> forearm, likewise for the
  legs), so the shader blends without a per-vertex sign test; the glb only
  blends chain neighbours (< 90 deg apart). Compared with linear blend it
  keeps the shoulder and singlet full with the arms overhead and the hips and
  knees full in the tuck: `shots/skinning_dqs_vs_lbs.png` (left DQS, right
  LBS). `TUMBLE_DQ=0,0` switches back to linear blend (body,clothes shares).
* **Landing verdict**: besides the engine's crash checks, the game calls it a
  fall when the pass ends with the hips below 0.45 m or the trunk more than
  55 deg from vertical (the engine can report a landing that later tips over).
* **HUD**: pass, phase, held shape, assist level and the element strip
  (done white, current yellow, chosen next cyan); after landing each element
  is named from the measured somersault and twist (e.g. 0.97 som, 0.00 twist,
  tucked = "Back tuck"). Free play adds "Short pass: N of 8 elements" and
  "landed on the track, not the mat".

## Interim limits (engine work in progress, see the physics thread)

* **Fixed 3-element pass** until the engine's runtime `chooseNext()` lands;
  the free-play layer is ready for it (see Controls).
* **Planned technique**: the double back and double full only land with the
  engine's adaptive look-ahead at the round-off and handspring contacts,
  which costs ~10-15 s of CPU per pass. `PassPlanner` runs it for the five
  live passes in a background thread at startup (Idle shows "planning
  passes n/5"); a live pass then replays the adapted technique (`params()`)
  with adaptive off, which is deterministic and real time. Before a pass is
  planned, layout, tuck and full twist still land; the doubles may not.
  Drop this when the engine's non-adaptive transitions land.
* **Run-up** (`src/leadin.cpp`): stand, sprint, hurdle, lunge, then a 0.25 s
  blend into the engine's round-off start pose at its start velocity
  (5 m/s). Animation, not physics.
* **Elite** works on the passes with tight timing windows, e.g. tuck from
  takeoff (~1.25 s) to ~1.55 s, layout Down at 1.5-1.7 s, full twist release
  Shift by ~1.35 s; later openings sit down or bounce.
* Unwrap and pike drive the motor program directly from the game, because the
  engine has no `Input::Unwrap`/`Input::Pike` yet.
* Status (engine 383f6ad, 2026-12-22): all five round-off passes stand up in
  demo and in live Coach play (planned). In the round-off pass the engine's
  "double full" only twists ~1.03 times. Standalone full twist and double
  full fail in the engine's own CLI too, so the demos are passes now.
  Handspring/whip links (BHS-BHS, whip) crash; physics is retuning them.

## Motion capture credit

The run-up (src/leadin.cpp) takes its cadence, contact time, forefoot strike,
swing-foot path and arm swing from one stride of the CMU Graphics Lab Motion
Capture Database, subject 143 trial 01 (sprint, about 6.5 m/s),
http://mocap.cs.cmu.edu. The database was created with funding from NSF
EIA-0196217. CMU allows the data to be used in products (not resold as raw
data). The stride is baked into src/sprint_cycle.inc (64 samples per channel),
scaled to our leg length and blended down at low speed.

## Files

```
src/main.cpp         window, input, states (idle/live/result/demo/replay), cameras, HUD, capture
src/game.*           LiveRun (player-driven pass, free play), PassPlanner, DemoRun, timeline, element names
src/leadin.*         animated run-up into the round-off
src/scene.*          renderer: arena, track, mat, figure, shadows, post-processing
src/figure_mesh.*    glb loader (cgltf), converts the glb's Y-up back to the physics Z-up frame
src/hud.*            2D overlay (stb_easy_font)
src/gfx.*            math and GL helpers
```
