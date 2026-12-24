#!/bin/bash
# Clean kit + shoulder correction for a figure from make_figure.py.
#   build.sh <figure.glb> <out dir> [work dir]     writes <out dir>/gymnast.glb and <out dir>/shoulder_correction.bin
# numpy/scipy/trimesh only (no Blender). <figure.glb> must not be the output file.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
src="$1"; out="$2"; work="${3:-$(mktemp -d)}"; py="${PYTHON:-python3}"
mkdir -p "$out" "$work"
if [ "$src" -ef "$out/gymnast.glb" ]; then echo "input and output are the same file" >&2; exit 1; fi
"$py" "$here/cut_kit.py" "$src" "$work"
pids=()
for set in round_off:5 whip:4 double_back_tuck:5 rand1 rand2 rand3 game1 game2; do
  "$py" "$here/relax_shoulder.py" "$src" "$work" "$set" & pids+=($!)
  if [ ${#pids[@]} -ge 3 ]; then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
done
for p in "${pids[@]}"; do wait "$p"; done
"$py" "$here/fit_correction.py" "$src" "$work" "$out/shoulder_correction.bin" --check
"$py" "$here/export_glb.py" "$src" "$work" "$out/gymnast.glb"
