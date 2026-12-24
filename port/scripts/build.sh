#!/usr/bin/env bash
# Build OurTaikoPlayV.vpk on macOS or Linux. Everything is written under build/ (git-ignored).
#
#   port/scripts/build.sh            prepare assets if they are missing, then build
#   port/scripts/build.sh --assets   prepare the assets again first
#
# Needs VitaSDK ($VITASDK, default ~/vitasdk) with:
#   vdpm install libvita2d libvorbis libogg freetype libpng libjpeg-turbo zlib bzip2 curl openssl-1.1.1 zstd
# and OurTaikoPlay with its submodules and LFS files ($OTPV_UPSTREAM, default ref/OurTaikoPlay).
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)
build=$root/build
out=$build/${OTPV_BENCH:+bench-}vita   # OTPV_BENCH=1 builds the one that follows a script (bench_vita.h)
export VITASDK=${VITASDK:-$HOME/vitasdk}
export OTPV_UPSTREAM=${OTPV_UPSTREAM:-$root/ref/OurTaikoPlay}
export OTPV_ASSETS=$build/assets
game=$OTPV_UPSTREAM/Assets/OurTaiko
skin=$game/DefaultSkin

die() { printf 'build: %s\n' "$*" >&2; exit 1; }

[[ -x $VITASDK/bin/arm-vita-eabi-gcc ]] || die "no VitaSDK at $VITASDK"
[[ -f $VITASDK/arm-vita-eabi/lib/libvita2d.a ]] || die "libvita2d is missing; see the vdpm line in this script"
[[ -f $skin/Graphics/game/lane/drum.png ]] || die "no skin at $skin; run: git submodule update --init"
if head -c 64 "$skin/Graphics/game/lane/drum.png" | grep -q git-lfs; then
  die "the skin holds Git LFS pointers; run 'git lfs pull' in $skin"
fi

python=$build/venv/bin/python
[[ -x $python ]] || python3 -m venv "$build/venv"
"$python" -c 'import PIL, numpy, fontTools, cmake, ninja' 2>/dev/null ||
  "$python" -m pip install -q cmake ninja pillow numpy fonttools
export PATH=$VITASDK/bin:$build/venv/bin:$PATH

if [[ ${1:-} == --assets || ! -f $OTPV_ASSETS/skin/don/don3d.bin || ! -f $OTPV_ASSETS/skin/global/rainbow_transition/stars.png || ! -f $OTPV_ASSETS/skin/select/guide_ka.png || ! -f $OTPV_ASSETS/skin/global/overlay/touch_drum.png || ! -f $OTPV_ASSETS/skin/title/people.png || ! -f $OTPV_ASSETS/fonts/faces.bin ]]; then
  "$python" "$root/port/tools/make_fonts.py" --out "$build/fonts"
  "$python" "$root/port/tools/optimize_assets.py" --skin "$skin/Graphics" \
    --stage "$game/Resources/Stage" --fonts "$build/fonts" --out "$OTPV_ASSETS"
  "$python" "$root/port/tools/curtain_bake.py" --skin "$skin/Graphics" --out "$OTPV_ASSETS"
  "$python" "$root/port/tools/don_bake.py"
  "$python" "$root/port/tools/select_bake.py" --skin "$skin/Graphics" \
    --clips "$game/Generated/Clips" --out "$OTPV_ASSETS"
  "$python" "$root/port/tools/title_bake.py" --people "$game/Branding/Contributors.json" --font "$OTPV_ASSETS/fonts/ui.ttf" --out "$OTPV_ASSETS"
fi

# The nameplates are the site's, not the game's: without a network the build goes on with what it has, or without.
if [[ ${1:-} == --assets || ! -f $OTPV_ASSETS/plate/nameplate-set.json ]]; then
  "$python" "$root/port/tools/nameplate_fetch.py" --out "$OTPV_ASSETS/plate" ||
    printf 'build: no new nameplates; continuing\n' >&2
fi

# VitaSDK's vita_create_vpk splits its file list on spaces, so a checkout such as
# "~/Application Support/..." is built through a symlink whose path has none.
tree=$root
if [[ $root == *' '* ]]; then
  tree=/tmp/otpv-$(id -u)-$(printf '%s' "$root" | shasum | cut -c1-12)
  ln -sfn "$root" "$tree"
  [[ $(cd "$tree" && pwd -P) == "$root" ]] || die "$tree does not lead to $root"
fi

cmake -S "$tree/port/app" -B "$tree/build/${out##*/}" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS=-fno-inline-functions ${OTPV_BENCH:+-DOTPV_BENCH=ON} -DPython3_EXECUTABLE="$python" -DOTPV_SOUND_DIR="${skin/#"$root"/$tree}/Sounds"
cmake --build "$tree/build/${out##*/}"
printf 'built %s\n' "$out/OurTaikoPlayV.vpk"
