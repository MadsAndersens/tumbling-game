# Clean kit and shoulder correction

`build.sh <figure.glb> <out dir> [work dir]` turns a glb from `make_figure.py` into the pair the game loads:
`gymnast.glb` and `shoulder_correction.bin`. The two belong together (the .bin lists vertices of that glb).
Takes about 1.5 minutes on 4 cores.

    python3.13 -m venv venv
    venv/bin/pip install bpy==5.3.1 numpy scipy pillow trimesh rtree xatlas scikit-image fast-simplification networkx
    PYTHON=venv/bin/python tools/blender/build.sh plain.glb out

Blender runs as the `bpy` Python module: no window, no GPU, no Blender installation.

| Step | What |
|---|---|
| `cut_kit.py` | cuts singlet and shorts out of the full body surface along `make_figure.kit_regions`, 3.5 / 6 mm out, bakes the textures (no Blender) |
| `relax_shoulder.py` | Blender's Corrective Smooth on the skinned body round the shoulders, for frames of three clips and 84 random arm poses; the singlet is laid on the relaxed skin |
| `fit_correction.py` | fits those shapes as offsets driven by the arm's rotation, writes the .bin (read by `game/src/shoulder_fix.cpp`). `--check` leaves each set out once |
| `export_glb.py` | puts the kit into a copy of the glb and reads it back |
| `game_skin.py`, `dressed.py` | the game's skinning in numpy; the kit tied to the skin |

`game_skin.py` mirrors `bone_pose.hpp` and the bone loop in `game/src/scene.cpp`: change them together.
`SHOULDER_REF` is the same reference as in `scene.cpp`, and the correction needs it.
`clips/` holds the clips it was fitted on (2026-12-22); `TUMBLE_CLIPS` points at another folder.

Distance to Blender's shape with that set left out of the fit (99th percentile over the shoulder vertices):

| | without | with | worst pose |
|---|---|---|---|
| whip | 43.7 mm | 4.1 mm | 5.6 mm |
| double back | 40.4 mm | 4.3 mm | 5.4 mm |
| round-off | 54.5 mm | 12.5 mm | 18.6 mm |
| random arms | 55 to 57 mm | 8.9 mm | 45.7 mm |
| random arms overhead | 74.0 mm | 12.8 mm | 22.4 mm |

Tried and dropped: Blender's cloth simulation (tight fabric slides off or goes through the body), and new skin
weights alone (closes about 40 % of the gap).
