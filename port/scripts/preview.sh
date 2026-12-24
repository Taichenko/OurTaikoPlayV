#!/usr/bin/env bash
# The host regression of port/tools/preview.ps1 on Linux and macOS: builds the software-rendered game, writes
# its screens as 960x544 pictures and plays a song on AUTO.
#
#   port/scripts/preview.sh [out folder] [Songs folder]     (default out: build/verify)
#
# OTPV_ASSETS names the staged assets (default build/assets). Unchanged sources are not compiled again.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)
src=$root/port/app/src
out=${1:-$root/build/verify}
songs=${2:-}
assets=${OTPV_ASSETS:-$root/build/assets}
objects=$root/build/host

mkdir -p "$out" "$objects" "$assets/skin/pad"
cp "$root/port/app/assets/pad/pad.png" "$assets/skin/pad/"  # kept with the sources; pad_parts.h goes with it
# What is compiled is what preview.ps1 names, so that there is one list.
names=$(sed -n "s/^\$objects=foreach(\$name in \(.*\)) {.*/\1/p" "$root/port/tools/preview.ps1" | tr -d "' " | tr ',' ' ')
cxx=$(grep '^g++ ' "$root/port/tools/preview.ps1" | grep -o '"\$src/[a-z_0-9]*\.cpp"' | tr -d '"' | sed 's/.*\///')

compile() {  # source, object, compiler and its flags
  local source=$1 object=$2; shift 2
  if [[ -f $object && -f ${object%.o}.d ]]; then
    local stale=0 file
    for file in $(sed 's/^[^:]*://; s/\\$//' "${object%.o}.d"); do [[ $file -nt $object || ! -e $file ]] && { stale=1; break; }; done
    ((stale)) || return 0
  fi
  "$@" -MMD -MF "${object%.o}.d" -c "$source" -o "$object"
}
pids=()
list=()
for n in $names; do
  compile "$src/$n.c" "$objects/$n.o" "${CC:-gcc}" -O2 "-I$src" & pids+=($!); list+=("$objects/$n.o")
done
for n in $cxx "../../src/tja/tja.cpp"; do
  o=$objects/$(basename "$n" .cpp).cxx.o
  compile "$src/$n" "$o" "${CXX:-g++}" -std=c++17 -O2 "-I$root/port/src/tja" "-I$src" & pids+=($!); list+=("$o")
done
for p in "${pids[@]}"; do wait "$p"; done
"${CXX:-g++}" "${list[@]}" -lz -lm -lpthread -o "$objects/preview"
"$objects/preview" "$out" "$assets/skin" "$assets/fonts" "$assets/stage" ${songs:+"$songs"}
