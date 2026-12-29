# Power tumbling: 3D game front end

A real-time C++/OpenGL 3.3 window app. The tumbler is the physics engine in
`../code` (16-segment multibody sim), drawn with the skinned figure from
`../figure` (one bone per physics segment, set every frame, no animation
clips). Nothing in `code/` or `figure/` is modified: the game links them.

## Build and run

Needs CMake 3.16+, a C++17 compiler and OpenGL 3.3. GLFW is used from the
system if found, otherwise fetched from GitHub. GLAD, cgltf, stb, miniaudio and Monocypher are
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

In a build from source the paths of the game's files are baked in at configure time; a download finds them next to
its program (`platform.*`).
Override the engine/figure locations with `-DTUMBLE_CODE_DIR=... -DTUMBLE_FIGURE_DIR=...`.
Always build Release: the physics is ~10x slower in Debug.

## Controls

The player's keys are in [PLAY.md](../PLAY.md). How they reach the engine:

- Space in the run-up asks for the round-off, which comes at the next left step that leads into it; without it
  he takes two more steps and goes. From the round-off's landing on everything is simulated live.
- The keys are the player's own (`controls.*`, Settings > Controls, saved as `keys` lines in progress.txt).
  `main.cpp` asks `controls::is` and `held(Act)`, never a GLFW key, for anything a player can change; texts
  written with the default key names go through `controls::text`. A key the player gave away does nothing.
- Whips fill in by themselves. Space takes off into a salto (`SkillId::Salto`) from the coming landing, with Down a
  handspring (`chooseFly`). The handspring key (minus) sends `Key::Handspring`: a handspring from the coming landing.
- In the salto Left, Up and Left + Down are shapes (`PassController::hold`, sent on every change) and Shift is the
  twist (`Input::TwistHold`, `TwistRelease`). The engine decides what it becomes and names it (`air()`).
- Key presses are applied at their exact time inside the 0.4 ms physics step, not at the next frame. After a pause
  the pass is told which keys are down by then (`keysAfterPause`). If the physics can't keep up, time slows down
  instead of jumping.
- A pass is eight skills, five on the air track (`LiveRun::skills`). It ends there, on the mat, on a half twist or a fall.

**Impact sounds**: every foot, hand or body touchdown plays a recorded hit
(`src/impacts.*` decides which and how loud, from the contact forces and the
speed he comes down with). Kinds: step (run-up, louder with speed), hand
(round-off, handspring), feet (round-off and whips), big (feet back on the
track after a big salto), mat. The WAV files in `sounds/` are cut from the 2025
World Championships men's team final by `tools/cut_hits.py`, which lists the
video time of each hit; the hall noise and voices are filtered out. They come
from someone else's recording and are not covered by the license (see [ASSETS.md](../ASSETS.md#impact-sounds)); for a kind
without files `thud` in `audio.cpp` makes the sounds. More takes of a kind (`feet_5.wav`, ... mono 16-bit 48 kHz)
are picked up by themselves. M turns the sound off and on. Captures print each
hit with its time and write it to audio.wav.

**Timing.** Space is graded against the touchdown it is pressed for. On Hard it is Perfect from 0.10 s before the feet
come down; Easy and Medium are wider (`LiveRun::tuning`). The kick-out windows are the engine's (`Params` "level").

| Key | |
|---|---|
| A | difficulty: **Easy** / **Medium** (default) / **Hard** (tight timing, no KICK OUT bar outside the lessons, twists not rounded); `--level 0-2` or `TUMBLE_LEVEL` for one run |
| F1-F5 | demo: round-off + handspring + {layout, tuck, full twist, double back, double full} |
| T | slow motion 0.4x for live play (not in a competition) |
| C | camera: side, follow from behind (angled), follow straight behind, follow from ahead (angled), low, judges (end-on from behind the landing mat) |
| Z, mouse wheel | zoom: Z steps normal, wide, close |
| R | back to the start (not in a competition pass), H help, F12 picture into the progress folder, Esc pause |

## Menus, lessons, scoring, replays

`frontend.*` holds every screen outside the pass and is told by `main.cpp` when
a pass is over; `score.*` judges it, `lessons.*` has the lessons and their cues,
`compete.*` the opponents, `career.*` XP and upgrades, `replay.*` the cuts and cameras, `save.*` the files,
`update.*` new versions (how: "Updates" in [packaging/README.md](../packaging/README.md)).
Free play and every career have a `save::Book` (records, best passes, lessons) and a folder of their own, with
`progress.txt`, `tumbler.txt` and the replays: free play and the settings in the save folder itself, the careers in
`careers/1`, `careers/2`, ... `Frontend::career_` says which side the player is on. A `progress.txt` without a `career`
line is from before there were several careers: `save::load` makes it the first career and keeps the old file as `progress_before_careers.txt`.
Lettering: Barlow (SIL Open Font License, `fonts/OFL.txt`).

Checks:

```bash
cmake --build build --target score_test && build/score_test    # difficulty against the published table
build/tumbling_game --bot 0.15       # plays all lessons by following their cues, 0.15 s late: each must read "done"
build/tumbling_game --ui "0.3:down,0.4:down,0.6:enter,1:enter,2:space,p-1.5:space,p1.40:space,p1.45:left:1,p2.12:left:0,16:p" \
    --ui-len 30 --fps 1 --shots out/ # the whole game by script, pictures into out/ (see runUi in main.cpp)
```

Under Linux without a screen put `xvfb-run -a` in front. `TUMBLE_SAVE_DIR` keeps
such runs away from your own progress, `TUMBLE_SEED` fixes the opponents. Run
`--bot` after every change of the engine or the controls.

## Headless capture (visual checks)

```bash
# demo pass, 30 fps PNG frames (works under Xvfb)
./build/tumbling_game --demo "double_back_tuck" --shots out/ --fps 30 --size 1280x720
# scripted live pass: salto keys held at Space + "time:key:down" events in sim
# seconds (0 = round-off hand contact; the salto leaves the floor at ~1.25 s)
./build/tumbling_game --live --elite --takeoff left --script "1.26:left:1,1.55:left:0" --shots out/
# free play as it is played: Space for the round-off, Space for a salto, Left held = a tuck
./build/tumbling_game --live --free --script "-1.5:space:1,1.40:space:1,1.45:left:1,2.08:left:0" --shots out/
# a Space before 0 asks for the round-off ("-1.5:space:1"); at -0.86 or later it
# comes after two extra steps. Without one the script gets the shortest run.
# options: --cam 0-5 (0 side, 1 follow from ahead, 2 low, 3 follow straight behind, 4 judges end-on, 5 follow from behind), --venue 0-3 (see Venues), --zoom 0.75-1.6, --slow 0.35, --from/--to t, --no-hud, --elite,
#          --no-plan (live pass without the planned technique), --fps 0 = simulate only
#          TUMBLE_FRAMING=1 in front: no pictures, reports whether the whole body stays in view
#          --clip FILE (show a tumble-clip/1 JSON, no simulation)
#          --cam-file FILE (camera per time, lines "t ex ey ez ax ay az fovy")
#          --track-file FILE (write "t x y z" of the centre of mass, to build a --cam-file from)
```

## What is drawn

* **Arena**: lit stands with a crowd, LED boards, overhead lighting aimed
  at the track (key light with soft shadow map, fill, strong rim, hemisphere ambient),
  distance haze, broadcast depth of field, ACES tone mapping, 4x MSAA.
* **Rod floor track**: 26 m x 2 m plus 14 m run-up, top at z = 0, 0.3 m
  platform, lane lines 1.5 m apart, 1.2 m panels. The surface dips under the
  feet by the sim's contact depth, spread over ~0.65 m (rods spread the load).
* **Landing mat**: FIG 6 x 3 x 0.3 m with the 4 x 2 m landing zone marked. The
  cover dishes around the feet (~0.55 m beyond them) by the engine's mat
  surface depression (`xstate().sMat`, up to ~5 cm on a double back), with a
  local dent under each sole point, and shallow creases radiate from the
  feet in the bowl. Its edge is placed right behind the heel at the final
  takeoff contact. In free play it starts 24.5 m after the round-off's hands.
* **Gymnast**: `gymnast.glb` (MakeHuman-based mesh, singlet, shorts, hair),
  24 bones from `tumble_figure::skinMatrices`. In a pass his body is the engine's
  `PassController::shown()`: feet pointed until the toes touch. glTF textures are used when
  present (baseColor sRGB, normal map +Y, ORM with R=AO G=roughness, alphaMode
  MASK for the hairline, doubleSided kit); missing textures fall back to the
  material factors. Skin has wrapped diffuse with a red subsurface tint whose
  strength follows the body texture's alpha (thinness), plus light through
  ears and fingers from behind; kit has a fabric sheen.
  `TUMBLE_FIGURE_GLB=path` loads another figure (with the `shoulder_correction.bin` next to it, if any).
  Lycra (kinds 1 and 2 in `kSkinFS`) lies smooth over the belly (no six-pack, Mads) and folds where the body folds: `scene.cpp` measures
  how far the trunk and hips bend and twist each frame (`uFold`, `uHipFold`), the shader draws the ridges. Drawn only.
* **Loose clothes** (`kDrape` in `shaders.cpp`, put in front of every shader that draws him): shorts and tops stand off
  the body, most at the hem, and more on the side they fall or are blown to (`uHang`). How loose each piece is:
  `setDrape` in `scene.cpp` [GUESS]. Leotards and tights stay tight.
* **Face**: he blinks when he is calm and screws up his face with speed. The shapes are the hand's morph targets on
  the head's vertices. `TUMBLE_FACE="blink,effort"` (0 to 1 each) holds one still.
* **Hair** (`src/fur.cpp`): short hair is drawn in thin layers over the scalp, up to 12 on high, 7 on medium, none on low, fewer when he is far off.
  The hair mask says where it grows. Heads with modelled strands and the woman's heads are left alone.
* **Run-up** (`runup.cpp`): one recorded whole-body movement, like the
  round-off (see "The round-off" in `../code/README.md`): shake-out, lean, six
  accelerating steps (0.5 to 1.5 m, up to 6.4 m/s), then the traced last steps,
  hurdle and round-off. Standing feet don't slide and every flight is
  ballistic. `run_up_motion.inc` runs from the start to the last left push-off,
  `run_stride_motion.inc` is the pair of steps added when the round-off is
  asked for late (0.48 s and 3.05 m more). The start stays in place; the hands,
  the pass and the mat move along the track.
  `plantFeet` then sets the feet: one on the floor keeps its place and direction (the film is too coarse to
  show how a foot is turned), and every step lands under him. Only the legs change.
* **Standing**: before and after a pass the athlete breathes (deeper after
  the pass), the head drifts, and after the salute the arms come down to the
  sides. Upper body only; feet stay put. `TUMBLE_NO_LIFE=1` turns it off.
* **Cameras** (`CameraRig` in main.cpp): the three follow cameras run along with him,
  closer in the run-up, and draw back at the round-off so that whole saltos fit. Camera and
  zoom are remembered. In all views the height follows slowly so views don't nod on landings; the
  judges view is a fixed tripod with a slow zoom. Recorded at 240 Hz and drawn
  with slerped segment rotations, so playback at any speed is smooth.
* **Shoulder correction** (`src/shoulder_fix.cpp`): if `shoulder_correction.bin` lies next to
  the glb, the skin and singlet round each shoulder get offsets that depend on the arm's
  rotation, so the armpit doesn't fold into a shelf with the arms overhead. The shape comes
  from Blender (relaxed skin over 180 poses). The file belongs to one glb and must be made
  again when the figure's mesh or weights change; another vertex count is refused, and the
  game then runs without it. The blend side of the shoulder helper is judged from an arm held
  forward, so the skin no longer jumps when the arm passes vertical.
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
* **Crashes**: from the touchdown of a fall on, the drawn body is a ragdoll
  (`LiveRun::crash`, `Ragdoll` in `../code`), in replays too. The engine's own
  fall runs on unseen for the report and the score. `TUMBLE_NO_RAGDOLL=1`
  shows that one instead. `build/crash_test` flies 60 passes and 240
  over freestyle setups, and checks the falls among them; with any argument it prints each one and its keys for `--script`.
* **HUD**: pass, phase, difficulty and the element strip
  (done white, current yellow, chosen next cyan); after landing each element
  is named from the measured somersault and twist (e.g. 0.97 som, 0.00 twist,
  tucked = "Back tuck"). Free play adds "Short pass: N of 8 elements" and
  "landed on the track, not the mat".

## Where the run-up comes from

The last three steps, the hurdle and the round-off are traced from the same
broadcast footage as the engine's round-off, with the same open question about
rights (see `../code/README.md`). The start and the steps before were solved to
join them: step lengths and rhythm follow end-on footage of World Championships
run-ups, and the leg and arm movement follows the traced steps. The older run
built from the CMU motion capture database is gone.

To a trampoline (`makeRunToBed`) he runs as many steps as the run-up of the setup has room for: at one left
toe-off, where the traced pieces have him in the same pose three times, pairs of steps are put in (`longRunUp`), at
about 6.4 m/s. `runTall` then straightens his trunk once he is up to speed and swings both arms up in the last
step, as in the broadcast of the Face Off League final 2025 (seen from the side, judged by eye). Hips, legs and the
speed onto the bed stay as they were. How fast they run there was not measured.

## XP and upgrades

`career.*` has the rules without any drawing: prices, what a pass, a place and a
lesson pay, and the five qualities. Their steps (0 to 10) become a
`tumble::Athlete` (0 to 1 each), which `LiveRun::freePlay` hands to the engine when the pass
starts; the engine decides what it does to the pass. 1 everywhere is the tumbler as
he is without a career, and lessons, demos, scripts and the title pass use that. Only `style`
never reaches the physics: `score.cpp` takes it off the execution, and `style.cpp` draws looser feet, knees and arms (`Sample::form`). The numbers are our
own choices, not measurements. Kept in the `progress.txt` of the career.
`career::levelPays` is what the difficulty is worth: a pass, a new skill and a place pay 0.7 of their XP on Easy, 1 on
Medium and 1.4 on Hard, by the easiest it was set to on the way; a lesson pays the same on all. The judges' score knows nothing of it.

The woman's arms are drawn shorter than the skeleton's (`style::womanArms`). Hands on the floor or on the legs
stay where the engine has them and the shoulder gives; while she stands, the arms hang straighter with the
palms to the thighs. The physics is the same for both bodies.

The air track is a surface of the engine's (`LiveRun::freePlay(..., airTrack)`), five
skills in `LiveRun::skills()` and for the judges (`PassOutcome::skills`), and `Layout::air` for the
picture. The limits for the grade of a press on Space are half as wide again there, like the engine's
own (`chooseNext`). `career::missing` says what the eight-skill track still takes (`kTrackNeeds` and a medal), `career::lockedBecause` which competition is open; the
lessons marked `air` in `lessons.cpp` are on it. To look at both without the menus:

```bash
build/tumbling_game --live --free --air --athlete 0,0,0,0,0 --venue 0 --seq "whip,whip,whip,db" --fps 5 --shots out/
```

## Files

```
src/main.cpp         window, input, states (idle/live/result/demo/replay), cameras, HUD, capture
src/game.*           LiveRun (player-driven pass, free play), PassPlanner, DemoRun, timeline, element names
src/runup.*          recorded run-up into the round-off (tables: run_up_motion.inc, run_stride_motion.inc,
                     made with ../code/tools/clip2inc.py)
src/scene.*          renderer: arena, track, mat, figure, shadows, post-processing
src/venues.cpp       the halls he tumbles in (see Venues)
src/builder.cpp      the Freestyle screens: the list of setups and the builder (part of Frontend)
src/bench.*          the pieces under the mouse in the builder, without a window (see Freestyle setups)
src/equipment.*      builds the pieces of a setup for the renderer (see Freestyle setups)
src/creator.cpp      the screen "Your tumbler" (part of Frontend)
src/tumbler.*        what the player chose: looks, colours, style, ready-made styles, the file tumbler.txt
src/wardrobe.*       puts the looks on the figure: head, skin and hair colours, clothes
src/roam.*           walking about the gym: his steps, the two places to run at, the camera (see Walking about)
src/fur.*            short hair as layers over the scalp
src/style.*          bends the drawn body into the player's own tumbling style
src/figure_mesh.*    glb loader (cgltf), converts the glb's Y-up back to the physics Z-up frame
src/hud.*            2D overlay (stb_easy_font)
src/gfx.*            math and GL helpers
```

## Freestyle setups

A `tumble::Setup` (`code/include/tumble/setup.hpp`) is a row of pieces, each touching the next: run-up, tracks,
mini-tramp, double mini, mat. The engine library holds the sizes, the rules (`setupProblem`), the ready-made ones and
`randomSetup`; here are the screens and the look.

* `Frontend::setup()` is the one to show. `App::showSetup` puts it into `Layout::setup`, with its front edge at
  `Layout::setupX`; the hall is moved so that the longest one fits between the people at both ends
  (`hallOff` in `scene.cpp`); the renderer then draws `buildEquipment()` instead of track and mat. `Layout::ground(x)` is the
  height under him, 0 on the competition track.
* A bed or an inflated track sinks in by how deep his contact points are below `ground(x)` (`EnvPiece::bends`,
  `uDeform` 4 in `shaders.cpp`).
* The mat at the end is soft (`uDeform` 5, its sides 6; `softMat()` in `shaders.cpp`): a narrow hollow round each part of
  him that is in it, in a wide bowl with folds, and the far ends curl up while he is deep in it. How deep comes from the
  engine (`matSunk()`, kept in `Sample::sMat`).
* The builder is the hall itself. `Bench` (`src/bench.*`) gets what the mouse points at as a ray in metres (`Ray`) and
  knows what press, move and release do to the pieces; `builder.cpp` has the camera (`Spot`), makes the rays, and draws the
  cards and grips. `Bench::setup()` is the setup as it would be if he let go now, so the hall shows that too. A piece in the
  hand away from the row is `Layout::loose`; `Renderer::shift` is how far each piece is drawn from its place while it
  slides there. `Layout::building` keeps the hall still while the row grows. `build/bench_test` plays the mouse.
  In a `--ui` script `1.0:at:0.2/0.6`, `1.1:press`, `1.5:release`, `2:turn`, `2.5:unturn` (right button) and `3:wheel:2` do.
* Own setups are in `setups.txt` in the progress folder, one line each (`setupText`). A line that does not
  read is left out; one that breaks a rule is listed, and opens in the builder when he chooses it.
* A freestyle pass has its setup in its `Recording`, so the replay shows it. It is not written to a file:
  freestyle has no best list, no records and no XP. The world-class tumbler does it, in the looks of free play.
* The CMake option `TUMBLE_FREESTYLE` puts it on the title screen. It is on in a normal build and off in the downloads
  (`TUMBLE_PACKAGED`) until the maintainer releases it: then delete the lines that set the default to OFF in `CMakeLists.txt`,
  and the sentence about it in `PLAY.md`.

## Walking about

A first try, on the title screen as "Walk around" (with `TUMBLE_FREESTYLE` only). In the gym he walks where the player
likes and runs from where he stands: at the track, or beside it at a mini-tramp (`roam::lanes()`).

* Keys: arrows or W A S D walk, seen from the camera; the twist key held runs; Q and E, or the right mouse button held, look
  round; Space on the strip of a lane runs from there, and from anywhere else sends him to that lane's lit circle first. Any
  walking key calls it off. R starts over.
* How trunk, arms and feet move is recorded: `src/gait_motion.inc` has a stride of walk, jog and run, and `roam::Walker` blends
  them by his speed. `tools/make_gait.py` makes the table: walk and jog from the 100STYLE motion capture (see
  [ASSETS.md](../ASSETS.md)), run from our own run-up. Where the feet come down is worked out: a foot stays where it is put
  until it leaves the floor, comes down where the hips will be, and the legs follow by geometry.
* The lit circles (`Renderer::rings`, drawn in the hall's shader) are where the longest run of each lane begins.
* The run is a freestyle pass (`LiveRun::freestyle` with `from`), always straight along the lane. The pass is in its own
  frame and `App::inHall` moves it onto the lane. After it he walks on from how he landed; after a fall the picture fades and
  he stands again.
* `Layout::lanes` are the setups standing in the hall at once; `Layout::ground(x, y)` is the height under him.
  What he walks round is listed in `kThings` (`roam.cpp`), read off `venues.cpp`: change both together.
* `build/roam_test` walks him by random keys and checks that no joint jumps, no foot slides and he always finds his mark.

## Your tumbler

- **Clothes** are the body's own surface moved out by 3 mm. Their edges and patterns are formulas on the
  standing body in `wardrobe_shaders.inc`, painted once into textures when the look changes; skin well under
  cloth is not drawn. The shoulder correction moves them with the skin.
- **Heads** (`figure/out/looks`, made by `figure/tools/make_looks.sh`) are put on along a sloping cut at the
  neck; `make_heads.py` (CUT) and `Wardrobe::putHead` must have the same numbers. On the neck the head also takes the body's
  relief, shading and thinness, or a jagged line shows where it ends. A mask tells hair from skin.
- **The man in his team kit** is `gymnast.glb` as it is, drawn exactly as before.
- **Style** is worked out from each moment of the pass and changes only what is drawn: hands and feet on the
  floor stay where the physics has them, the centre of mass too. Only the height of the whips goes into the
  engine (`LiveRun::whipHeight`).
- **Feet** point further the higher the upgrade Style (`Sample::form`): 33 degrees past a right angle for a beginner,
  58 for the world-class tumbler, whose toes curl along (`toeCurl`). The numbers are our own. Only while the foot is
  well off the floor, in handsprings and the round-off too.
- **Tucks** are drawn with the knees a little apart in every style (about 38 cm; Mads finds the cowboy the most
  real), the cowboy widest at 58 cm. Going for a triple the engine opens them itself; the two don't add up.
- **Full-in triffis**: tucked after a full twist, and high enough for a triple (top of the centre of mass above 3.1 m),
  he does not get round his shins. He holds behind his knees, in a looser and rounder tuck (Mads; set by eye after a
  broadcast). A full-in double from that height looks the same: until the key is let go it can still become a triple.
  Only drawn: the moments to let go are the same.
- **Straight with a twist** he is drawn without an arch in every style: the back flat from the first half turn
  until just before he lands, and while his arms are in the shoulders rounded forward by about 18 degrees and the
  chin down by 11 (Mads; how far is a guess). The legs stay closed as in a layout; the engine holds them hip-wide
  while the arms are in for a single. Only drawn: in the engine a rounder body turns faster, which moved the moment
  to let go of a full-full by 0.07 s.
- **How far it goes** in the career is `career::within`: the choice is saved in full, and his own tumbler wears it
  as far as his levels reach (`Frontend::dress`, before every pass). The table is `career::reaches`. Low whips are
  no way round the upgrades: at 0.85 to 1.2 the speed that counts, the height of the last salto and the marks are the same, only the pass is shorter or longer.
- `TUMBLE_TUMBLER="body 1,top 2,layout_arch 0.5"` sets a tumbler for a test run (names as in tumbler.txt).
- After a change of the engine run `cmake --build build --target style_test && build/style_test`: joint speeds,
  feet, hands and centre of mass over whole passes in the extreme styles.

## Venues

`venue.hpp` lists the places he tumbles in; `--venue 0-3` forces one (captures without it are in the big arena).

| | Venue | Used for |
|---|---|---|
| 0 | Local gym | training, free play, lessons, Gym open |
| 1 | Town sports hall | Regional air track cup, Club cup |
| 2 | National arena | National championship |
| 3 | World championships | World final, title screen, replays from before there were venues |

- `Frontend::venue()` decides where he is, `Event::venue` where a competition is held, `Recording::venue` where a replay was done.
- `venues.cpp` builds the halls 0-2 and holds the light, haze, mat colours and stands of all four (`venueLook`, `bleachers`);
  `hall.cpp` builds 3; `hall_kit.hpp` has the parts they share. The people of each are in `crowd.cpp`.
- Keep |y| < 3.2 and y 3.2 to 7.5 free of things: the athlete and the cameras are there. Hang lamps, roofs and flags in the
  list that casts no shadow (`over`), because the hall's shadows are taken from straight above.
- A hall is built the first time it is shown (`TUMBLE_HALL_INFO=1` prints size and time) and kept.
- Pictures for them: `tools/make_venue_textures.py`. All names and marks are made up.

## Rendering

- `scene.cpp` draws a frame, `shaders.cpp` holds the GLSL (`kCommon` = the light every surface shares),
  `post.cpp` the lens and the picture, `hall.cpp` the arena, `crowd.cpp` the people, `env.hpp` what they share.
- Light: three groups of arena lights, each with its own soft shadow of the athlete (sharp where he touches,
  wide from high up), and the hall's own light from a picture taken of it once at the first frame.
- Picture: contact shade, motion blur (shutter 1/170 s), mild depth of field, bloom, tone curve, sharpening.
  The HUD is drawn after it. `Camera::dof` sets the depth of field per shot (0 sharp, 1 live, 2-3 replay).
- **G** switches low / medium / high. The scene is drawn at most 810 / 1200 / 1800 lines high and scaled to the
  window; in live play it steps down by itself when the machine cannot keep up.
- Tests: `TUMBLE_QUALITY=0..2`, `NO_DOF=1`, `NO_BLUR=1`, `TUMBLE_EXPOSURE`, `TUMBLE_GLCHECK=1` (reports GL errors),
  `CROWD_QUICK=1` (faster start of captures), `CROWD_CHEER=0..1`.
- Speed: `TUMBLE_BENCH=1 ./build/tumbling_game --demo "back_tuck" --size 2560x1600 --shots /tmp` prints the time per frame. `TUMBLE_BENCH=2` also prints the time per stage (hall, crowd, athlete, picture); it waits for the GPU between stages, so the total is a little higher.
- Wear (creases in the mats, rubs and scuffs) is painted once at the start into one texture (`makeWearTexture`, `uWear`).
- Hall textures: `tools/make_hall_textures.py`. People: `figure/tools/hall_people.py` (Microsoft Rocketbox, MIT).
