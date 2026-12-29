# Gymnast figure (version 2)

A skinned 3D figure of the male tumbler whose skeleton **is** the physics body:
16 bones, one per de Leva segment in `tumble::Seg` order, with the same joint
centres and segment axes. The physics produces every segment's world frame
each step, so drawing the figure needs no animation clips and no retargeting:

```
skinMatrix[i] = World_i(t) * inverse(Bind_i)          // include/tumble_figure/bone_pose.hpp
```

Physics is the animation. Clips in the glb are only for previewing.

## Why this approach

| Option | Verdict |
|---|---|
| **Rig = physics segments, mesh in glTF, bones set from the sim every frame** (this) | Chosen. Exact match between what you see and what is simulated, no retargeting, any skill or crash the physics produces looks right automatically. glTF 2.0 is the standard interchange format: Blender imports and exports it, and C++ loaders exist (cgltf, tinygltf). |
| Blender-authored animation clips per skill | Rejected for the body motion: clips would fight the physics (a clip of a layout can't show an under-rotated one). Fine later for non-physics extras (salute, waving, face). |
| Off-the-shelf rigged character (Mixamo, MakeHuman/MPFB) | Good source of a nicer mesh later, but their skeletons have 50+ bones with different joint centres and axes; you would retarget every frame and the limbs would not match the physics lengths. v2 uses only the MakeHuman **mesh** (CC0), refitted and re-skinned to this rig; its skeleton is not used. |
| Procedural capsules only | Already what the stick replay does; fine for debugging, not for a game. |

The mesh is built by script (Python, no Blender needed) so it can be rebuilt
whenever the physics body changes (height, mass, segment lengths).
To make it look better, import `out/gymnast.glb` into Blender, sculpt or
replace the mesh while keeping the 24 bones and their names, and export glTF
again. Blender is optional, not required.

## What is in the figure (v5, 2026-12-22)

v5 replaces the self-sculpted body with a ready-made scanned-texture human: Microsoft
Rocketbox `Sports_Male_01` (MIT, see `assets/rocketbox/README.md`). `--body rocketbox` is
the default in `tools/make_figure.py`; `--body makehuman` still builds v4.

* **Body** (`tools/fit_rocketbox.py`): the avatar's mesh is placed per physics segment
  (lengths and joint centres from the physics; `RB["girth"]` adds a little arm and leg
  girth), Loop-subdivided twice, and keeps the artist's skin weights summed per physics
  segment (Biped Neck/Head/face bones -> head, Spine2/clavicles -> thorax, Spine/Spine1 ->
  abdomen), then the same shoulder spread, chain-only (DQS) and helper split as v4.
  The avatars stand palms down and the physics bind has the thumbs forward, so the forearm is
  turned about its own axis on the way, none at the elbow and all at the wrist (`pronate`);
  taken up in the wrist alone, those 111 to 121 degrees wrung it thin.
* **Textures**: the avatar's own photo textures, packed into one 4096x2048 atlas (body left,
  head right): baseColor (alpha = baked thinness/SSS mask), its normal map, and ORM (baked
  AO, roughness from its specular map). Hair, eyes and mouth are in the head mesh and
  texture, so v5 has no `hair` or `eyes` primitives.
* **Kit**: singlet and shorts cut straight out of the body surface (`tools/blender/cut_kit.py`),
  offset at least 3.5 and 6 mm and pulled straight over hollows (`stretched`), with the skin's own weights; skin well
  under them is hidden. The game adds the looseness (`kDrape`).
* **Shoulder correction**: `out/shoulder_correction.bin` belongs to `out/gymnast.glb`. Always copy,
  replace and commit the two together: the file lists vertices of that one glb. `tools/blender/build.sh`
  makes both from a glb written by `make_figure.py`; see `tools/blender/README.md`.
  `make_all.sh` runs it (numpy only, no Blender).
* **Trunk and legs** (2026-12-26, `tools/muscle_sculpt.py`): the man's waist is taken in and his back, stomach, thighs
  and calves get more shape. Sizes are by eye [GUESS]. `TRUNK_SCULPT` scales it.
* **The woman's body** (2026-12-28): she shares the man's skeleton, so her shoulders are as far apart as his. She has her
  own tables in `muscle_sculpt.py`: slimmer arms with a deltoid that ends, a wider ribcage and waist, fuller thighs. Arm
  and waist girths follow measured female gymnasts (source in the file), the rest is by eye [GUESS]. The relief of the
  avatar's own sports top is levelled (`level_own_top` in `make_figure.py`), so it does not show through a leotard.
  Her arms are 7% shorter than the man's (`kWomanArm` in `bone_pose.hpp`, hands 5%, by eye [GUESS]): `make_looks.sh` builds
  her on the skeleton `woman_skeleton.py` writes, and the game moves the drawn arms to fit (`style::womanArms`).
  The women's avatars stand leaning back: their shoulder joints are 6 cm behind the hips (the men's 2.5 cm), while the
  skeleton has them straight above. `upright` in `fit_rocketbox.py` lines her upper body up from the waist, or her arms
  hang in front of her chest and shoulder blades. So her head is 6 cm further forward too: her neck cut in
  `make_heads.py` (`CUT`) has to match the one in `game/src/wardrobe.cpp`.
  The shoulder correction smooths her hanging arm far less than the man's (`RELAX_HANG` in
  `blender/relax_shoulder.py`), or the shoulders come out rounded off. `patch_holes` closes a triangle missing under
  each arm of the source avatar.
* **Skin tone** (2026-12-26): slow differences in the photo texture are evened towards the neck's tone, so the body is not
  blotched under hall lights (`FIG_EVEN`, 0.8 man, 0 woman).
* **Face shapes** (2026-12-26): `FACES` in `fit_rocketbox.py` turns the avatar's own face bones into closed eyes and
  effort. They ride on the hand's two morph targets (flat = closed eyes, fist = effort), as no vertex needs both.
  `make_heads.py` gives the other heads the same.
* **Feet** (2026-12-24, `tools/level_feet.py`): the fit lays the line from the ankle to the tip of the
  toes, which slopes down, along the foot's level axis, so the whole foot came out turned up by
  26 deg in every pose. The tool turns it back about the ankle joint and gives it the height
  (ankle joint 6.75 cm over the sole) and length of the physics foot. Vertices keep their number
  and order, so the shoulder correction stays right. It leaves a figure that is right alone.
* **Toes** (2026-12-22): two visual-only bones (24 toe_l, 25 toe_r) at the ball of each foot,
  weighted from the avatar's Toe0 bones. The physics has one foot segment, so
  `bone_pose.hpp` bends them itself (`toeBend`): when the heel lifts with the ball of the foot
  down, the toes stay flat on the floor (up to 60 deg). `skinMatrices(k, bind, floorZ,
  toeOverride)` takes the floor height and optional explicit angles. The joints are the same for
  every figure (`kToes`, and `TOES` in `tools/blender/game_skin.py`); level_feet.py puts them into
  the glb and checks the header.
* **Collarbones** (bones 26 clav_l, 27 clav_r, visual only): children of the thorax at the
  sternoclavicular joint, weighted from the avatar's Clavicle bones plus the skin between the
  neck and the shoulder joint (`settle_shoulders`, `add_clavicles`). `bone_pose.hpp`
  `clavRot()` raises them with the arm (0.33 rad per rad of arm elevation past 0.5 rad, at most
  0.55) and brings them forward when the arm reaches forward, so the shoulder shrugs with the
  arms overhead instead of leaving a lump beside the head. The clips in the glb carry the same
  toe and collarbone rotations (python mirror in make_figure.py; check_figure compares all 28).

The v4 notes below describe the MakeHuman build.

## v4 (MakeHuman body)

* **Body** (`tools/makehuman.py`, `tools/fit_makehuman.py`): the MakeHuman
  hm08 base mesh (CC0, see `assets/makehuman/README.md`) shaped as an elite
  power tumbler: macro muscle 0.85, weight 0, plus MakeHuman 2 detail targets
  (`ATHLETE`: inverted-triangle torso, lats, delts, arms, quads, calves, flat
  chest and stomach, thick neck; CC0, in `assets/makehuman/mh2_targets/`) and a
  few hand-sculpted bumps (`SCULPT`: high trapezius, capped deltoids). Fitted
  per bone onto the physics bind frames, so limb lengths and joint centres are
  exactly the physics ones. Loop-subdivided once (107k triangles) with UVs
  carried per corner (`tools/uvmesh.py`).
* **Sized by the physics, then made to look right**: girths are calibrated so
  voxel volume x density = de Leva mass, then `VIS_GIRTH` makes the arms, legs,
  chest and head look like an elite tumbler's (upper arm x1.20, forearm x1.16,
  shank x1.12 ...; waist and hips slightly slimmer). So the visible mesh is a
  little heavier than the physics body. That is on purpose: QA v4 found the
  de Leva shape read as "a slim teenager", and Mads allowed trading strict
  realism for a natural look. The physics masses and inertias don't change.
* **Textures** (all procedural, baked per texel; `tools/bake.py`):
  `tools/skin.py` makes the body maps in MakeHuman's UV set (2048).
  * baseColor: skin tone with variation, redder knees, elbows, knuckles and
    cheeks, lips, brows, nails, stubble, scalp shadow and fine limb hair.
    Alpha is a subsurface/thinness mask (ears, nose, fingers).
  * normal: muscle definition, the high-pass of a more defined MakeHuman
    shape, plus skin micro-relief and knuckle creases.
  * ORM: SDF ambient occlusion and roughness.
* **Kit and hair** (`tools/cloth.py`):
  * The singlet, shorts and hair are offset shells of the body. Only the
    outer face is kept, so cut surfaces can't poke out in extreme poses.
  * Each is UV-mapped with xatlas and gets baked 1024 maps.
  * The kit design is generic and uses no brand or flag: a white singlet with
    navy side panels, red piping and navy binding, and short red shorts with
    a waistband, seams and hem stitching.
  * The hair is a short cut with volume on top and faded sides. Its hairline
    (`HAIRLINE_*` in `tools/shape.py`) is feathered by alpha MASK.
  * The cut is set in `KIT` and `kit_regions` in `make_figure.py`.
* **Eyes**: spheres with MakeHuman's CC0 iris (shifted to hazel brown).
* **Bind pose**: A-pose (arms 60 deg out, legs 7 deg apart), defined in C++
  as `tumble_figure::bindPose()`.
* **Helper bones** (8, not in the physics): shoulders, elbows, hips and knees
  take half the limb's swing and the full twist.
  In the game the shoulder is different: with the arms overhead the upper arm is
  turned up to ~160 deg about its own axis, and all of that at one joint wrings
  the skin into a thin neck. `skinMatrices(..., &armTurn)` therefore takes 55% of
  the turn off the upper arm bone; the vertex shader gives it back from the
  shoulder (none) to 90% of the way to the elbow (all), and the shoulder helper
  takes half of the rest. `tools/blender/game_skin.py` mirrors it: change both,
  then rebuild the shoulder correction.
* **glb contract** (agreed with the game): primitives body, singlet, shorts,
  hair, eyes; each has TEXCOORD_0, TANGENT (B = w cross(N,T), points up the
  image, OpenGL green-up normal maps), baseColor (sRGB), normal, and one ORM
  texture used as occlusion and metallicRoughness. 24 bones, 4 weights per
  vertex. Every vertex blends only chain neighbours parent-helper-child, so
  DQS works.

## Clips in the glb (preview only; the game drives the bones from the sim)

Built against the v3 physics (Kane's method, torque-driven legs), each element
started from the touchdown state the physics validation uses.

| clip | source | notes |
|---|---|---|
| reference_poses | physics poses + figure | bind, standing, arms up, tuck, pike, arch, twist wrap. Tuck: hands grip the outside of the shins, elbows wide, knees apart (from Worlds footage; arm angles by search, figure only). Twist wrap = the physics' own wrap angles |
| round_off | physics | cut 0.2 s into the handspring (the physics can't chain round-off -> handspring yet) |
| back_handspring, whip | physics | entry 4.8 m/s; cut 0.25 s into the following layout |
| back_tuck, back_layout, full_twist, double_full | physics | entry 4.46 m/s (Yeadon & King touchdown). full_twist/double_full use the physics' arm wrap (forearms crossed) |
| double_back_tuck | physics | entry 4.83 m/s |
| twisting_tuck | `apps/twist_clips tuck_sim` | the physics' full twist (its wrap, unwrap, spotting, landing) with the legs held in an open tuck: hips ~82 deg, knees ~118 deg, knees apart. 0.95 somersault, 0.98 twist, lands |

Removed: the v2 full_twist/double_full_wrap clips (own arm program): the v3
physics now wraps the arms itself.

Known look problems that come from the physics, not the figure: the arm wrap
passes a forearm across the face; in the twisting tuck the physics' unwrap
throws the arms out sideways early (real tumblers keep them in until the
landing); the double full lands hands-down.

The preview draws the track and a landing mat that dent where the feet and
hands go below the surface (the physics' foam and sole springs let them sink
5-20 cm), instead of letting the feet pass through a flat floor.

## Checks (`out/checks.txt`, `out/figure_report.json`)

Mass properties of the mesh against the physics body (A-pose):

| quantity | physics (de Leva) | mesh | difference |
|---|---|---|---|
| mass (kg) | 62.00 | 60.69 | -2.1% |
| COM height (m) | 0.968 | 0.947 | -21 mm |
| whole-body inertia, cartwheel axis x (kg m²) | 10.92 | 10.63 | -2.7% |
| whole-body inertia, somersault axis y (kg m²) | 9.23 | 9.43 | +2.2% |
| whole-body inertia, twist axis z (kg m²) | 1.94 | 1.54 | -21% |

Somersault and cartwheel inertia are within 3%. Twist-axis inertia is 21%
low: the MakeHuman torso is deeper front-to-back and narrower than de Leva's
mass distribution implies, and the trunk mass sits differently (mesh pelvis /
abdomen / thorax 10.7 / 5.3 / 10.7 kg vs physics 6.9 / 10.1 / 9.9). v1's
procedural body was within 4% on all three axes. The physics keeps using de
Leva, so this only affects how the figure looks, not how it twists.

Rig and skinning:

* glTF bones match the physics segment frames to 0.14 mm and 3e-7
  (rotation matrix), all clips.
* C++ `skinMatrices()` and the glb agree to 2.2e-5 for all 24 bones in 7 poses.
* Helper bones never jump: largest frame-to-frame turn 25 deg vs 21 deg for
  the fastest physics joint at 60 fps (the arm wrap is fast).
* Shoulders: the thorax/upper-arm skin blend is spread over ~12 cm along the
  arm (was ~2 cm) to soften the armpit crease with the arms overhead. It is
  better but still a linear-blend-skinning collapse. The game now uses
  dual-quaternion skinning by default, which fixes it. DQS needs two things,
  both in place: every vertex (clothes included) blends only chain neighbours
  (parent-helper-child, so no blended pair is more than ~90 deg apart), and the
  game aligns each bone's quaternion hemisphere with its parent's along that
  chain once per frame, with no per-vertex sign test. It costs some volume in other poses (standing -4.3%).
* Skinned volume change from bind (see out/checks.txt for current values): standing -2.0%, arms up -3.1%, tuck
  -11.9%, pike -8.4%, arch -0.1%, twist wrap -2.4%. The tuck and pike losses
  are larger than v1's (3%) because the denser mesh folds more at hip and
  knee with linear blend skinning. Dual-quaternion skinning or corrective
  shapes would fix it (next steps).

Finding for the physics: in `tuckPose()` and in the simulated double back
tuck, the palms never come closer than about 20 cm to the shin axis. Tumblers
grab their shins.

## Use from the C++ game

```cpp
#include "tumble_figure/bone_pose.hpp"
const auto bind = tumble_figure::bindFrames(body);          // once
auto M = tumble_figure::skinMatrices(sim.kinematics(), bind);  // every frame: 24 column-major mat4
glUniformMatrix4fv(uBones, tumble_figure::kNumBones, GL_FALSE, M[0].data());
```

Load `gymnast.glb` with cgltf (single header). Draw all four primitives with
the same 24 skin matrices; read POSITION, NORMAL, JOINTS_0, WEIGHTS_0, the
indices, and COLOR_0 on the body. Mesh positions in the glb are Y-up
(glTF convention). The physics frame is Z-up, so either use the glb's node
transforms or apply the fixed rotation `(x, y, z)_phys -> (x, z, -y)_glTF`.

## Rebuild

```bash
tools/make_all.sh     # exporter, clips, glb, checks, out/gymnast_preview.html (~90 s)
```
Needs CMake, C++17, Python 3 with numpy, scipy, scikit-image, trimesh and
fast-simplification and rtree, and Node for the preview. Builds against `../code`
(unchanged). Clips use the measured touchdown speeds the physics validation
uses (layout 4.46 m/s, double back 4.83, double full 4.5). The default
round-off → back handspring entry currently crashes in the physics, so it is
not exported.

The woman and the heads for the game's "Your tumbler": `tools/make_looks.sh <avatar dir>` (about five
minutes, see its first lines), into `out/looks/`.

## Known gaps and next steps

1. Tuck/pike volume loss (12% / 8%): add dual-quaternion skinning in the
   game's vertex shader (about 30 lines of GLSL) or corrective blend shapes.
2. Twist-axis inertia of the mesh is 21% under de Leva (see above). If it
   matters visually, widen the trunk and narrow its depth in the fit.
3. Arms overhead: the armpit skin folds (QA v4). Kit edges are still a bit
   uneven at voxel scale (3 mm).
4. The face is MakeHuman's default with procedural texture: fine at the game
   cameras, clearly CG in close-up.
5. Twisting clips are our own motor program, not the physics' skills. When the
   physics' FullTwist/DoubleFull change to a chest wrap, drop `twist_clips`.
6. No self-collision.

## People of the hall

`out/props/people.bin` holds everybody the game shows in the hall (45 Rocketbox avatars with two levels of detail, clothing masks and motion clips), made by `tools/hall_people.py` from the files named in `assets/rocketbox/README.md`; `tools/hall_people.txt` lists them. The static glbs below were used before it.

## Hall props (static people)

`out/props/*.glb` are six static Microsoft Rocketbox people (MIT, see `assets/rocketbox/LICENSE.md`) for the hall, made by `tools/props.py` from the Rocketbox FBX (assimp → glb). The bind mesh is posed with the avatar's own skin weights and baked, so they have no skin. Each is one primitive: POSITION, NORMAL, TEXCOORD_0, one baseColor texture (1024 atlas; PNG with alpha MASK where there are hair cards, otherwise JPEG). Y-up, feet at y = 0, facing +Z, centred on x/z. 6.7–9k triangles, 2.2 MB total.

- Standing, arms down: `coach_m_blue`, `coach_m_red`, `coach_f_hoodie`, `official_m_suit`.
- Seated judges: `judge_f_seated`, `judge_m_seated`. Seat at about y = 0.41, wrists at about y = 0.73–0.78 and z = 0.3, so a table top at about 0.70 m with its near edge at z ≈ 0.15 fits. No chair or table is included.

Rebuild one: `python3 tools/props.py <Avatar>.glb <Avatar>/Textures <tag> out/props/<name>.glb standing|seated`.
