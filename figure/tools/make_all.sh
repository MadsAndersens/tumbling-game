#!/bin/bash
# Rebuild everything in out/: exporter, skeleton + clips from the physics, the
# glb, the checks and the preview page. Needs cmake, a C++17 compiler, Python 3
# (numpy scipy scikit-image trimesh fast-simplification rtree xatlas pillow networkx) and Node (for the preview).
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release > /dev/null && cmake --build build -j > /dev/null
mkdir -p out
./build/export_rig out/skeleton.json --poses out/reference_poses.json
# Single elements from the touchdown states the physics validation uses (code/tools/tune_all.sh).
# round_off, back_handspring and whip are cut 0.2-0.25 s into the next element (the physics
# can't chain round-off -> handspring yet; whip -> layout bounces on landing).
YK="--speed 4.46 --set 0.startVz=-0.67"
./build/export_rig out/skeleton.json --anim out/round_off.json --speed 5.0 --until 1 --tail 0.2 round_off back_handspring back_layout
./build/export_rig out/skeleton.json --anim out/back_handspring.json --speed 4.8 --set 0.startVz=-0.4 --until 1 --tail 0.25 back_handspring back_layout
./build/export_rig out/skeleton.json --anim out/whip.json --speed 4.8 --set 0.startVz=-0.4 --until 1 --tail 0.25 whip back_layout
./build/export_rig out/skeleton.json --anim out/back_tuck.json $YK back_tuck
./build/export_rig out/skeleton.json --anim out/back_layout.json $YK back_layout
./build/export_rig out/skeleton.json --anim out/full_twist.json $YK full_twist
./build/export_rig out/skeleton.json --anim out/double_full.json $YK double_full
./build/export_rig out/skeleton.json --anim out/double_back_tuck.json --speed 4.83 --set 0.startVz=-0.27 double_back_tuck
# twisting tuck: the physics' full twist (its own arm wrap, unwrap, spotting and landing)
# with the legs held in an open tuck. Technique from: twist_clips ... tuck_sim --search
# Knees apart (hipAbd) as in elite footage. Result: 0.95 somersault, 0.98 twist, lands.
./build/twist_clips out/twisting_tuck.json tuck_sim tuckBase=1 startVz=-0.67 cutAfter=0.35 speed=4.431 contactTwist=34.4 \
  tWrap=0.137 wrapTime=0.207 hipFlex=1.425 kneeFlex=2.058 hipAbd=0.25 p.armLagTime=0.068 p.twistStart=0.146 p.unwrapLead=1.198
CLIPS="reference_poses=out/reference_poses.json round_off=out/round_off.json back_handspring=out/back_handspring.json whip=out/whip.json back_tuck=out/back_tuck.json back_layout=out/back_layout.json full_twist=out/full_twist.json double_full=out/double_full.json double_back_tuck=out/double_back_tuck.json twisting_tuck=out/twisting_tuck.json"
# make_figure.py writes the plain figure (old offset-shell kit, no shoulder correction). The game's
# figure is that glb passed through tools/blender/build.sh (kit cut from the skin + pose-driven
# shoulder correction), which writes out/gymnast.glb and out/shoulder_correction.bin TOGETHER.
python3 tools/make_figure.py out/skeleton.json out/gymnast_plain.glb $(for c in $CLIPS; do echo --anim $c; done) --report out/figure_report.json
python3 tools/check_figure.py out/gymnast_plain.glb $CLIPS | tee out/checks.txt
inputs() { python3 tools/blender/pair_inputs.py out/gymnast_plain.glb out/skeleton.json; }   # what the pair is made from
if ${BLENDER_PYTHON:-python3} -c "import bpy" 2> /dev/null; then
  PYTHON=${BLENDER_PYTHON:-python3} tools/blender/build.sh out/gymnast_plain.glb out
  inputs > out/shoulder_correction.src
elif [ "$(inputs)" != "$(cat out/shoulder_correction.src 2> /dev/null)" ]; then
  echo "WARNING: out/gymnast.glb + shoulder_correction.bin are STALE: the body, its weights or the kit cut changed" >&2
  echo "  but no Python with bpy was found (set BLENDER_PYTHON, see tools/blender/README.md). They were left as they were." >&2
else
  echo "note: out/gymnast.glb + shoulder_correction.bin are up to date (their embedded preview clips may be older; the game doesn't use them)" >&2
fi
if command -v npm > /dev/null; then
  (cd viewer && npm install --silent && npx esbuild main.js --bundle --minify --format=iife --outfile=bundle.js --log-level=warning)
  python3 viewer/build_html.py viewer/template.html viewer/bundle.js out/gymnast.glb out/gymnast_preview.html
fi
