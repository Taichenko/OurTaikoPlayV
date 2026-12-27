#!/usr/bin/env bash
# Builds the trial for this machine and runs it against fake_server.py.
#
#   run.sh <nghttp2 source> <OpenSSL 1.1.1 prefix> <empty folder to build in>
#
# OTPV_SANITIZE=address or =thread builds with that sanitizer.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
h2=$1/lib ssl=$2 out=$3
flags=(-O2 -g -std=c11 -Wall -Wextra "-I$h2/includes" "-I$ssl/include" ${OTPV_SANITIZE:+-fsanitize=$OTPV_SANITIZE -fno-omit-frame-pointer})
mkdir -p "$out/obj"
rm -f "$out"/*.port
for f in "$h2"/*.c; do
  cc "${flags[@]}" -w -DNGHTTP2_STATICLIB -DHAVE_ARPA_INET_H -DHAVE_NETINET_IN_H -DHAVE_CLOCK_GETTIME -DHAVE_DECL_CLOCK_MONOTONIC=1 \
    -c "$f" -o "$out/obj/$(basename "$f").o" &
done
wait
cc "${flags[@]}" -DNGHTTP2_STATICLIB "$here"/{grpc_line,sock,live,spike_test}.c "$out"/obj/*.o "$ssl"/lib/lib{ssl,crypto}.a -lpthread -lm -o "$out/spike_test"
cc -O2 -std=c11 -Wall -Wextra "-I$ssl/include" "$here/tls13_front.c" "$ssl"/lib/lib{ssl,crypto}.a -lpthread -o "$out/tls13_front"

for n in ca other; do
  openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=spike $n" -keyout "$out/$n.key" -out "$out/$n.pem" 2> /dev/null
done
openssl req -newkey rsa:2048 -nodes -subj /CN=localhost -keyout "$out/server.key" -out "$out/server.csr" 2> /dev/null
printf 'subjectAltName=DNS:localhost\n' > "$out/san"
openssl x509 -req -in "$out/server.csr" -CA "$out/ca.pem" -CAkey "$out/ca.key" -set_serial 1 -days 2 -extfile "$out/san" -out "$out/server.pem" 2> /dev/null

servers=()
trap 'kill ${servers[@]+"${servers[@]}"} 2> /dev/null || true' EXIT
serve() {  # name, arguments
  local name=$1; shift
  python3 -I "$here/fake_server.py" "$@" > "$out/$name.port" 2> "$out/$name.err" &
  servers+=($!)
}
serve plain
serve tls --tls "$out/server.pem" "$out/server.key"
serve old --tls "$out/server.pem" "$out/server.key" --alpn http/1.1
ports=()
port() { for _ in $(seq 100); do [[ -s $out/$1.port ]] && break; sleep 0.05; done; ports+=("$(< "$out/$1.port")"); }
port plain
"$out/tls13_front" "${ports[0]}" "$out/server.pem" "$out/server.key" > "$out/tls13.port" &
servers+=($!)
port tls; port tls13; port old
"$out/spike_test" "${ports[@]}" "$out/ca.pem" "$out/other.pem"
# What the servers had to say against the client is a failure too.
if grep -h SERVER "$out"/*.err; then exit 1; fi
