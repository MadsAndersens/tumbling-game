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

## Controls (single-salto trainer, Mads chose "shape at Space" 2026-12-20)

| Held with Space | Takeoff |
|---|---|
| nothing | back layout |
| Left | back tuck |
| Shift | full twist |
| Ctrl + Left | double back tuck |
| Ctrl + Shift | double full |
| Up | back handspring |
| Down | whip |

In flight: hold Left = tuck (release opens), Left+Down within 60 ms = pike,
hold Shift = twist (release unwraps), Down = open.

| Key | |
|---|---|
| A | assist: **Coach** (default; the autopilot times the opening and the landing) / **Elite** (you time the opening) |
| 1-8 | demo: back tuck, layout, full twist, double full, double back, handspring+layout, whip+layout, round-off pass |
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
# scripted live run: takeoff keys + "time:key:down" events in sim seconds
./build/tumbling_game --live --takeoff left --script "0.9:left:0" --shots out/
# options: --cam 0-4 (4 = judges end-on), --slow 0.35, --from/--to t, --no-hud, --elite, --fps 0 = simulate only
```

## What is drawn

* **Arena**: dark stands with a dim crowd, LED boards, overhead lighting aimed
  at the track (key light with soft shadow map, fill, rim, hemisphere ambient),
  distance haze, broadcast depth of field, ACES tone mapping, 4x MSAA.
* **Rod floor track**: FIG 25 m x 2 m plus 10 m run-up, top at z = 0, 0.3 m
  platform, lane lines 1.5 m apart, 1.2 m panels. The surface dips under the
  feet by the sim's contact depth, spread over ~0.65 m (rods spread the load).
* **Landing mat**: FIG 6 x 3 x 0.3 m with the 4 x 2 m landing zone marked. The
  foam dishes locally under the feet by the sim's compression (10-19 cm), so
  feet never visibly sink through. Its edge is placed right behind the heel at
  the final takeoff contact (computed by a quick pre-run of the contact phase).
* **Gymnast**: `gymnast.glb` (MakeHuman-based mesh, singlet, shorts, hair),
  24 bones from `tumble_figure::skinMatrices`. Skin has wrapped diffuse with a
  red subsurface tint; kit has a fabric sheen. Recorded at 240 Hz and drawn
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
* **HUD**: takeoff, phase, held shape, assist level; after landing the
  element is named from the measured somersault and twist (e.g. 0.97 som,
  0.00 twist, tucked = "Back tuck").

## Interim limits (engine work in progress, see the physics thread)

* **Single saltos only.** The engine fixes the pass at construction and can't
  chain past the back handspring yet, so free-play 8-element passes aren't
  possible. `LiveRun` will become a pass runner once the engine gets a
  runtime `chooseNext()` and `input()` outside flight.
* **Passes that start with a round-off get an animated run-up** (`src/leadin.cpp`):
  stand, sprint (stride and arm swing scale with speed), hurdle with arms
  swinging overhead, left-leg lunge, then a 0.25 s joint-space blend into the
  engine's round-off start pose, arriving with its start velocity (5 m/s).
  This part is animation, not physics. Single-salto attempts still start
  just before the takeoff touchdown, (the engine's
  behind a short fade.
* **Adaptive look-ahead is off** in live play (1-3 s of CPU per contact). Demos
  (1-8) are simulated with it in the background, then played back.
* With **Elite** assist almost every landing fails (bounces off or sits down):
  the engine's landing only holds a narrow band of touchdown states.
* Unwrap and pike drive the motor program directly from the game, because the
  engine has no `Input::Unwrap`/`Input::Pike` yet.
* Status per skill (Coach, engine snapshot 2026-12-20 19:55): back tuck,
  back layout, full twist, double back land; double full lands only in the
  demo (adaptive on); handspring + layout and whip + layout bounce on landing.

## Files

```
src/main.cpp         window, input, states (idle/live/result/demo/replay), cameras, HUD, capture
src/game.*           LiveRun (player-driven sim), DemoRun (background autopilot pass), timeline, element names
src/scene.*          renderer: arena, track, mat, figure, shadows, post-processing
src/figure_mesh.*    glb loader (cgltf), converts the glb's Y-up back to the physics Z-up frame
src/hud.*            2D overlay (stb_easy_font)
src/gfx.*            math and GL helpers
```
