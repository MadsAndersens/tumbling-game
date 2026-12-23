#!/usr/bin/env bash
# Builds the download for one system into dist/:  packaging/pack.sh macos|windows|linux
# macos on a Mac, linux and windows (cross-built) on Linux. Extra arguments go to CMake.
set -euo pipefail
sys=${1:?macos, windows or linux}; shift
root=$(cd "$(dirname "$0")/.." && pwd)
build=$root/build-package/$sys
stage="$build/stage/Power Tumbling"
opts=(-DCMAKE_BUILD_TYPE=Release -DTUMBLE_PACKAGED=ON)
case $sys in
  macos) opts+=(-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0) ;;
  windows) opts+=(-DCMAKE_TOOLCHAIN_FILE="$root/packaging/windows/mingw.cmake") ;;
  linux) ;;
  *) echo "unknown system $sys" >&2; exit 1 ;;
esac
cmake -S "$root/game" -B "$build" "${opts[@]}" "$@"
cmake --build "$build" --target tumbling_game --parallel "$(getconf _NPROCESSORS_ONLN)"
rm -rf "$build/stage"
cmake --install "$build" --prefix "$stage" --strip
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")
mkdir -p "$root/dist"
out=$root/dist/power-tumbling-$version-$sys
rm -f "$out".*
case $sys in
  macos)
    # Without a paid Apple account: "-", a signature that names nobody. Apple chips
    # refuse to run a program with none at all. With one: MACOS_SIGN_ID="Developer ID Application: ..."
    id=${MACOS_SIGN_ID:--}
    flags=(--force --sign "$id")
    [ "$id" = "-" ] || flags+=(--options runtime --timestamp)
    codesign "${flags[@]}" "$stage/Power Tumbling.app"
    ditto -c -k --norsrc --keepParent "$stage" "$out.zip" ;;
  windows) (cd "$build/stage" && zip -qr -X "$out.zip" "Power Tumbling") ;;
  linux) tar -C "$build/stage" --owner=0 --group=0 --transform 's/^Power Tumbling/power-tumbling/' -czf "$out.tar.gz" "Power Tumbling" ;;
esac
ls -l "$out".*
