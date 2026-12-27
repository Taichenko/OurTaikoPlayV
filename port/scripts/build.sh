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
# OTPV_BENCH=1 builds the one that follows a script (bench_vita.h), OTPV_ONLINE=1 the one with the rooms online
# (room_screen.h): each in a folder of its own.
out=$build/${OTPV_BENCH:+bench-}${OTPV_ONLINE:+online-}vita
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

stale=0
for f in skin/don/don3d.bin skin/global/rainbow_transition/stars.png \
  skin/global/overlay/touch_drum.png skin/entry/mode_select/world_board_open.png fonts/faces.bin stage/crowd/common_0.otanim stage/catalog.json; do
  [[ -f $OTPV_ASSETS/$f ]] || stale=1
done
if [[ ${1:-} == --assets ]] || ((stale)); then
  "$python" "$root/port/tools/make_fonts.py" --out "$build/fonts"
  "$python" "$root/port/tools/optimize_assets.py" --skin "$skin/Graphics" \
    --stage "$game/Resources/Stage" --fonts "$build/fonts" --out "$OTPV_ASSETS"
  "$python" "$root/port/tools/curtain_bake.py" --skin "$skin/Graphics" --out "$OTPV_ASSETS"
  "$python" "$root/port/tools/don_bake.py"
fi
[[ $OTPV_ASSETS/skin/don/don3d.bin -nt $root/port/tools/don_bake.py ]] || "$python" "$root/port/tools/don_bake.py"
[[ $OTPV_ASSETS/skin/select/ura_to_oni/0.png -nt $root/port/tools/select_bake.py ]] ||
  "$python" "$root/port/tools/select_bake.py" --skin "$skin/Graphics" --out "$OTPV_ASSETS"
[[ $OTPV_ASSETS/skin/hints/buttons.png -nt $root/port/tools/hint_icons.py ]] ||
  "$python" "$root/port/tools/hint_icons.py" --out "$OTPV_ASSETS"
# Every time, of the port's own list (contributors_fetch.py): it compares what is there, which no time stamp can tell.
"$python" "$root/port/tools/title_bake.py" --font "$OTPV_ASSETS/fonts/ui.ttf" --out "$OTPV_ASSETS"
# Upstream has drawn these anew under the names they had, so that a file being there says nothing: staged every time.
"$python" "$root/port/tools/optimize_assets.py" --skin "$skin/Graphics" --only rating multi remote ghost --out "$OTPV_ASSETS"
mkdir -p "$OTPV_ASSETS/skin/pad" && cp "$root/port/app/assets/pad/pad.png" "$OTPV_ASSETS/skin/pad/"
# What an earlier build staged and nothing shows any more.
rm -rf "$OTPV_ASSETS/skin/global/course_guide" "$OTPV_ASSETS"/skin/select/{guide_ka,guide_don,ura_to_ura,ura_to_oni}.png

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
  -DCMAKE_C_FLAGS=-fno-inline-functions ${OTPV_BENCH:+-DOTPV_BENCH=ON} \
  -UOTPV_ONLINE ${OTPV_ONLINE:+-DOTPV_ONLINE=ON} -DPython3_EXECUTABLE="$python" -DOTPV_SOUND_DIR="${skin/#"$root"/$tree}/Sounds"
cmake --build "$tree/build/${out##*/}"
printf 'built %s\n' "$out/OurTaikoPlayV.vpk"
