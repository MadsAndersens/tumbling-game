#!/usr/bin/env bash
# Builds the downloads for one system into dist/:  packaging/pack.sh macos|windows|linux
# macos on a Mac, linux and windows (cross-built) on Linux. Extra arguments go to CMake.
set -euo pipefail
sys=${1:?macos, windows or linux}; shift
root=$(cd "$(dirname "$0")/.." && pwd)
build=$root/build-package/$sys
stage="$build/stage/Open Power Tumbler"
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
# The names stay the same in every release: links to the newest one, and the game's own update, count on them.
out=$root/dist/Open-Power-Tumbler
# how this copy was installed, for the game's own update
kind() { echo "$1" > "$2/package.txt"; }
case $sys in
  macos)
    app="$stage/Open Power Tumbler.app"
    kind macos-dmg "$app/Contents/Resources/data"
    # Without a paid Apple account: "-", a signature that names nobody. Apple chips
    # refuse to run a program with none at all. With one: MACOS_SIGN_ID="Developer ID Application: ..."
    id=${MACOS_SIGN_ID:--}
    flags=(--force --sign "$id")
    [ "$id" = "-" ] || flags+=(--options runtime --timestamp)
    codesign "${flags[@]}" "$app"
    ln -s /Applications "$stage/Applications"
    for try in 1 2 3; do   # it can fail with "Resource busy" while macOS still indexes the new files
      hdiutil create -quiet -ov -volname "Open Power Tumbler" -srcfolder "$stage" -fs HFS+ -format UDZO "$out.dmg" && break
      [ $try -lt 3 ] || exit 1
      sleep 5
    done
    made=("$out.dmg") ;;
  windows)
    kind windows-setup "$stage/data"
    makensis -V2 "-DVERSION=$version" "-DSTAGE=$stage" "-DOUT=$out-Setup.exe" "$root/packaging/windows/setup.nsi"
    made=("$out-Setup.exe") ;;
  linux)
    kind linux-tar "$stage/data"
    tar -C "$build/stage" --owner=0 --group=0 --transform 's/^Open Power Tumbler/open-power-tumbler/' -czf "$out-linux.tar.gz" "Open Power Tumbler"
    kind linux-deb "$stage/data"
    deb=$build/deb
    rm -rf "$deb"
    mkdir -p "$deb"/{DEBIAN,opt,usr/bin,usr/share/{applications,pixmaps,doc/open-power-tumbler}}
    cp -r "$stage" "$deb/opt/open-power-tumbler"
    rm "$deb/opt/open-power-tumbler/README.txt"   # it is about the archive
    ln -s /opt/open-power-tumbler/open-power-tumbler "$deb/usr/bin/open-power-tumbler"
    cp "$root/packaging/linux/open-power-tumbler.desktop" "$deb/usr/share/applications/"
    cp "$root/packaging/icon.png" "$deb/usr/share/pixmaps/open-power-tumbler.png"
    cat "$root/LICENSE" "$root/packaging/THIRD_PARTY.txt" > "$deb/usr/share/doc/open-power-tumbler/copyright"
    sed -e "s/@VERSION@/$version/" -e "s/@SIZE@/$(du -sk "$deb" | cut -f1)/" "$root/packaging/linux/control.in" > "$deb/DEBIAN/control"
    chmod -R u=rwX,go=rX "$deb"
    dpkg-deb --root-owner-group -Zxz --build "$deb" "$out.deb" > /dev/null
    made=("$out.deb" "$out-linux.tar.gz") ;;
esac
ls -l "${made[@]}"
