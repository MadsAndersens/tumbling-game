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

## What is in the figure

* **Body** (`tools/makehuman.py`, `tools/fit_makehuman.py`): the MakeHuman
  hm08 base mesh (CC0, see `assets/makehuman/README.md`), blended to a young,
  muscular, lean male (muscle 0.7, weight 0). Each vertex is attached to the
  nearest bone (capsule distance, smoothed over the mesh) and moved with that
  bone's affine map from MakeHuman's joints onto the physics bind frames, so
  limb lengths and joint centres are exactly the physics ones. Loop-subdivided
  once: 107k triangles. Face, ears, fingers and eyes come with it. The old
  procedural body is still available (`make_figure.py --body procedural`).
* **Sized by the physics**: girths (not lengths) are scaled until voxel volume
  x Dempster density equals the de Leva mass. Trunk and each arm chain are
  calibrated as groups (de Leva splits them at skin landmarks, not at our
  joints). Scales: trunk 1.15, thigh 1.17, shank 1.00, foot 1.32, arm 1.05,
  head 1.03. Densities are from Winter (2009), quoted from memory (**verify**).
* **Clothes** (separate meshes, so they can be swapped): singlet, shorts and
  hair are offset shells of the body (2.5 mm singlet, 6-22 mm shorts flaring
  to the hem, 7 mm hair), each skinned with the weights of the nearest body
  point. Skin fully under the kit is not drawn, so it can't poke through in a
  tuck. Armholes follow the arm's skin weights, so the shoulder moves out of
  the armhole instead of tearing it. Colours, cut and hairline are
  **guesses**; change them in `KIT` in `tools/shape.py`.
* **Bind pose**: A-pose (arms 60 deg out, legs 7 deg apart), defined in C++
  as `tumble_figure::bindPose()`.
* **Helper bones** (8, not in the physics): shoulders, elbows, hips and knees
  take half the limb's swing and the full twist. Computed from the physics
  frames by the same header.
* Primitives in the glb: body (with eyes), singlet, shorts, hair; 24 bones,
  4 weights per vertex.

## Clips in the glb (preview only; the game drives the bones from the sim)

| clip | source | result |
|---|---|---|
| reference_poses | physics poses | bind, standing, arms up, tuck, pike, arch, twist wrap |
| back_layout, double_back_tuck, double_full | the physics as is | measured takeoff speeds |
| **full_twist** | `apps/twist_clips` | arms wrap in front of the chest; 0.97 somersault, 1.02 twist, lands |
| **double_full_wrap** | `apps/twist_clips` | same, 0.95 somersault, 1.91 twists, lands 0.24 m off |
| **twisting_tuck** | `apps/twist_clips` | open tuck (hips ~86 deg flexed, knees ~115), forearms crossed in front of the chest with hands flat on it, head neutral; 0.96 somersault, 1.01 twist, lands. Needs a 5.2 m/s entry (see below) |

The physics' own FullTwist/DoubleFull programs drop the arms to the sides;
real tumblers wrap them in front of the chest. Until the physics changes,
`twist_clips` runs the physics' full-twist takeoff, then takes over the motor
with a chest wrap (left arm first, right arm a little later, slight lateral
bend), unwraps before landing and kicks out. Its technique numbers came from
a random search (`--search`) for 1 somersault + N twists and a stable landing.

Twisting tuck (changed after Mads' feedback: hips more open, hands not
pointing outwards). The open tuck has a larger somersault inertia than the
back tuck, so at the back tuck's 4.46 m/s entry it under-rotates and lands on
the head; 5.2 m/s works (a guess at a fast round-off/flick entry, not
measured). Arms crossed on the chest twist much faster than the old wrap:
contact twist 100 deg/s now gives one twist (was 145). It still only twists
if most of the twist starts on the floor; mostly aerial twisting stays at ~0.
The clip is cut 0.35 s after touchdown because the sim's landing then sinks.
These are physics findings, not figure ones.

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
* Skinned volume change from bind: standing -2.0%, arms up -3.1%, tuck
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

## Known gaps and next steps

1. Tuck/pike volume loss (12% / 8%): add dual-quaternion skinning in the
   game's vertex shader (about 30 lines of GLSL) or corrective blend shapes.
2. Twist-axis inertia of the mesh is 21% under de Leva (see above). If it
   matters visually, widen the trunk and narrow its depth in the fit.
3. Kit edges are slightly ragged at the neck and armholes, and the hair is a
   short cap. A texture-based kit (UV-mapped singlet) would give clean edges;
   needs UVs, which the MakeHuman mesh has but the pipeline drops.
4. Faces are MakeHuman's default with a skin colour guess; no textures.
5. Twisting clips are our own motor program, not the physics' skills. When the
   physics' FullTwist/DoubleFull change to a chest wrap, drop `twist_clips`.
6. No self-collision. Female body not done.
