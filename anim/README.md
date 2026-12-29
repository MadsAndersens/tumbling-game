# Skill clips from video

One animation clip per tumbling skill, traced from video of real athletes, in the format that the engine, the
game and the pose tool share. This folder holds the code that builds the clips, the measured tracks and 3D
results the clips are built from, and the tools the clips are checked with. The clips are in `../clips/`.

"Mads's video" in this folder means one of three side-on videos that Mads supplied. Mads did not make them, their
owner is not known, and the rights to them and to the World Championships broadcasts are not cleared: see
[Movement data](../ASSETS.md#movement-data). No video and no frame of one is in the repository.

    anim/                 builders (*.py), rebuild.py, paths.py
    anim/data/            what the builders read: 2D tracks, 3D results and camera motion per video (see below)
    anim/tools/           checks: still sheets, films, hand-overs between clips, landings, engine tables
    anim/render/          a clip on the game figure next to the real frames (own README)
    anim/twist/           measurements of the twisting saltos
    anim/scripts/         how the tracks and 3D results in data/ were made
    anim/out/             builder output (not committed)
    clips/                the published clips

## Rebuild and check

    pip install numpy scipy matplotlib pillow
    python3 anim/rebuild.py

runs every builder in the order they need each other, writes the clips to `anim/out/` and compares each with the
published clip in `clips/`. Every line should read `same file` or `same numbers`. As of 2026-12-24 all 33 clips
and the engine table of the fall do, in a fresh clone: 32 clips byte for byte; `double_back_tuck` holds the same
numbers, but its builder now writes one more meta entry and a `0.0` where the published text has `-0.0`. The run takes about a minute. Its last line counts one-frame jumps in the rebuilt clips (a joint that
turns much further in one frame than in the frames around it); it should read `none`.

After a change to a builder, the lines of the clips it touches read `DIFFERENT` with the largest difference of
any number. Look at those clips (`tools/clipsheet.py`, `tools/snapcheck.py`, the video checks below), copy them
from `out/` to `clips/` under their published names, and run `rebuild.py` once more: `parts.json` and
`twist_poses.json` are cut out of the published clips, so they only follow on that second run. The engine holds
its own copies (`code/clips/*.clip`, made with `code/tools/clip2tab.py --samples 97` and embedded by
`code/tools/clips2inc.py`), so tell the engine's owner which clips changed.

`paths.py` finds everything relative to this folder (`../clips`, `../figure/out/skeleton.json`, `../poser/web`).
For a scratch copy without those neighbours, `TUMBLE_SHARED` names a second root with the same layout. Single
places can be moved with `TUMBLE_CLIPS`, `TUMBLE_SKELETON`, `TUMBLE_POSER_WEB`, `TUMBLE_ANIM_DATA`, `TUMBLE_ANIM_OUT`.

Building blocks that other clips are made from (`double_back_tuck`, `whip`, `whip_to_salto`, `round_off` and the
big skills' exits) are read from `clips/`, not from `out/`. After changing one of them, look at it, copy it to
`clips/`, then rebuild what depends on it.

## Builders

| Command | Writes to `out/` | Published as | From |
|---|---|---|---|
| `whip.py` | `whip_v3.json`, `whip_fits.json` | `whip` | three whips in a row, 2026 Worlds broadcast, 205.9 to 208.3 s; the arms in the three frames where the trunk passes upright in the contact are read by hand (`ARMS_BY_HAND`, see `tools/armgrid.py`) |
| `dbt.py` | `dbt_v3.json` | `double_back_tuck` | the double back tuck of the same pass, 223.6 to 225.5 s |
| `variants.py` | `whip_from_round_off.json`, `whip_to_salto.json` | same names | the whip, started from the round-off's last pose / ended in the salto takeoff |
| `build_all.py` | `<clip>_v1.json` | `back_layout`, `half_twist`, `full_twist`, `one_half_twist`, `double_full` | Mads's side videos: round-off, handspring, straight salto with 0, 1/2, 1/1, 1 1/2 and 2/1 twist |
| `build_all.py --ends` | `<clip>_to_link.json`, `<clip>_to_whip.json` | same names | exits of layout, full twist and double full into the next salto or a whip |
| `build_all.py --as-filmed` | `<clip>_as_filmed.json` | `reference/` | the four twists with the landing as filmed (soft mat, nearly upright) |
| `tuck.py`, `tuck.py --ends` | `back_tuck_v1.json`, `back_pike_v1.json`, exits | `back_tuck`, `back_pike` + `_to_link`, `_to_whip` | Mads's video of standing back saltos (tucked, piked) |
| `dbt.py --ends` | `double_back_tuck_to_link`, `_to_whip`, `_short`, `_over` | same names | the double back tuck going on mid-pass; the last three join the big skills' exits |
| `parts.py --out out/` | `parts.json`, `twist_poses.json` | same names | cut out of the published clips, nothing drawn by hand |
| `fall.py` | `fall_over.json`, `exit_over__landing.clip` | same names | over-rotated last landing: his seat is on the mat 0.15 s after his feet, he rolls back onto his shoulders with the legs up and sits up again, forearms on his knees. Timed by the round-off thread after a filmed fall (Worlds 2025 team final, 8.40 s of that film, seen from behind: version of 2026-12-24); the curves themselves are keyed by hand. The pelvis height rests the figure's skin on the mat, so this clip follows `figure/out/gymnast.glb`: after a change to the figure its `rebuild.py` line reads `DIFFERENT` by a few millimetres until it is looked at and republished. Published here as built on the figure of main at 7834d2b (2026-12-29); the engine's table since d98b914 is this builder's output on the figure of 2026-12-22 and differs from it by at most 3.0 mm in the pelvis height and 0.6 degrees in a joint |
| `cowboy.py [--knees 0.56] [--feet 0.28] [--table]` | `triple_back_tuck.json` | `triple_back_tuck` (since 2026-12-24) | the triple back tuck as it was traced from the side (`clips/reference/triple_back_tuck_as_traced.json`, big-skill work), with the knees apart as the slow-motion replay of the same triple filmed from the end of the track shows it (2026 Worlds final, 15.3 to 18.5 s: the knees 1.5 to 1.7 times the width of his shorts apart, 55 to 60 cm on the figure; the side-on clip has 28 cm). Hips out 29 degrees, thighs turned so that the feet are 28 cm apart, hips bent a little less so that the moment of inertia is what it was in every frame, arms solved anew with the palms on the same spots of the shins and shaped as traced (elbows 60 cm apart, 54 as traced). The hands reach for the knees where they now are over the 0.15 s before they lie on the shins and let go over 0.15 s (until 2026-12-24 10:30 they crossed over in the last 0.03 s, at 650 to 700 degrees a second in wrist and shoulder; now the arm is at its fastest at the kick-out, as in the traced clip: shoulder and elbow 580 degrees a second against 520 and 560, wrist 320). Only between 0.06 s after the takeoff and 0.04 s before the landing: takeoff and landing are as traced. In free play the held tuck comes from the double's clip, so the engine holds the knees apart by a rule of its own with the same numbers (engine d04e6a1: only when he goes for three). The triple's other clips of the big-skill work (`_over`, `_short`, `_to_link`, `_to_whip`) take the same treatment with `--in`; widened copies wait in the shared folder under `clips/review/wide_knees/` |
| `shapes.py [--glb figure.glb] [--sheet]` | `shapes/shapes.json`, `shapes.txt` (in `anim/shapes/`, not `out/`) and, with `--sheet`, `shapes.jpg` (a rendered picture: not kept in the repository) | not published as clips: single poses for the engine's salto | the tight wrap for three and four twists (arm fold from two replays of the Worlds broadcast, pulled tight by hand: no such twist is filmed) and the pike three ways: `film_pike`, the fold of the pike in Mads's video at its tightest (trunk 58 degrees from the thighs, head 1.4 thigh lengths from the knees); `double_pike`, the deepest fold proposed for a double (44 degrees, a guess: no piked double is filmed; by shape alone it turns like the filmed double back tuck); `tight_pike`, the closed pike with the chest on the thighs (in the engine since 08431f5, found too deep by Mads on 2026-12-23, kept for comparison). Hands are put on the figure's skin; the text lists how far each pike is folded, what passes through what and the inertia next to the shapes the engine uses |

Shared modules: `tumble_body.py` (Python copy of the engine's body model and forward kinematics), `clip.py`
(frames from feature curves, planted feet, free-fall flight, export, self-checks), `skill.py`, `fit.py`, `sag.py`
and `pose3d.py` (features from the tracker and the 3D model, robust smooth curves), `salto.py` (the single
saltos), `surface.py` (the figure's skin as point clouds per segment, for "is anything under the floor"),
`ratecheck.py` (angular momentum and rotation rate per 0.05 s of flight against the measurement).

How the saltos are built, in short: one robust smooth curve per joint over time from takeoff; the contact is the
double back tuck's takeoff blended into the measured one, with the feet planted and rolling onto the toes; the
flight is a free-falling centre of mass with constant angular momentum, so the side lean in a twist follows by
itself; the bend of hips and spine stays in the plane of the somersault while the body twists inside it.

The feet in the air: 48 degrees down from a right angle at the ankle in the whips and the saltos `[GUESS]`. It is a
choice (feet that are not pointed cost marks), not a reading: in the videos the line from heel to toe is at about
30 degrees in the middle of the standing tuck and pike, and between 0 and 20 degrees in the whips.

## Inputs in `data/`

Measured once from the videos, which are not in the repository. All frame numbers are frames of the 25 fps
source (the Worlds broadcast has uneven frame steps: `scripts/world.py` holds the true times).

| Files | What | Video |
|---|---|---|
| `whip.json`, `dbt.json` | 2D tracks | Worlds broadcast: whips, double back tuck |
| `sf_wd_0..2.json` | 3D results for both | same |
| `whip_pan.json`, `dbt_pan.json`, `clip_pan.json` | camera motion | same |
| `p088.json`, `p136.json`, `p198.json` | 2D tracks of three other passes, not used by a builder | same |
| `sr_0..2.json`, `sam_all.json` | first 3D runs (joints only), kept for the record | same |
| `laym.json`, `sf_m_A.json` | track and 3D of the plain layout (takeoff at frame 88.5) | "Rondat whip flikflak" |
| `twm.json`, `twm_p1..4.json`, `sf_p1..4.json` | tracks and 3D of the 1/2, 1/1, 1 1/2, 2/1 twist (takeoffs at frames 64.5, 247.5, 415.5, 579.5) | "Rondat-flik-strakt m. 1/2, 1/1, 1 1/2, 2/1 skrue" |
| `twist/summary.json`, `twist/pan_*.json`, `twist_measure.json`, `twist_measure.md` | flight times, rates, twist timing, camera motion of those five passes | same two |
| `tuckm.json`, `tuckm_r1..3.json`, `tuckm_r*_pan.json`, `sf_m_B.json`, `sf_m_C.json`, `sf_Crem.json` | tracks, camera motion and 3D of three standing saltos: tucked (frames 26 to 80), piked (200 to 252), stretched (315 to 368) | "Baglæns salto - Udførelse" |
| `ref/double_layout__landing.json` | the engine's landing after a double layout, first pose of `fall.py` | engine table of the round-off thread |
| `endon/replay_a.json`, `replay_a_end.json`, `replay_b.json`, `replay_c.json`, `endon/segments.json` | 2D tracks of the replays filmed from the end of the track, and the list of measured stretches with the frames of each touchdown and takeoff, the standing height in pixels and the points read by hand (`tools/armspread.py`) | 2026 Worlds video, 12.0 to 16.4 s, 73.6 to 75.2 s, 112.0 to 125.2 s |

Formats: a track is `{frame: {xy: 26 Halpe points in pixels, score, c}}`; a 3D result is
`{"<video>:<frame>": {k2, k3, sk, cam_t, focal, global_rot, body_pose, ang}}` as returned by the model; camera
motion is a 2x3 similarity from one frame to the next.

Tracks come from RTMPose-x (Halpe 26 points), each crop tried at several rotations (`scripts/track2.py`). 3D
results come from SAM 3D Body run on the tracked crops (`scripts/sam_full.py`, about 20 s per frame on CPU).
Both scripts need the models, which are not in the repository (`TUMBLE_MODELS` points at their folder), and the
video frames as PNG files. The 3D model shows straight knees and elbows 10 to 30 degrees too bent and gives no
root position, so angles are corrected against the 2D track and the root comes from physics.

## Clip format

`clips/<skill>.json`, format `tumble-skill-clip/1`:

    name, skill, clip, format, units, dt (1/120 s), meta (how it was built, measured numbers)
    events   seconds from the first frame: feetDown 0, takeoff, land, end; saltos also shapeIn, shapeOut and,
             with twist, twistStart, wrapDone, unwrapStart
    frames   [{t, p[3] pelvis origin in metres (x travel, y left, z up), q[4] pelvis orientation (w, x, y, z),
               a[16][3] joint angles {flex, abd, rot} in radians in the engine's segment order,
               floor, tw (single saltos only: twist so far, in turns)}]

The body faces against the direction of travel (backward tumbling). Every salto starts in the first two frames
of `double_back_tuck` (the takeoff all saltos share). Endings: no suffix = stands as the last skill; `_to_link`
ends in that takeoff, for the next salto; `_to_whip` ends in the first frame of `whip`; `_short` and `_over` are
the under- and over-rotated landings of a double mid-pass.

`parts.json` and `twist_poses.json` are described at the top of `parts.py`. The engine reads tables
(`code/clips/*.clip`, format `tumble-clip/2`); `code/tools/clip2tab.py` converts a clip, `tools/tab2json.py`
converts a table back so that it can be drawn.

## Checking a clip

The rule for every clip: draw it on the game figure and look at it next to the real frames at the same instants.

| Tool | Use |
|---|---|
| `render/compare.py`, `render_range.py` | real frames next to the clip on the figure, as a film and a still sheet |
| `render/pairsheet.py` | zoomed stills from such a film |
| `tools/clipsheet.py` | stills of one or more clips, one row each |
| `tools/joinsheet.py`, `tools/joinfilm.py` | clips played one after the other: stills around the hand-over, or a film with several chains side by side |
| `tools/joincheck.py` | numbers for a hand-over: jump in angles, joint speeds, centre-of-mass speed |
| `tools/landcheck.py` | how far the feet are ahead of the centre of mass at an event, lean, leg angles |
| `tools/gridsheet.py` | re-tile a long still sheet |
| `surface.py clip.json` | lowest point of the skin per frame |
| `tools/armgrid.py FRAMES_DIR OUT_DIR [--frames 24,25,26] [--points]`, `--angle hip shoulder elbow` | film frames of a 2D track enlarged twelve times with a grid in film pixels, to read a joint by hand where both estimators lose it, and the angle of the upper arm against the trunk from three such points. Made for the whip's arms: in a whip's contact they swing from level (trunk 30 degrees forward) to overhead (trunk upright, 0.04 s later) and are a blur above the head in the broadcast's frames; SAM read them 20 to 40 degrees low there and RTMPose put the wrists on the chest, so until 2026-12-24 the whip's arms stopped at 127 degrees where the film has 151 to 177. Its docstring lists every reading |
| `tools/armspread.py [--frames] [--only b,c1,dl]`, `--game GAME_ROOT` | how far out to the side the arms are (the angle between the arm and the plane of the somersault, which is the clips' upper-arm abduction), measured in the three slow-motion replays of the 2026 Worlds video that are filmed from the end of the track: six whips of three athletes, a double layout, and the takeoffs of a double and a triple back tuck, by moment (touchdown, takeoff, tenths of the flight) or frame by frame. Its opening comment has the method and what was read: seen from the end the arms look like a full T in mid whip, but they are 27 to 53 degrees out, not 90. With `--game` it plays round-off, six whips and a double layout in a built game, reads the same angle from the figure's joints and prints it next to the film's: the whips by moment, the double layout at the same times after the takeoff |
| `tools/endonsheet.py GAME_ROOT OUT_DIR --frames ROOT [--tag COMMIT]` | the same comparison in pictures: the game filmed by a camera of its own that looks back along the track from 12 m ahead of him, next to the replays at the same scale, a whip (two athletes and the game) and the double layout, with the measured spread under every picture. ROOT holds the replay pictures cut from the video as `data/endon/segments.json` says |
| `tools/engine_vs_clip.py` | what the engine played against the clip it was given |
| `tools/twist_hold_test.cpp` | engine harness for Shift held in the air: twist at touchdown and stick or fall per press and release time; plays any pass with each skill picked early or late, as a player does (`PASS`, `PICK_LEAD`), with any parameter of the engine set for single elements (`SET="3:reach:3.75"`: how far that whip is to go), and for any tumbler from a beginner to world class on engines that have `Athlete` (`ATHLETE=0`, `ATHLETE=0.5`, or five numbers) and on the air track on engines that have one (`SURFACE=air`); the tools that call it pass both variables on; can dump the frames the engine played, with the simulator's feet (engines that have `PassController::shown()` draw them pointed until the toes touch). Needs the engine with clip playback and hold-to-twist (the round-off branch, PR 1, or later); build it against `code/` and run it from there |
| `tools/snapcheck.py` | how fast each joint swings in a clip or in such a frame dump, against the fastest swing in the published clips; with `--steps`, one-frame jumps: a joint that turns much further in one frame than in the frames around it |
| `tools/snapsweep.py` | plays every pair of skills in the engine with the second one picked early, at the last moment and just after landing, and lists the hand-overs where a joint is moved faster than the clips ever move it |
| `tools/pickcheck.py HARNESS ENGINE_CODE_DIR` | plays a salto out of five whips picked at seven times from 0.45 to 0.02 s before the landing and prints, next to the clip, the pose he lands in (prepared for the salto or still in the whip's snap-down), how far the feet are in front, and how the trunk leans as he leaves the floor. Marks runs that leave the floor differently from the clip; a minute for four skills. `--before back_handspring` makes the last whip a handspring, so the salto is picked out of a handspring as in Mads's videos. Run both after every engine change: engine dd5ae06 lost the block for late picks, and it showed only next to the video |
| `tools/videocheck.py` | a clip, and the engine's frame dump of it, against the video's 2D track in numbers: lean of trunk and legs, hip and knee bend at every video frame |
| `tools/clipoverlay.py` | the clip's stick figure drawn over the real frames, fitted on the trunk: shows how far legs, arms and head are from the athlete's |
| `tools/realvsgame.py` | real frames over the game's own pictures (`tumbling_game --shots`) at the same instants after takeoff |
| `tools/realvsgame_all.py GAME_ROOT OUT_DIR --tag COMMIT` | the same for all skills in one go, the nine basic ones and the four big ones traced from the Worlds broadcast by the thread "Animate straight doubles and triple back" (double layout, triple back tuck, straight full-full, Miller; their tracks are `data/big_*.json`, their frames are cut from the broadcast file among the uploads): plays each in a built copy of the game, reads takeoff and flight from what the game prints, and writes a sheet per skill and one film (real video left, game right, real speed and four times slower; the game's own texts are switched off, because the Worlds skills are shown mirrored). `--only a,b` picks skills. It checks that the game really played round-off, six whips, the skill as the eighth and last element, and changes its list until it does (a build's `--seq` test player may use the list differently). The game's test player presses 0.06 s before each landing, so the sheets show a skill picked late. `--before bhs` makes the last whip a back handspring, so each salto comes out of a handspring, which is how Mads's layout and twists are filmed. `--fly` plays the controls of 2026-12-23 instead of named skills (Space takes off into a salto, the keys held in the air shape it): layout with nothing held, half, full and double twist with Shift, back tuck, double back tuck and triple with Left, pike with Left+Down, double layout with Up, each at the hold time the game lands as that skill (a skill no hold time reaches is left out and named), the straight full-full with Up and Shift let go together, and the Miller with Up let go after 0.55 s and Shift after 1.00 s: on engine d98b914 that twists evenly until nine tenths of the flight, as the filmed one does (its three turns are round at 0.86 of the flight), a quarter turn behind it through the middle; of eighteen key timings tried next to the film's twist at each tenth of the flight, Up let go at 0.25 to 0.50 s is as near on average but has done its three turns at 0.73 to 0.78 and flies on straight (those timings follow as the second list; on engines before ac275ac: Up let go late). The keys of these two go down 0.1 s before he lands: since engine e966f84 the twist then starts on the floor, as filmed (pressed after the takeoff it starts from rest). The triple's Left goes down before he lands too: he then leaves the floor with the arms in front at shoulder height, as the filmed triple does (engine f101435 on); pressed after the takeoff the arms go overhead first and come down to the shins, as in the filmed double back tuck, which keeps its plain hold. It takes the middle one of the hold times the engine itself calls a clean kick-out. Where that salto flies longer than the filmed one, the sheet says that the game's time in the air is stretched, and the film prints the game's own time on its picture. `--whips 3` puts three whips before the skill instead of six, so it is a skill mid-track and the game goes on with whips after it (with `--whips 5` the skill is the seventh element: it still lands on the mat, but from a lower takeoff, and since the mat moved in game 672d761 no hold reaches a clean triple from there). `--reuse` remakes sheets or film from the pictures of the last run. About eleven minutes on four cores; run it after every engine or clip change |
| `tools/flycheck.py GAME_ROOT [--keys left\|left+down\|up\|shift\|none] [--whips 3] [--body all] [--plan ...]` | the same controls in numbers: holds the key for a row of times from the takeoff and prints what he lands and the engine's own word on the kick-out (clean, short, over, a fall), when the knees (or hips) close and open, how many somersaults he has done by then, how fast he spins tucked and how long he flies open before the feet, under the same numbers for the filmed double back tuck, triple and tuck. A hold whose numbers lie on a film's line looks like that film. The knees are measured leg by leg, so a tuck with the knees apart reads as bent as it is. Under it, for every run, how far the trunk has turned over at each tenth of the flight, game minus the clip of the skill he landed; `shift` (the twists) and `none` (nothing held, the layout) print only that. `--body` adds knees, hips, arms, elbows and spin at each twentieth of the flight, game minus clip: where in the flight the game's shape leaves the film's. `--plan "up:0-0.85,shift:0-0.6;shift:0.3-0.9"` plays runs of their own instead, each key with the seconds after the takeoff it goes down and up (a key may come twice, and may go down before the takeoff). With Shift or `--plan` a twist table follows: the turns at each tenth of the flight, when each half turn is round and the fastest twisting, read from the line through the shoulders, under the four twists of Mads's video measured the same way, next to the turns the game counts. `--space -0.03` (here and in `flysnap.py`) lets a script press Space for the salto that many seconds from the last whip's touchdown instead of the game's test player, which always presses 0.06 s before the feet land: a person presses around the engine's best beat, 0.03 s before, and the engine takes off differently there (see `beatcheck.py`), so the holds that stick lie 0.01 to 0.02 s earlier |
| `tools/flysnap.py GAME_ROOT [--plan "...;..."] [--random 40] [--over 1.3] [--space -0.03]` | does a joint snap when the keys change in the air? Plays key plans (its own 55: every change of shape at 0.25, 0.45 and 0.65 s, Shift inside every shape, the Miller, taps; plus random ones) and prints the fastest each joint moves in the flight (knees, hips, shoulders, elbows, spine; deg/s and when), marking what is over 1.3 times the fastest in the flights of the published clips. Exit 1 when a run is marked |
| `tools/beatcheck.py GAME_ROOT [--whips 6] [--beats -0.06,-0.03,0] [--keys "left:0-0.70"] [--after "left:0-0.70"]` | does the takeoff into the salto change smoothly with the moment Space is pressed? Plays round-off, whips, then Space by script at twenty moments from 0.30 s before the game expects the last whip's feet to 0.06 s after, and prints for each, from the engine's own words and the pose dump: when the contact begins and how long it lasts, how far the track is pushed down, the lowest pelvis, the fastest hips, knees, shoulders and spine around the contact, the trunk's lean as he leaves, flight, speed up and along and the top of the flight; with `--keys` also what he lands. Lists neighbouring presses between which the contact jumps (more than 0.015 s and faster than the press moved) or the later press flies higher (from early to late the top only falls); exit 1 when there is one. `--after KEYS` measures the takeoff out of a salto flown with those keys instead of out of a whip (a double tuck mid-track: `--whips 3 --after left:0-0.70`). Engine 0f36eef: three jumps, at 0.045 / 0.040 s before the expected landing (contact 0.100 to 0.076 s, the track gives 15 to 6 cm, the flight 10 cm higher) and on either side of a press exactly on it; no other scripted check saw them, because the test player always presses 0.06 s before. Engine 1ff57c7: none on any level, after six or three whips or out of a double |
| `tools/aftercheck.py GAME_ROOT [--whips 3] [--keys left] [--holds 0.20,0.25,...] [--plan "...;..."] [--space -0.03]` | what follows a salto in the middle of the track, by the moment of the kick-out? Plays round-off, whips, salto with the keys held for each hold time and nothing pressed after it, and prints what he lands, the engine's word on the kick-out, the two elements the game plays next (clean: a whip; short: a higher, slower whip; over: a back handspring) with flight, height and speed, the fastest each joint moves from 0.05 s before the salto's landing to 0.15 s after the next takeoff against the fastest it moves anywhere in a published clip, and the largest one-frame jump of a joint in that window. Exit 1 when a joint is over 1.3 times the clips' fastest, a joint jumps, or a kick-out the engine calls clean is not followed by a whip. Engine d319505: nothing listed for tuck, pike, double layout and the twisting saltos on Medium, the tuck on Hard with Space at -0.03 and on Easy. Up to 0a92294 it listed one jump: in the handspring after an over-rotated salto both elbows bent 15 degrees in one frame as the hands' contact began |
| `tools/kneecheck.py GAME_ROOT [--whips 6] [--plan "left:0-0.70;up:0-0.90;..."] [--space -0.03] [--limit 0.15]` | does he land the last skill on his feet, or do the knees come down to the mat? Plays round-off, six whips and the salto of each plan (its own seventeen: every skill of the sheets and the Killer at a hold the engine calls clean, the triple at three), and prints for the second after the feet land, from the game's pose dump: what he lands and the engine's word on the kick-out, the engine's own line on the landing (degrees short, how fast he comes down, how much deeper it makes the squat, how much faster than the landing clip's the pelvis is going down), the lowest the knee joints come above the mat's surface and for how long they are under the limit, the angle of that shank to the mat, the lowest pelvis and hands, and the deepest knee bend. Exit 1 when the knee joints come under 15 cm in a landing the game does not call a fall. Engine 76ddfa4 (2026-12-24, the last landing rebuilt after seven filmed ones): no landing under the limit on Medium, Hard or Easy; the triple back tuck held 1.10 / 1.20 / 1.30 s stays at 20 / 22 / 30 cm, the straight doubles at 22 to 23, the double back tuck and pike at 28, the singles at 16 to 20. Before that (game 0292ce0 to a16253b) five of sixteen came lower, all called clean and stuck: the triple held 1.10 / 1.20 s to 6 / 12 cm, the double layout, the straight full-in and full-full to 11 to 12, a Miller and a Killer to 10; reported to the engine's owner, who found the cause and rebuilt the landing |

Frame numbers: frame n of a video is the picture file `f_(n+1).png` (ffmpeg counts from 1, the tracks from 0). A
comparison that reads `f_n.png` shows the athlete one frame early, about 15 degrees of somersault, and makes a
good clip look wrong.

What differs from the videos on purpose: the game's tuck and pike are punched out of a whip (Mads's are standing
saltos); the full and the double twist come down leaning forward like the layout, up to 28 degrees less turned
than filmed, because that is what stops on a firm floor (the versions as filmed are in `clips/reference`); after
the touchdown the game squats as the athlete of the tuck video does on the sprung track, while the layouts in the
videos land on a soft mat and stand tall at once.

The renderers draw the figure with the pose tool's web folder (`poser/web`, or `TUMBLE_POSER_WEB`) in headless
Chromium through Playwright, and need Node, OpenCV for Python and ffmpeg.

Not in the repository, and needed only by the tools that use them: the source videos and their frames (the
comparisons with the real frames take `--frames DIR`; `realvsgame_all.py` cuts them from the videos in `--uploads DIR`
or `TUMBLE_UPLOADS`), the pose tool's web folder (`TUMBLE_POSER_WEB`) and the pose models (`TUMBLE_MODELS`).
`rebuild.py` and the engine and game checks need none of them.

## Who owns which clip

Built here: `whip`, `whip_from_round_off`, `whip_to_salto`, `double_back_tuck`, `back_layout`, `half_twist`,
`full_twist`, `one_half_twist`, `double_full`, `back_tuck`, `back_pike`, their exits, `parts`, `twist_poses`,
`fall_over`, and `triple_back_tuck` (the knees; the motion seen from the side is the big-skill work's).

Read here but built elsewhere, committed as they were published on 2026-12-23 so that a clone can rebuild:
`round_off`, `back_handspring`, `back_handspring_from_round_off` (round-off work) and `double_layout`,
`double_layout_to_whip`, `double_layout_short`, `double_layout_over`, `whip_after_double_layout`,
`whip_after_short`, `handspring_after_over`, `reference/triple_back_tuck_as_traced` (big skills; their builders
are in the shared folder under `anim/big/`). If one of them changes, rerun `dbt.py --ends` and `parts.py`.
`triple_back_tuck` itself is made here from that traced clip by `cowboy.py` (knees apart).

## Limits to know

* The clips were checked on stills and numbers only. The films of them were made for Mads to judge the motion.
* `double_back_tuck_short` and `double_back_tuck_over` have no video example. `fall_over` is timed after one filmed
  fall (when the seat and the back reach the mat); its poses are keyed by hand.
* `back_tuck` and `back_pike` take their shape in the air from standing saltos; their takeoff is the layout's,
  cut down to the angular momentum a single needs.
* Mid-flight the athlete in the twist videos turns 400 degrees per second. With the model's body the clips
  reach 325 to 345: the model's inertia changes less between arms up and arms in than his does.
* Rights to motion taken from broadcast and instructional footage have not been checked.
* An arm that is out to the side is kept in front of the body's plane (`pose3d.shoulder_angles`), because the
  engine's shoulder angles are not defined straight out to the side. Near the horizontal a clip's arm can
  therefore be up to 15 degrees in front of where the athlete's is. The hold fades out toward the vertical. Until
  2026-12-23 it was switched off at once, which made the full twist's right arm jump 16 degrees in one frame.
