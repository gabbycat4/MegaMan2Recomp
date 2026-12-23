#!/usr/bin/env bash
# Builds Mega Man 2: Easy on the Eyes as an AppImage on this machine (CachyOS),
# packaged the same way as .github/workflows/release.yml: sdl2-compat (the SDL2
# API on SDL3: native Wayland, SDL3's renderer and pacing) and SDL3 inside, so
# the AppImage plays exactly like the build you tested.
#
#   bash tools/release/make_appimage.sh            (test build: local-<commit>)
#   bash tools/release/make_appimage.sh v2.2.0     (a release)
#
# Writes Megaman2EasyOnEyes.AppImage in the project folder (the AppImage
# Builder runs this). Runs on current rolling systems (CachyOS, Arch, latest
# Fedora), not on older ones such as Ubuntu 22.04/24.04.
# Needs your ROM as megaman2.nes in the project folder (only to build; it is
# never put in the AppImage) and:
#   sudo pacman -S --needed cmake ninja patchelf binutils curl sdl2-compat sdl3
set -euo pipefail
cd "$(dirname "$0")/../.."
version="${1:-local-$(git describe --tags --always --dirty)}"
out=Megaman2EasyOnEyes.AppImage
for t in cmake ninja patchelf strip readelf objdump curl; do
    command -v "$t" >/dev/null || { echo "missing: $t (sudo pacman -S --needed cmake ninja patchelf binutils curl)" >&2; exit 1; }
done
[ -f megaman2.nes ] || { echo "put your ROM in the project folder as megaman2.nes first" >&2; exit 1; }
for lib in /usr/lib/libSDL2-2.0.so.0 /usr/lib/libSDL3.so.0; do
    [ -e "$lib" ] || { echo "missing $lib (sudo pacman -S --needed sdl2-compat sdl3)" >&2; exit 1; }
done
[ ! -e "$out" ] || { echo "$out already exists; move it aside first." >&2; exit 1; }

cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_DISABLE_FIND_PACKAGE_Freetype=ON \
      -DNESRECOMP_GAME_VERSION="$version" -DNESRECOMP_BUILD_REVISION="$(git rev-parse HEAD)"
cmake --build build-release --parallel

app=build-release/AppDir
rm -rf "$app"
mkdir -p "$app/usr/bin" "$app/usr/lib" "$app/usr/share/doc/mm2recomp"
cp build-release/mm2recomp "$app/usr/bin/"
strip "$app/usr/bin/mm2recomp"
cp -R build-release/assets "$app/usr/bin/"
cp -L /usr/lib/libSDL2-2.0.so.0 /usr/lib/libSDL3.so.0 "$app/usr/lib/"
patchelf --set-rpath '$ORIGIN' "$app/usr/lib/libSDL2-2.0.so.0"
patchelf --set-rpath '$ORIGIN/../lib' "$app/usr/bin/mm2recomp"
bash tools/release/collect_licenses.sh "$app/usr/share/doc/mm2recomp"
cp /usr/share/licenses/sdl3/LICENSE.txt "$app/usr/share/doc/mm2recomp/SDL3-LICENSE.txt" 2>/dev/null || true
cp /usr/share/licenses/sdl2-compat/LICENSE.txt "$app/usr/share/doc/mm2recomp/sdl2-compat-LICENSE.txt" 2>/dev/null || true
cp packaging/linux/AppRun "$app/AppRun"
cp packaging/linux/mm2recomp.desktop packaging/linux/mm2recomp.png "$app/"
ln -s mm2recomp.png "$app/.DirIcon"
# with the time: AppRun installs the program again only when VERSION changes,
# and two test builds can come from the same commit
echo "$version-$(git rev-parse HEAD)-$(date +%s)" > "$app/VERSION"
chmod -R a+rX "$app"          # appimagetool refuses files only you can read
chmod +x "$app/AppRun"
if find "$app" -iname '*.nes' | grep -q .; then echo "ROM in package" >&2; exit 1; fi

tool=build-release/appimagetool
[ -x "$tool" ] || { curl -fsSL -o "$tool" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage; chmod +x "$tool"; }
ARCH=x86_64 "$tool" --appimage-extract-and-run "$app" "$out"
echo
echo "Built: $(pwd)/$out ($version)"
echo "glibc needed: $(objdump -T "$app/usr/bin/mm2recomp" "$app/usr/lib/"*.so* 2>/dev/null | grep -o 'GLIBC_[0-9.]*' | sort -V | tail -1)"
