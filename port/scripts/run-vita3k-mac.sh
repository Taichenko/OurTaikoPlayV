#!/usr/bin/env bash
# Run the port in Vita3K on macOS, held to what a PS Vita has as far as an emulator allows it.
#
#   port/scripts/run-vita3k-mac.sh                    the build in build/vita, to be played
#   port/scripts/run-vita3k-mac.sh --slow             the same on the Mac's efficiency cores alone
#   port/scripts/run-vita3k-mac.sh [--slow] --bench <script> [seconds]
#       the build of OTPV_BENCH=1 port/scripts/build-mac.sh, following a script (src/bench_vita.h);
#       its log and pictures (of the window; the terminal needs the
#       right to record the screen) go to build/bench
#
# Needs Vita3K.app in build/vita3k ($VITA3K for one elsewhere). Its own config.yml stays as it is: the
# run gets a copy with the console's resolution, v-sync, the renderer at its most accurate, surfaces
# the CPU can read, and no shortcuts in the CPU's recompiler.
# What stays unlike the console: the recompiled code runs three to five times faster than a 444 MHz
# Cortex-A9, or, with --slow, at about its speed (0.7 to 1.5 times on an Apple M-series, and uneven);
# --slow also holds back Vita3K's own work for the GPU, so its frame rate says nothing, only the CPU
# times do. The GPU's and the memory card's speeds are the Mac's. The bench build measures how much
# faster the CPU is (OTPV_BENCH cpu), to weigh the times in OTPV_PERF by.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)
app=${VITA3K:-$root/build/vita3k/Vita3K.app}
home="$HOME/Library/Application Support/Vita3K/Vita3K"
slow=() script= seconds=120 vpk=$root/build/vita/OurTaikoPlayV.vpk
while (($#)); do
  case $1 in
    --slow) slow=(taskpolicy -c background) ;;
    --bench) script=$2; vpk=$root/build/bench-vita/OurTaikoPlayV.vpk; shift ;;
    *) seconds=$1 ;;
  esac
  shift
done
[[ -x $app/Contents/MacOS/Vita3K ]] || { echo "run-vita3k: no Vita3K at $app" >&2; exit 1; }
[[ -f $vpk ]] || { echo "run-vita3k: $vpk is not built" >&2; exit 1; }
[[ -f $home/config.yml ]] || { echo "run-vita3k: start Vita3K once by itself first" >&2; exit 1; }

config=$root/build/vita3k/vita.yml
sed -e 's/^resolution-multiplier:.*/resolution-multiplier: 1/' -e 's/^v-sync:.*/v-sync: true/' \
  -e 's/^high-accuracy:.*/high-accuracy: true/' -e 's/^disable-surface-sync:.*/disable-surface-sync: false/' \
  -e 's/^cpu-opt:.*/cpu-opt: false/' -e 's/^turbo-mode:.*/turbo-mode: false/' -e 's/^sys-lang:.*/sys-lang: 11/' \
  -e 's/^discord-rich-presence:.*/discord-rich-presence: false/' "$home/config.yml" > "$config"

if [[ -z $script ]]; then
  exec ${slow[@]+"${slow[@]}"} "$app/Contents/MacOS/Vita3K" -z --frontend sdl -c "$config" "$vpk"
fi
data="$home/fs/ux0/data/ourtaiko" out=$root/build/bench
mkdir -p "$data" "$out"
rm -rf "$data/bench"
cp "$script" "$data/bench.txt"
rm -f "$out"/*.png "$out"/*.bmp
[[ $out/window_id -nt $root/port/tools/window_id.swift ]] || swiftc -O -o "$out/window_id" "$root/port/tools/window_id.swift"
: > "$home/vita3k.log"
${slow[@]+"${slow[@]}"} "$app/Contents/MacOS/Vita3K" -z --frontend sdl -c "$config" "$vpk" > /dev/null 2>&1 &
pid=$!
trap 'kill $pid 2>/dev/null || true; rm -f "$data/bench.txt"' EXIT
# The game's own pictures (<data>/bench/*.bmp) are black where Vita3K cannot give the CPU what the GPU
# drew (no memory mapping, as with MoltenVK), so its window is photographed as they are announced.
taken=0 end=$((SECONDS + seconds))
while kill -0 $pid 2>/dev/null && ((SECONDS < end)); do
  names=$(grep -aoE 'OTPV_BENCH shot .*' "$home/vita3k.log" | cut -d' ' -f3- || true)
  while IFS= read -r name; do
    [[ -n $name ]] || continue
    screencapture -x -o -l "$("$out/window_id" $pid)" "$out/$name.png" || true
    taken=$((taken + 1))
  done < <(tail -n +$((taken + 1)) <<< "$names")
  sleep 0.05
done
cp "$home/vita3k.log" "$out/"
grep -aoE "OTPV[_ ].*" "$home/vita3k.log" || true
