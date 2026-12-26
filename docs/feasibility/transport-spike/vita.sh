#!/usr/bin/env bash
# Compiles and links the same sources for the console and says how large they are.
#
#   vita.sh <nghttp2 source> <empty folder to build in>
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
h2=$1/lib out=$2 bin=${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi
port=$here/../../../port/app/src
flags=(-O2 -std=gnu11 -ffunction-sections -fdata-sections -Wall -Wextra "-I$h2/includes" -DNGHTTP2_STATICLIB)
mkdir -p "$out/h2"
for f in "$h2"/*.c; do
  "$bin-gcc" "${flags[@]}" -w -DHAVE_ARPA_INET_H -DHAVE_NETINET_IN_H -DHAVE_CLOCK_GETTIME -DHAVE_DECL_CLOCK_MONOTONIC=1 \
    -c "$f" -o "$out/h2/$(basename "$f").o" &
done
for n in grpc_line sock live vita_link; do "$bin-gcc" "${flags[@]}" -c "$here/$n.c" -o "$out/$n.o" & done
"$bin-gcc" "${flags[@]}" -c "$port/crypto_locks.c" -o "$out/crypto_locks.o" &
for j in $(jobs -p); do wait "$j"; done
rm -f "$out/libnghttp2.a"; "$bin-ar" rcs "$out/libnghttp2.a" "$out"/h2/*.o
"$bin-gcc" -Wl,-q -Wl,--gc-sections "-Wl,-Map,$out/spike.map" -Wl,--wrap=CRYPTO_THREAD_{lock_new,read_lock,write_lock,unlock,lock_free} \
  -Wl,-u,pthread_cancel "$out"/{vita_link,grpc_line,sock,live,crypto_locks}.o "$out/libnghttp2.a" -lssl -lcrypto -lz -lpthread -lm \
  -lSceNet_stub -lSceNetCtl_stub -lSceSysmodule_stub -lSceKernelThreadMgr_stub -lSceRtc_stub -o "$out/spike.elf"
"$bin-size" "$out"/{grpc_line,sock,live}.o
"$bin-size" -t "$out/libnghttp2.a" | tail -1
"$bin-size" "$out/spike.elf"
[[ -x ${bin%/*}/vita-elf-create ]] && "${bin%/*}/vita-elf-create" "$out/spike.elf" "$out/spike.velf" > "$out/velf.log" 2>&1 && ls -l "$out/spike.velf"
