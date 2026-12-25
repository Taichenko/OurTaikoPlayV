#!/usr/bin/env bash
# Builds and runs the unit tests of port/app/tests on the host, several at once.
#
#   port/scripts/test.sh                 all of them
#   port/scripts/test.sh settings wheel  settings_test and wheel_test
#
# OTPV_ASSETS names the staged assets (default build/assets); OTPV_SANITIZE=1 builds with AddressSanitizer,
# OTPV_SANITIZE=thread with ThreadSanitizer.
# Logs and what the tests write are under build/tests.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)
src=$root/port/app/src
assets=${OTPV_ASSETS:-$root/build/assets}
case ${OTPV_SANITIZE:-} in
  "") sanitizer= out=$root/build/tests ;;
  thread) sanitizer=thread out=$root/build/tests-tsan ;;
  *) sanitizer=address out=$root/build/tests-asan ;;
esac
flags=(-O2 -g "-I$src" "-I$root/port/src/tja" ${sanitizer:+-fsanitize=$sanitizer -fno-omit-frame-pointer})
mkdir -p "$out/obj"

jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)
limit() { while (($(jobs -rp | wc -l) >= jobs)); do sleep 0.05; done; }

# The host's game without its main, as port/tools/preview.ps1 lists it.
names=$(sed -n "s/^\$objects=foreach(\$name in \(.*\)) {.*/\1/p" "$root/port/tools/preview.ps1" | tr -d "' " | tr ',' ' ')
sources=()
for n in $names; do [[ $n == main_host ]] || sources+=("$src/$n.c"); done
for n in $(grep '^g++ ' "$root/port/tools/preview.ps1" | grep -o '\$src/[a-z_0-9]*\.cpp'); do sources+=("$src/${n#\$src/}"); done
sources+=("$root/port/src/tja/tja.cpp" "$src/gpu_heap.c" "$src/mp3_file.c" "$src/song_clock.c" "$src/pace.c")

compile() {  # source, object
  local tool=(gcc) std=()
  [[ $1 == *.cpp ]] && { tool=(g++); std=(-std=c++17); }
  local d=${2%.o}.d file stale=1
  if [[ -f $2 && -f $d ]]; then
    stale=0
    for file in $(sed 's/^[^:]*://; s/\\$//' "$d"); do [[ $file -nt $2 || ! -e $file ]] && { stale=1; break; }; done
  fi
  ((stale)) || return 0
  "${tool[@]}" ${std[@]+"${std[@]}"} "${flags[@]}" -MMD -MF "$d" -c "$1" -o "$2" 2> "${2%.o}.err" || { cat "${2%.o}.err" >&2; rm -f "$2"; return 1; }
}
rm -f "$out/failed"
for s in "${sources[@]}"; do limit; { compile "$s" "$out/obj/$(basename "$s").o" || touch "$out/failed"; } & done
wait
[[ ! -e $out/failed ]] || { echo "test: the game does not compile" >&2; exit 1; }

# What a test is run with; the ones that compare with files from elsewhere run only without them, or not at all.
arguments() {
  local dir=$out/$1.dir
  case $1 in
    branch_test) echo "$dir $assets/skin $assets/stage $assets/fonts $dir" ;;
    dan_play_test | friends_test) echo "$dir $assets/skin $assets/fonts $assets/stage" ;;
    don_scene_test) echo "$assets/skin $assets/fonts $assets/stage" ;;
    don_ahead_test) echo "$assets/skin" ;;
    don_outfit_test) echo "$dir $assets/skin $assets/stage ${OTPV_DON_FILES:-}" ;;  # the last: a folder of the site's files
    loads_test | stage_catalog_test | stage_downloads_test | stage_test) echo "$dir $assets/stage" ;;
    lyrics_test) echo "$assets/fonts $dir" ;;
    text_test | ui_font_test) echo "$assets/fonts" ;;
    title_test) echo "$dir $assets/skin $assets/fonts" ;;
    dan_test | note_kinds_test | online_test | practice_test | presence_test | press_time_test | result_test | scan_test | scores_test | select_test | touch_test) echo "$dir" ;;
    settings_test) echo "$dir $assets/fonts" ;;
    curtain_test | digits_test | don_test | skin_test | webp_test) return 1 ;;  # tools, with a caller of their own
    *) echo ;;
  esac
}

has_net() { [[ $1 == online_test || $1 == stage_downloads_test || $1 == presence_test ]]; }  # a site of their own

run() {
  local source=$1 name dir log args objects=() libraries=(-lz -lm -lpthread) s
  name=$(basename "${source%.*}")
  dir=$out/$name.dir
  log=$out/$name.log
  args=$(arguments "$name") || { echo "skipped $name"; return 0; }
  compile "$source" "$out/obj/$name.o" > "$log" 2>&1 || { echo "FAILED  $name (compile): $log"; return 1; }
  # A test that includes a source for its statics brings that one along, and a fake of the network its own.
  for s in "${sources[@]}"; do
    grep -qs "/src/$(basename "$s") \|/src/$(basename "$s")\$" "$out/obj/$name.d" && continue
    [[ $s == */net_none.cpp ]] && has_net "$name" && continue
    objects+=("$out/obj/$(basename "$s").o")
  done
  if has_net "$name"; then
    compile "$src/net_crypto.cpp" "$out/obj/net_crypto.cpp.o" || { echo "FAILED  $name (net_crypto)"; return 1; }
    objects+=("$out/obj/net_crypto.cpp.o")
    [[ $(uname) == Darwin ]] || libraries+=(-lcrypto)
  fi
  g++ "${flags[@]}" "$out/obj/$name.o" "${objects[@]}" "${libraries[@]}" -o "$out/$name" >> "$log" 2>&1 ||
    { echo "FAILED  $name (link): $log"; return 1; }
  rm -rf "$dir"; mkdir -p "$dir"
  # shellcheck disable=SC2086
  if "$out/$name" $args >> "$log" 2>&1; then echo "ok      $name"; else echo "FAILED  $name: $log"; tail -5 "$log"; return 1; fi
}

tests=()
if (($#)); then
  for n in "$@"; do
    for f in "$root/port/app/tests/${n%_test}_test.c" "$root/port/app/tests/${n%_test}_test.cpp"; do [[ -f $f ]] && tests+=("$f"); done
  done
else
  tests=("$root"/port/app/tests/*_test.c "$root"/port/app/tests/*_test.cpp)
fi
((${#tests[@]})) || { echo "test: no such test" >&2; exit 1; }
# The interface's texts are all in the tables.
(($#)) || { limit; { python3 "$root/port/tools/strings.py" --check > "$out/strings.log" 2>&1 && echo "ok      strings.py" ||
  { echo "FAILED  strings.py: $out/strings.log"; tail -5 "$out/strings.log"; touch "$out/failed"; }; } & }
for t in "${tests[@]}"; do limit; { run "$t" || touch "$out/failed"; } & done
wait
[[ ! -e $out/failed ]]
