#!/usr/bin/env bash
# Tries a finished download the way a player gets it: unpacked in a folder with
# spaces and an ø in its name, started from another folder, with a new home.
#   packaging/check.sh dist/power-tumbling-0.1.0-linux.tar.gz [picture folder]
# On Linux without a screen: under xvfb-run. A Windows download runs in Wine there,
# and by itself on Windows (Git Bash).
set -euo pipefail
pack=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/My gåmes ø" "$work/home" "$work/elsewhere" "$work/look" "${2:-$work/shots}"
shots=$(cd "${2:-$work/shots}" && pwd)
fail() { echo "FAILED: $*" >&2; exit 1; }
cd "$work/My gåmes ø"
case $pack in
  *macos.zip) ditto -x -k "$pack" .
    app="$PWD/Power Tumbling/Power Tumbling.app"; data="$app/Contents/Resources/data"; prog="$app/Contents/MacOS/Power Tumbling"
    codesign --verify --deep --strict "$app" || fail "signature"
    for a in arm64 x86_64; do lipo "$prog" -verify_arch $a || fail "no $a"; done
    ! otool -L "$prog" | tail -n +2 | grep -vE '^[[:space:]]+(/usr/lib/|/System/)|:$' || fail "needs a library a new Mac does not have"
    run=("$prog") ;;
  *windows.zip) unzip -q "$pack"
    data="$PWD/Power Tumbling/data"; prog="$PWD/Power Tumbling/Power Tumbling.exe"
    if [ "${OS:-}" = Windows_NT ]; then
      run=("$prog")
      # with nothing else on the PATH: starts, or says that this machine has no graphics
      PATH=/c/Windows/System32 "$prog" --bot 0.15 > "$work/first.txt" 2>&1 || /usr/bin/grep -q "OpenGL" "$work/first.txt" || fail "does not start by itself"
      if [ -n "${MESA_DIR:-}" ]; then   # software graphics
        cp "$MESA_DIR/opengl32.dll" "$(dirname "$prog")"
        export PATH="$MESA_DIR:$PATH"
      fi
    else run=(wine "$prog"); fi ;;
  *linux.tar.gz) tar xzf "$pack"
    data="$PWD/power-tumbling/data"; prog="$PWD/power-tumbling/power-tumbling"
    ! ldd "$prog" | grep -E 'not found|stdc|glfw' || fail "needs a library a new system may not have"
    run=("$prog") ;;
  *) fail "what is $pack?" ;;
esac
[ -z "$(find "$data" -name '*.wav')" ] || fail "contains the broadcast sounds"
[ -z "$(find . -name '.DS_Store' -o -name '._*')" ] || fail "contains Finder files"
! grep -aqF "$root" "$prog" || fail "the program names the folder it was built in"
cd "$work/elsewhere"
# nothing of this machine's settings but the screen
clean=(env -i HOME="$work/home" PATH="$PATH" DISPLAY="${DISPLAY:-}" XAUTHORITY="${XAUTHORITY:-}" CROWD_QUICK=1 WINEPREFIX="$work/wine" WINEDEBUG=-all)
[ "${OS:-}" != Windows_NT ] || clean=(env APPDATA="$(cygpath -w "$work/home")" CROWD_QUICK=1)
game() { "${clean[@]}" "${run[@]}" "$@" > "$work/out.txt" 2>&1 || { tail -20 "$work/out.txt"; fail "$*"; }; }
rel() {   # the folder as the program names it
  if [ "${run[0]}" = wine ]; then echo "Z:${1//\//\\}"
  elif [ "${OS:-}" = Windows_NT ]; then cygpath -w "$1"
  else echo "$1"; fi
}
[ "${run[0]}" != wine ] || "${clean[@]}" wineboot -i > /dev/null 2>&1
game --bot 0.15   # plays every lesson by itself
grep '^lesson' "$work/out.txt" | cut -c1-60
[ "$(grep -c '^lesson.*done' "$work/out.txt")" -ge 8 ] || fail "lessons"
game --live --free --seq "whip,whip,whip,db" --cam 0 --size 1280x720 --fps 2 --from 1 --to 3 --shots "$(rel "$shots")"
! grep -iE 'cannot|error|no shoulder|glfw' "$work/out.txt" || fail "messages above"
for look in "head 1" "body 1,head 2"; do   # another tumbler: the files in figure/looks
  clean+=("TUMBLE_TUMBLER=$look")
  game --live --free --seq "whip,db" --cam 0 --size 640x360 --fps 1 --from 1 --to 1 --shots "$(rel "$work/look")"
  ! grep -iE 'cannot|error|no shoulder|glfw' "$work/out.txt" || fail "tumbler $look"
done
ls "$shots"/*.png > /dev/null || fail "no pictures"
echo "OK $(basename "$pack"): $(du -m "$pack" | cut -f1) MB"
