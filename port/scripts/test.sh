#!/usr/bin/env bash
# Builds and runs the unit tests of port/app/tests on the host, several at once.
#
#   port/scripts/test.sh                 all of them
#   port/scripts/test.sh settings wheel  settings_test and wheel_test
#
# OTPV_ASSETS names the staged assets (default build/assets); OTPV_SANITIZE=1 builds with AddressSanitizer,
# OTPV_SANITIZE=thread with ThreadSanitizer. grpc_line_test and the *_server_tests need OpenSSL's headers and libraries,
# which macOS has not; OTPV_OPENSSL names where they are (what OpenSSL's own `make install` made: include, lib), else
# they are skipped there. vita_draws_test and result_background_gxm_test need VitaSDK's headers (VITASDK, default
# ~/vitasdk) and an ARM host.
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
sources+=("$root/port/src/tja/tja.cpp" "$src/gpu_heap.c" "$src/mp3_file.c" "$src/song_clock.c" "$src/audio_pace.c" "$src/pace.c" "$src/mixer.c")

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
    dan_play_test | friends_test | ghost_flow_test | ghost_select_test | remote_scene_test | remote_screen_test | room_parts_test | room_round_test | room_screen_test | room_select_test) echo "$dir $assets/skin $assets/fonts $assets/stage" ;;
    don_scene_test) echo "$assets/skin $assets/fonts $assets/stage" ;;
    ghost_pictures_test) echo "$dir $assets/skin $assets/stage $assets/fonts $root/port/app/assets/screens.txt" ;;
    ending_test | result_background_gxm_test | result_background_test | seats_test | second_seat_test) echo "$dir $assets/skin $assets/stage $assets/fonts" ;;
    don_ahead_test | don_two_test) echo "$assets/skin" ;;
    don_reactions_test) echo "$dir $assets/skin" ;;
    roll_lane_test) echo "$dir $root/port/app/tests/rolls $assets/skin" ;;
    don_outfit_test) echo "$dir $assets/skin $assets/stage ${OTPV_DON_FILES:-}" ;;  # the last: a folder of the site's files
    loads_test | stage_catalog_test | stage_downloads_test | stage_flow_test | stage_test) echo "$dir $assets/stage" ;;
    otanim_test) echo "$assets/stage" ;;
    lyrics_test) echo "$assets/fonts $dir" ;;
    text_test | ui_font_test) echo "$assets/fonts" ;;
    modes_test | title_test) echo "$dir $assets/skin $assets/fonts" ;;
    title_people_test) echo "$dir $assets/skin $assets/fonts $root/port/app/assets/title/Contributors.json" ;;
    chart_reading_test | chart_sides_test | dan_test | ghost_battle_test | note_kinds_test | online_replays_test | online_test | practice_test | scrub_test | presence_test | press_time_test | remote_playout_test | replay_test | result_test | scan_test | scores_test | select_test | site_rooms_test | song_measure_test | touch_test) echo "$dir" ;;
    settings_test) echo "$dir $assets/fonts" ;;
    curtain_test | digits_test | don_test | skin_test | webp_test) return 1 ;;  # tools, with a caller of their own
    *) echo ;;
  esac
}

has_net() { [[ $1 == online_test || $1 == online_replays_test || $1 == ghost_select_test || $1 == ghost_flow_test || $1 == site_rooms_test || $1 == stage_downloads_test || $1 == presence_test || $1 == chart_digest_test ]]; }  # a site of their own, or real hashes
# The console's renderer over a GPU of the test's own: only the headers of these, as the rest would hide the host's.
has_gxm() { [[ $1 == vita_draws_test || $1 == result_background_gxm_test ]]; }
gxm_headers() {
  local sdk=${VITASDK:-$HOME/vitasdk}/arm-vita-eabi/include h
  [[ -f $sdk/vita2d.h && -d $sdk/freetype2 ]] || { echo "no VitaSDK headers here (VITASDK=<prefix>)"; return 1; }
  [[ $(uname -m) == arm64 || $(uname -m) == aarch64 ]] || { echo "not an ARM host"; return 1; }
  mkdir -p "$out/gxm"
  for h in psp2 psp2common vitasdk vita2d.h; do ln -sfn "$sdk/$h" "$out/gxm/$h"; done
  ln -sfn "$sdk/freetype2/freetype" "$out/gxm/freetype"
  ln -sfn "$sdk/freetype2/ft2build.h" "$out/gxm/ft2build.h"
}
has_link() { grep -qs '/remote_desk\.h' "$out/obj/$1.d"; }  # a room server of its own

run() {
  local source=$1 name dir log args objects=() libraries=(-lz -lm -lpthread) s
  name=$(basename "${source%.*}")
  [[ $name != grpc_line_test && $name != *_server_test ]] || { run_grpc "$name"; return; }
  [[ $name != replays_curl_test ]] || { run_curl; return; }
  dir=$out/$name.dir
  log=$out/$name.log
  args=$(arguments "$name") || { echo "skipped $name"; return 0; }
  if has_gxm "$name"; then
    s=$(gxm_headers) || { echo "skipped $name: $s"; return 0; }
    local flags=("${flags[@]}" "-I$out/gxm")
  fi
  compile "$source" "$out/obj/$name.o" > "$log" 2>&1 || { echo "FAILED  $name (compile): $log"; return 1; }
  # A test that includes a source for its statics brings that one along, and a fake of the network its own.
  for s in "${sources[@]}"; do
    grep -qs "/src/$(basename "$s") \|/src/$(basename "$s")\$" "$out/obj/$name.d" && continue
    [[ $s == */net_none.cpp ]] && has_net "$name" && continue
    [[ $s == */room_link_none.c ]] && has_link "$name" && continue
    [[ $s == */gfx_soft.c ]] && has_gxm "$name" && continue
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

# The gRPC client is not the host game's, and has servers to talk to. What its tests are made with, or why there is none.
ssl=() ssl_libraries=(-lssl -lcrypto) h2=$src/third_party/nghttp2/lib h2_objects=() no_grpc=
h2_flags=(-DNGHTTP2_STATICLIB "-I$h2/includes")
prepare_grpc() {
  local f log=$out/nghttp2.log
  [[ -z ${OTPV_OPENSSL:-} ]] || ssl=("-I$OTPV_OPENSSL/include") ssl_libraries=("$OTPV_OPENSSL/lib/libssl.a" "$OTPV_OPENSSL/lib/libcrypto.a")
  echo '#include <openssl/ssl.h>' | gcc ${ssl[@]+"${ssl[@]}"} -E - > /dev/null 2>&1 || no_grpc="no OpenSSL headers here (OTPV_OPENSSL=<prefix>)"
  command -v openssl > /dev/null || no_grpc="no openssl to make certificates with"
  [[ -z $no_grpc ]] || return 0
  mkdir -p "$out/h2"
  : > "$log"
  for f in "$h2"/*.c; do
    h2_objects+=("$out/h2/$(basename "$f").o")
    [[ ${h2_objects[${#h2_objects[@]}-1]} -nt $f ]] || gcc "${flags[@]}" "${h2_flags[@]}" -w -DHAVE_ARPA_INET_H -DHAVE_NETINET_IN_H -DHAVE_CLOCK_GETTIME \
      -DHAVE_DECL_CLOCK_MONOTONIC=1 -c "$f" -o "$out/h2/$(basename "$f").o" >> "$log" 2>&1 || { echo "FAILED  nghttp2: $log"; exit 1; }
  done
  gcc -O2 ${ssl[@]+"${ssl[@]}"} "$root/port/app/tests/grpc_tls13_front.c" "${ssl_libraries[@]}" -lpthread -o "$out/grpc_tls13_front" >> "$log" 2>&1 || { echo "FAILED  grpc_tls13_front: $log"; exit 1; }
}

run_grpc() {
  local name=$1 dir=$out/$1.dir log=$out/$1.log own=("${flags[@]}" ${ssl[@]+"${ssl[@]}"} "${h2_flags[@]}" -Wall -Wextra) objects=() s
  [[ -z $no_grpc ]] || { echo "skipped $name: $no_grpc"; return 0; }
  : > "$log"
  if [[ $name == *_server_test ]]; then  # the game as on the console, but for net.cpp
    for s in "${sources[@]}"; do [[ $s == */net_none.cpp || $s == */room_link_none.c ]] || objects+=("$out/obj/$(basename "$s").o"); done
    compile "$src/net_crypto.cpp" "$out/obj/net_crypto.cpp.o" || { echo "FAILED  $name (net_crypto)"; return 1; }
    objects+=("$out/obj/net_crypto.cpp.o")
    for s in room_link grpc_line sock; do
      gcc "${own[@]}" -c "$src/$s.c" -o "$out/h2/$name.$s.o" >> "$log" 2>&1 || { echo "FAILED  $name ($s): $log"; return 1; }
      objects+=("$out/h2/$name.$s.o")
    done
    g++ -std=c++17 "${own[@]}" "$root/port/app/tests/$name.cpp" "${objects[@]}" "${h2_objects[@]}" "${ssl_libraries[@]}" -lz -lpthread -lm -o "$out/$name" >> "$log" 2>&1
  else
    gcc "${own[@]}" "$root/port/app/tests/$name.c" "$src/sock.c" "${h2_objects[@]}" "${ssl_libraries[@]}" -lpthread -lm -o "$out/$name" >> "$log" 2>&1
  fi || { echo "FAILED  $name (compile): $log"; return 1; }
  rm -rf "$dir"; mkdir -p "$dir"
  if "$root/port/app/tests/$name.sh" "$out/$name" "$out/grpc_tls13_front" "$dir" >> "$log" 2>&1; then echo "ok      $name"; else echo "FAILED  $name: $log"; tail -5 "$log"; return 1; fi
}

# The host's game over libcurl, which it is otherwise built without.
run_curl() {
  local name=replays_curl_test dir=$out/replays_curl_test.dir log=$out/replays_curl_test.log libraries=(-lcurl -lz -lm -lpthread) objects=() f why=
  echo '#include <curl/curl.h>' | gcc -E - > /dev/null 2>&1 || why="no libcurl headers here"
  command -v openssl > /dev/null || why="no openssl to make certificates with"
  [[ -z $why ]] || { echo "skipped $name: $why"; return 0; }
  [[ $(uname) == Darwin ]] || libraries+=(-lcrypto)
  for f in "$root/port/app/tests/$name.cpp" "$src/net.cpp" "$src/net_crypto.cpp"; do
    compile "$f" "$out/obj/$(basename "$f").curl.o" > "$log" 2>&1 || { echo "FAILED  $name (compile): $log"; return 1; }
    objects+=("$out/obj/$(basename "$f").curl.o")
  done
  for f in "${sources[@]}"; do [[ $f == */net_none.cpp ]] || objects+=("$out/obj/$(basename "$f").o"); done
  g++ "${flags[@]}" "${objects[@]}" "${libraries[@]}" -o "$out/$name" >> "$log" 2>&1 || { echo "FAILED  $name (link): $log"; return 1; }
  rm -rf "$dir"; mkdir -p "$dir"
  if "$root/port/app/tests/$name.sh" "$out/$name" "$dir" >> "$log" 2>&1; then echo "ok      $name"; else echo "FAILED  $name: $log"; tail -5 "$log"; return 1; fi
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
for t in "${tests[@]}"; do [[ $t != */grpc_line_test.c && $t != *_server_test.cpp ]] || { prepare_grpc; break; }; done
for t in "${tests[@]}"; do limit; { run "$t" || touch "$out/failed"; } & done
wait
[[ ! -e $out/failed ]]
