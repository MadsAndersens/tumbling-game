#!/usr/bin/env bash
# Tries a finished download the way a player gets it: installed (Mac and Linux: in a
# folder with spaces and an ø in its name), started from another folder, with a new home.
#   packaging/check.sh dist/Open-Power-Tumbler-Setup.exe [picture folder]
# On Linux without a screen: under xvfb-run. A Windows download runs in Wine there,
# and by itself on Windows (Git Bash).
set -euo pipefail
pack=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
done_with() {   # Wine still writes for a while
  [ ! -d "$work/wine" ] || "${clean[@]}" wineserver -k -w || true
  rm -rf "$work"
}
trap done_with EXIT
mkdir -p "$work/My gåmes ø" "$work/home" "$work/elsewhere" "$work/look" "${2:-$work/shots}"
shots=$(cd "${2:-$work/shots}" && pwd)
fail() { echo "FAILED: $*" >&2; exit 1; }
cd "$work/My gåmes ø"
case $pack in
  *.dmg)
    hdiutil attach -quiet -nobrowse -readonly -mountpoint "$work/image" "$pack"
    [ -L "$work/image/Applications" ] && [ -f "$work/image/Read me first.txt" ] || fail "something is missing in the image"
    ditto "$work/image/Open Power Tumbler.app" "Open Power Tumbler.app"
    hdiutil detach -quiet "$work/image"
    kind=macos-dmg
    app="$PWD/Open Power Tumbler.app"; data="$app/Contents/Resources/data"; prog="$app/Contents/MacOS/Open Power Tumbler"
    codesign --verify --deep --strict "$app" || fail "signature"
    for a in arm64 x86_64; do lipo "$prog" -verify_arch $a || fail "no $a"; done
    ! otool -L "$prog" | tail -n +2 | grep -vE '^[[:space:]]+(/usr/lib/|/System/)|:$' || fail "needs a library a new Mac does not have"
    run=("$prog") ;;
  *-Setup.exe)
    kind=windows-setup
    if [ "${OS:-}" = Windows_NT ]; then folder=$(cygpath "$LOCALAPPDATA")
    else folder="$work/wine/drive_c/users/$(id -un)/AppData/Local"; fi
    folder="$folder/Programs/Open Power Tumbler"; data="$folder/data"; prog="$folder/Open Power Tumbler.exe"
    if [ "${OS:-}" = Windows_NT ]; then
      MSYS2_ARG_CONV_EXCL='*' "$pack" /S || fail "setup"
      run=("$prog")
      # with nothing else on the PATH: starts, or says that this machine has no graphics
      PATH=/c/Windows/System32 "$prog" --bot 0.15 > "$work/first.txt" 2>&1 || /usr/bin/grep -q "OpenGL" "$work/first.txt" || fail "does not start by itself"
      if [ -n "${MESA_DIR:-}" ]; then   # software graphics
        cp "$MESA_DIR/opengl32.dll" "$(dirname "$prog")"
        export PATH="$MESA_DIR:$PATH"
      fi
    else run=(wine "$prog"); fi ;;
  *.deb)
    dpkg-deb -x "$pack" .
    kind=linux-deb
    data="$PWD/opt/open-power-tumbler/data"; prog="$PWD/opt/open-power-tumbler/open-power-tumbler"
    ! ldd "$prog" | grep -E 'not found|stdc|glfw' || fail "needs a library a new system may not have"
    run=("$prog") ;;
  *linux.tar.gz) tar xzf "$pack"
    kind=linux-tar
    data="$PWD/open-power-tumbler/data"; prog="$PWD/open-power-tumbler/open-power-tumbler"
    ! ldd "$prog" | grep -E 'not found|stdc|glfw' || fail "needs a library a new system may not have"
    run=("$prog") ;;
  *) fail "what is $pack?" ;;
esac
cd "$work/elsewhere"
# nothing of this machine's settings but the screen
clean=(env -i ${CHECK_INSERT:+"DYLD_INSERT_LIBRARIES=$CHECK_INSERT"} HOME="$work/home" PATH="$PATH" DISPLAY="${DISPLAY:-}" XAUTHORITY="${XAUTHORITY:-}" CROWD_QUICK=1 WINEPREFIX="$work/wine" WINEDEBUG=-all)
[ "${OS:-}" != Windows_NT ] || clean=(env APPDATA="$(cygpath -w "$work/home")" CROWD_QUICK=1)
game() { "${clean[@]}" "${run[@]}" "$@" > "$work/out.txt" 2>&1 || { tail -20 "$work/out.txt"; fail "$*"; }; }
rel() {   # the folder as the program names it
  if [ "${run[0]}" = wine ]; then echo "Z:${1//\//\\}"
  elif [ "${OS:-}" = Windows_NT ]; then cygpath -w "$1"
  else echo "$1"; fi
}
if [ "${run[0]}" = wine ]; then
  "${clean[@]}" wineboot -i > /dev/null 2>&1
  "${clean[@]}" wine "$pack" /S > /dev/null 2>&1 || fail "setup"
fi
if [ -d "$root/game/sounds" ]; then diff -r "$root/game/sounds" "$data/sounds" || fail "recorded sounds"
else [ ! -e "$data/sounds" ] || fail "contains recorded sounds the source no longer has"; fi
[ -z "$(find "$data/.." -name '.DS_Store' -o -name '._*')" ] || fail "contains Finder files"
! grep -aqF "$root" "$prog" || fail "the program names the folder it was built in"
[ "$(tr -d '\r' < "$data/package.txt")" = $kind ] || fail "package.txt"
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
if [ -d "$data/sounds" ]; then   # it plays the recordings, and its own sounds once they are gone
  sound() { game --live --free --seq "whip,db" --cam 0 --size 320x180 --fps 1 --from 0 --to 6 --shots "$(rel "$work/look")"; mv "$work/look/audio.wav" "$work/$1.wav"; }
  sound recorded
  mv "$data/sounds" "$work/sounds"
  sound own
  mv "$work/sounds" "$data/sounds"
  [ "$(wc -c < "$work/own.wav")" -gt 1000 ] || fail "no sounds without the recordings"
  ! cmp -s "$work/recorded.wav" "$work/own.wav" || fail "the recordings are not played"
fi
if [ -n "${folder:-}" ]; then   # the uninstaller works on from a copy of itself after it returns
  [ -z "${MESA_DIR:-}" ] || rm "$folder/opengl32.dll"   # put there above
  if [ "${run[0]}" = wine ]; then run=(wine "$folder/Uninstall.exe"); else run=("$folder/Uninstall.exe"); fi
  MSYS2_ARG_CONV_EXCL='*' "${clean[@]}" "${run[@]}" /S > /dev/null 2>&1 || fail "uninstall"
  for _ in $(seq 30); do [ -e "$folder" ] || break; sleep 1; done
  [ ! -e "$folder" ] || fail "uninstall left $(ls "$folder")"
fi
echo "OK $(basename "$pack"): $(du -m "$pack" | cut -f1) MB"
