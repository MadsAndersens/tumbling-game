#!/usr/bin/env bash
# Only the maintainer, last step before a release is published:
#   packaging/sign_update.sh dist     writes dist/update.txt, which goes on the release with the other files
#   packaging/sign_update.sh key      once: makes the key
# The game's "Update game" button installs only what is in a list signed with this key.
# Keep a copy of the key somewhere safe, and never in the repository: without it the
# games out there can't be updated from inside any more, and whoever has it can write updates.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
# (the folder has the name the game had when the key was made)
key=${TUMBLE_RELEASE_KEY:-$HOME/.config/power-tumbling/release.key}
inc=${TUMBLE_PUBLIC_KEY:-$root/game/src/update_key.inc}
tool=$(mktemp -d)
trap 'rm -rf "$tool"' EXIT
cc -O2 -c "$root/game/third_party/monocypher/monocypher.c" -o "$tool/monocypher.o"
c++ -std=c++17 -O2 "$root/packaging/sign_update.cpp" "$tool/monocypher.o" -o "$tool/sign"
if [ "${1:?key, or the folder with the finished files}" = key ]; then
  [ ! -e "$key" ] || { echo "There is a key already: $key" >&2; exit 1; }
  mkdir -p "$(dirname "$key")"
  (umask 077; "$tool/sign" key "$key" "$inc")
  echo "Private key: $key (make a copy, share it with nobody)"
  echo "Public key:  $inc (commit it)"
  exit
fi
version=$(sed -n 's/^project(tumbling_game VERSION \([0-9.]*\).*/\1/p' "$root/game/CMakeLists.txt")
files=()
for f in Open-Power-Tumbler-Setup.exe Open-Power-Tumbler.dmg Open-Power-Tumbler.deb Open-Power-Tumbler-linux.tar.gz; do
  if [ -f "$1/$f" ]; then files+=("$1/$f"); else echo "Not there: $1/$f. Players who have that one will see no update." >&2; fi
done
"$tool/sign" sign "$key" "$inc" "$version" "$1/update.txt" "${files[@]}"
cat "$1/update.txt"
echo "The release must have the tag v$version, and these files under these names."
