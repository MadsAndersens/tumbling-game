#!/bin/bash
# Rebuild everything in out/: exporter, skeleton + clips from the physics, the
# glb, the checks and the preview page. Needs cmake, a C++17 compiler, Python 3
# (numpy scipy scikit-image trimesh fast-simplification rtree) and Node (for the preview).
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release > /dev/null && cmake --build build -j > /dev/null
mkdir -p out
./build/export_rig out/skeleton.json --poses out/reference_poses.json
# single skills start from the measured touchdown speeds the physics validation uses
./build/export_rig out/skeleton.json --anim out/back_layout.json --speed 4.46 back_layout
./build/export_rig out/skeleton.json --anim out/double_back_tuck.json --speed 4.83 double_back_tuck
./build/export_rig out/skeleton.json --anim out/double_full.json --speed 4.5 double_full
# twisting with the arms wrapped in front of the chest: our own motor program on
# top of the physics full_twist takeoff (parameters from twist_clips --search)
./build/twist_clips out/full_twist.json layout_full contactTwist=51.1 bend=0.044 openAngle=5.869 tWrap=0.077 unwrapLead=0.193 armLag=0.100
./build/twist_clips out/double_full_wrap.json layout_double contactTwist=107.8 bend=0.091 openAngle=5.326 tWrap=0.006 unwrapLead=0.370 armLag=0.067
# twisting tuck: hips ~86 deg (open tuck), forearms crossed in front of the chest, hands flat
# against it, head neutral. Needs a faster entry (5.2 m/s) than the back tuck: open hips slow the somersault.
./build/twist_clips out/twisting_tuck.json tuck_full tuckBase=1 speed=5.2 contactTwist=100 bend=0 openAngle=5.6 unwrapLead=0.25 cutAfter=0.35 \
  hipFlex=1.5 kneeFlex=2.0 armFlex=0.3 armAdd=0.1 elbowFlex=2.1 armRot=-1.4 wristFlex=0.4 neckFlex=0.1
CLIPS="reference_poses=out/reference_poses.json back_layout=out/back_layout.json double_back_tuck=out/double_back_tuck.json double_full=out/double_full.json full_twist=out/full_twist.json double_full_wrap=out/double_full_wrap.json twisting_tuck=out/twisting_tuck.json"
python3 tools/make_figure.py out/skeleton.json out/gymnast.glb $(for c in $CLIPS; do echo --anim $c; done) --report out/figure_report.json
python3 tools/check_figure.py out/gymnast.glb $CLIPS | tee out/checks.txt
if command -v npm > /dev/null; then
  (cd viewer && npm install --silent && npx esbuild main.js --bundle --minify --format=iife --outfile=bundle.js --log-level=warning)
  python3 viewer/build_html.py viewer/template.html viewer/bundle.js out/gymnast.glb out/gymnast_preview.html
fi
