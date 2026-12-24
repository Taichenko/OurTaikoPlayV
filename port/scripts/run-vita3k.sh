#!/usr/bin/env bash
# Run the port in Vita3K on macOS or Linux, held to what a PS Vita has as far as an emulator allows it.
#
#   port/scripts/run-vita3k.sh                    the build in build/vita, to be played
#   port/scripts/run-vita3k.sh --slow             the same on the Mac's efficiency cores alone
#   port/scripts/run-vita3k.sh --bench <script> [seconds]
#       the build of OTPV_BENCH=1 port/scripts/build.sh, following a script (src/bench_vita.h; an example
#       is port/tools/bench_play.txt) for at most so many seconds (120, on Linux 300); its log and
#       pictures go to build/bench. On Linux it fails unless the script comes to its "quit".
#   --vpk <file>    another build, of another checkout for example
#   --out <dir>     where the log and the pictures go
#   --songs <dir>   (--bench on Linux) the songs; those of the original's tests if not given
#   --lang <n>      the console's language, a SCE_SYSTEM_PARAM_LANG_*: 0 Japanese, 1 English, 11 Chinese (the usual)
#   --data <dir>    (--bench on Linux) what else is in ux0:data/ourtaiko at the start, such as settings.txt
#
# macOS needs Vita3K.app in build/vita3k ($VITA3K for one elsewhere), started once before, and for the
# pictures (of the window) the right to record the screen. Its own config.yml stays as it is: the
# run gets a copy with the console's resolution, v-sync, the renderer at its most accurate, surfaces
# the CPU can read, and no shortcuts in the CPU's recompiler.
# What stays unlike the console: the recompiled code runs three to five times faster than a 444 MHz
# Cortex-A9, or, with --slow, at about its speed (0.7 to 1.5 times on an Apple M-series, and uneven);
# --slow also holds back Vita3K's own work for the GPU, so its frame rate says nothing, only the CPU
# times do. The GPU's and the memory card's speeds are the Mac's. The bench build measures how much
# faster the CPU is (OTPV_BENCH cpu), to weigh the times in OTPV_PERF by.
#
# Linux gets the official AppImage by itself, unpacked in ~/.local/share/otpv-vita3k ($VITA3K for an
# AppRun elsewhere). --bench needs neither a screen nor a GPU, nor the console's firmware:
#   apt-get install xvfb xdotool mesa-vulkan-drivers
# Each run has a memory card of its own, so several can go at a time; the display is Xvfb's and the GPU
# Mesa's lavapipe, whose 10 to 50 fps say nothing about the console. Besides the script's acts,
#   <frames> note xdotool <arguments>   runs xdotool on that display, so that main_vita.c reads it as
#       the console's own input: the mouse is a finger on the panel (window px, 960x544), and of the
#       keys WASD and IJKL are the sticks, the arrows and Z X C V the buttons, Q E are L R. What goes down
#       has to stay down for a frame, so "mousedown 1" and a later "mouseup 1", not "click 1"
# and what was heard is written to sound.wav. Where $https_proxy and $SSL_CERT_FILE are set, the bench build
# reaches the servers through that proxy, whose certificate it checks by that file; no other build reads them.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)
die() { printf 'run-vita3k: %s\n' "$*" >&2; exit 1; }
[[ $OSTYPE == darwin* ]] && mac=1 || mac=
language=11 slow=() script= seconds= vpk= songs= extra= out=$root/build/bench
while (($#)); do
  case $1 in
    --slow) slow=(taskpolicy -c background) ;;
    --bench|--vpk|--out|--songs|--data|--lang)
      [[ -n ${2:-} ]] || die "$1 needs a value"
      case $1 in --bench) script=$2 ;; --vpk) vpk=$2 ;; --out) out=$2 ;; --songs) songs=$2 ;; --data) extra=$2 ;; --lang) language=$2 ;; esac
      shift ;;
    *[!0-9]*|'') die "what is '$1'?" ;;
    *) seconds=$1 ;;
  esac
  shift
done
[[ -n $mac || ${#slow[@]} -eq 0 ]] || die "--slow is for macOS"
[[ -n $script && -z $mac || -z $songs$extra ]] || die "--songs and --data are for --bench on Linux"
[[ -z $script || -f $script ]] || die "no script at $script"
[[ -z $songs || -d $songs ]] || die "no songs at $songs"
[[ -z $extra || -d $extra ]] || die "no directory $extra"
vpk=${vpk:-$root/build/${script:+bench-}vita/OurTaikoPlayV.vpk}
[[ -f $vpk ]] || die "$vpk is not built"
vpk=$(cd "$(dirname "$vpk")" && pwd -P)/${vpk##*/}

# What a run changes in config.yml, on both systems.
settings=(resolution-multiplier:1 v-sync:true high-accuracy:true disable-surface-sync:false cpu-opt:false
  turbo-mode:false sys-lang:$language discord-rich-presence:false)

if [[ -n $mac ]]; then
  app=${VITA3K:-$root/build/vita3k/Vita3K.app}
  emulator=$app/Contents/MacOS/Vita3K
  home="$HOME/Library/Application Support/Vita3K/Vita3K"
  card=$home/fs/ux0 log=$home/vita3k.log config=$root/build/vita3k/vita.yml
  [[ -x $emulator ]] || die "no Vita3K at $app"
  [[ -f $home/config.yml ]] || die "start Vita3K once by itself first"
  edits=()
  for s in "${settings[@]}"; do edits+=(-e "s/^${s%%:*}:.*/${s%%:*}: ${s#*:}/"); done
  sed "${edits[@]}" "$home/config.yml" > "$config"
else
  emulator=${VITA3K:-$HOME/.local/share/otpv-vita3k/AppRun}
  if [[ ! -x $emulator ]]; then
    [[ -z ${VITA3K:-} ]] || die "no Vita3K at $VITA3K"
    mkdir -p "$HOME/.local/share"
    fetched=$(mktemp -d "$HOME/.local/share/otpv-vita3k.XXXXXX")
    printf 'run-vita3k: getting Vita3K\n' >&2
    (cd "$fetched" && curl -fsSL -o Vita3K.AppImage \
      "https://github.com/Vita3K/Vita3K/releases/download/continuous/Vita3K-$(uname -m).AppImage" &&
      chmod +x Vita3K.AppImage && ./Vita3K.AppImage --appimage-extract > /dev/null) || die "could not get Vita3K; see $fetched"
    # Another run may have been first.
    mv -T "$(cd "$fetched/squashfs-root" && pwd -P)" "$HOME/.local/share/otpv-vita3k" 2>/dev/null || [[ -x $emulator ]] || die "no Vita3K in $fetched"
    rm -rf "$fetched"
  fi
  if [[ -n $script ]]; then home=$(mktemp -d "${TMPDIR:-/tmp}/otpv-vita3k.XXXXXX"); else home=$root/build/vita3k/home; fi
  export XDG_CONFIG_HOME=$home/config XDG_DATA_HOME=$home/data XDG_CACHE_HOME=$home/cache
  card=$home/data/Vita3K/Vita3K/ux0 log=$home/cache/Vita3K/vita3k.log config=$home/config/Vita3K/config.yml
  mkdir -p "${config%/*}" "${log%/*}"
  # Vita3K fills in what is left out.
  { printf -- '---\n'; printf '%s\n' "${settings[@]/:/: }" 'initial-setup: true' 'show-welcome: false' \
      'warn-missing-firmware: false' 'check-for-updates-mode: 0' 'validation-layer: false'; } > "$config"
fi
run=(${slow[@]+"${slow[@]}"} "$emulator" -z --frontend sdl -c "$config" "$vpk")

[[ -n $script ]] || exec "${run[@]}"

data=$card/data/ourtaiko pids=()
stop() {
  ((${#pids[@]} == 0)) || kill "${pids[@]}" 2>/dev/null || true
  wait 2>/dev/null || true
  if [[ -n $mac ]]; then rm -f "$data/bench.txt"; else rm -rf "$home"; fi
  return 0
}
trap stop EXIT
trap 'exit 130' INT TERM
mkdir -p "$data" "$out"
out=$(cd "$out" && pwd -P)
rm -rf "$data/bench"
# An earlier run's go, and only such a run's.
[[ -f $out/emulator.txt || -f $out/log.txt || -z $(find "$out" -maxdepth 1 \( -name '*.png' -o -name '*.bmp' \) -print -quit) ]] ||
  die "$out holds pictures that are no run's"
rm -f "$out"/*.png "$out"/*.bmp "$out"/{sound.wav,log.txt,vita3k.log,emulator.txt}
if [[ -z $mac ]]; then
  python=$root/build/venv/bin/python
  "$python" -c 'import PIL' 2>/dev/null || python=python3
  "$python" -c 'import PIL' 2>/dev/null || die "Python has no Pillow (build.sh makes a build/venv that has it)"
  lavapipe=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json 2>/dev/null | head -1 || true)
  [[ -n $lavapipe ]] && command -v Xvfb xdotool > /dev/null || die "apt-get install xvfb xdotool mesa-vulkan-drivers"
  [[ -z $extra ]] || cp -R "$extra/." "$data/"
  if [[ -n ${https_proxy:-} && -f ${SSL_CERT_FILE:-} ]]; then
    printf '%s\n' "$https_proxy" > "$data/bench_proxy.txt"
    cp "$SSL_CERT_FILE" "$data/bench_ca.pem"
  fi
  songs=${songs:-$root/ref/OurTaikoPlay/Assets/OurTaiko/Tests/Shared/Songs~}
  if [[ ! -d $data/songs && -d $songs ]]; then
    mkdir -p "$data/songs/Test"
    cp -R "$songs/." "$data/songs/Test/"
  fi
  Xvfb -displayfd 3 -screen 0 960x544x24 -nolisten tcp 3> "$home/display" 2> /dev/null &
  pids+=($!)
  for ((i = 0; i < 100; ++i)); do [[ -s $home/display ]] && break; sleep 0.1; done
  [[ -s $home/display ]] || die "Xvfb does not start"
  DISPLAY=:$(< "$home/display")
  export DISPLAY VK_DRIVER_FILES=$lavapipe SHARUN_ALLOW_SYS_VKICD=1  # the last for the AppImage's own loader
  export SDL_VIDEO_DRIVER=x11 SDL_AUDIO_DRIVER=disk SDL_AUDIO_DISK_OUTPUT_FILE=$home/sound.raw
  unset WAYLAND_DISPLAY
fi
cp "$script" "$data/bench.txt"
[[ -z $mac || $out/window_id -nt $root/port/tools/window_id.swift ]] || swiftc -O -o "$out/window_id" "$root/port/tools/window_id.swift"
: > "$log"
"${run[@]}" > "$out/emulator.txt" 2>&1 &
pid=$!
pids+=($pid)

# On macOS the game's own pictures (<data>/bench/*.bmp) are black: Vita3K cannot give the CPU what the GPU
# drew (no memory mapping, as with MoltenVK), so its window is photographed as they are announced.
act() {
  case $1 in
    'shot '*) [[ -z $mac ]] || screencapture -x -o -l "$("$out/window_id" $pid)" "$out/${1#shot }.png" || true ;;
    'xdotool '*) [[ -n $mac ]] || xdotool ${1#xdotool } || true ;;
  esac
}
taken=0 over= end=$((SECONDS + ${seconds:-$([[ -n $mac ]] && echo 120 || echo 300)}))
while :; do
  kill -0 $pid 2>/dev/null || over=1
  while IFS= read -r line; do
    [[ -n $line ]] || continue
    act "$line"
    taken=$((taken + 1))
  done < <(grep -aoE 'OTPV_BENCH (shot|xdotool) .*' "$log" | cut -d' ' -f2- | tr -d '\r' | tail -n +$((taken + 1)) || true)
  [[ -z $over ]] && ((SECONDS < end)) || break
  sleep 0.05
done
if [[ -z $mac ]]; then
  [[ -n $over ]] || "$python" - "$DISPLAY" "$out/last.png" << 'PY' || true
import sys
from PIL import ImageGrab
ImageGrab.grab(xdisplay=sys.argv[1]).save(sys.argv[2])
PY
  "$python" - "$data/bench" "$out" "$home/sound.raw" << 'PY'
import pathlib, sys, wave
from PIL import Image
shots, out, sound = map(pathlib.Path, sys.argv[1:])
for shot in sorted(shots.glob("*.bmp")):
    try:
        Image.open(shot).convert("RGB").save(out / (shot.stem + ".png"))
    except OSError as e:  # the run was cut off in it
        print(f"run-vita3k: {shot.name}: {e}", file=sys.stderr)
if sound.exists():
    with wave.open(str(out / "sound.wav"), "wb") as w:
        w.setparams((2, 2, 48000, 0, "NONE", ""))
        w.writeframes(sound.read_bytes())
PY
  cp "$data/log.txt" "$out/" 2>/dev/null || true
fi
cp "$log" "$out/"
grep -aoE "OTPV[_ ].*" "$log" || true
[[ -z $mac ]] || exit 0
[[ -n $over ]] || die "still running after the time given it; its last picture is $out/last.png"
grep -aq 'The app exited with code 0' "$log" || die "the game crashed; see $out/vita3k.log"
! grep -aq 'OTPV_BENCH gave up' "$log" || die "the script waited in vain"
