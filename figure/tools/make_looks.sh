#!/bin/bash
# Everything the game's dressing room needs, into out/looks: the woman, and the heads to choose from.
#   make_looks.sh <dir with the downloaded avatars>      <avatar>.glb from huggingface.co/datasets/codepawl/rocketbox-avatars-glb
#                                                        (engine/ files, MIT); only the ones listed below are needed
# About five minutes. out/gymnast.glb (the man) must be there; it is only read.
set -euo pipefail
cd "$(dirname "$0")"
src="$1"; tmp="${2:-$(mktemp -d)}"; py="${PYTHON:-python3}"; out=../out/looks
mkdir -p "$out" "$tmp/woman" "$tmp/avatars"
export FIG_RB_MODEL=sports_female_01 FIG_SKELETON="$tmp/skeleton.json"
"$py" woman_skeleton.py ../out/skeleton.json "$FIG_SKELETON"
if [ ! -f "$tmp/woman/gymnast.glb" ]; then
  "$py" make_figure.py "$FIG_SKELETON" "$tmp/plain.glb"
  "$py" level_feet.py "$tmp/plain.glb" "$tmp/plain.glb"
  PYTHON="$py" bash blender/build.sh "$tmp/plain.glb" "$tmp/woman"
fi
"$py" strip_kit.py "$tmp/woman" "$out" woman
unset FIG_RB_MODEL FIG_SKELETON
man=../out/gymnast.glb; woman="$tmp/woman/gymnast.glb"
"$py" make_heads.py --own "$man" man "$out"
"$py" make_heads.py --own "$woman" woman "$out"
head() {   # name, avatar
  local body="$man"; [[ $1 == woman* ]] && body="$woman"
  "$py" -I rocketbox_hf.py "$src/$2.glb" "$1" "$tmp/avatars"
  "$py" make_heads.py "$body" "$1" "$1" "$out" "$tmp/avatars" ${SHEET:-}
}
export -f head; export man woman src tmp py out
xargs -P3 -L1 bash -c 'head $0 $1' <<'LIST'
man_messy male-adult-01
man_afro male-adult-04
man_mohawk male-adult-08
man_ginger male-adult-11
man_clean sports-male-02
man_dreads sports-male-03
woman_ponytail female-adult-01
woman_dark female-adult-11
woman_fringe female-adult-12
woman_short female-adult-13
woman_curls female-party-02
woman_sport sports-female-02
LIST
