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
