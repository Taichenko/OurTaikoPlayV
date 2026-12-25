#!/usr/bin/env bash
# Starts the room servers multi_server_test talks to, on ports of their own on this machine alone, and runs it.
#   multi_server_test.sh <the test> <unused> <empty folder>         (port/scripts/test.sh does)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
test=$1 out=$3
openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=test ca" -keyout "$out/ca.key" -out "$out/ca.pem" 2> /dev/null
openssl req -newkey rsa:2048 -nodes -subj /CN=localhost -keyout "$out/server.key" -out "$out/server.csr" 2> /dev/null
printf 'subjectAltName=DNS:localhost\n' > "$out/san"
openssl x509 -req -in "$out/server.csr" -CA "$out/ca.pem" -CAkey "$out/ca.key" -set_serial 1 -days 2 -extfile "$out/san" -out "$out/server.pem" 2> /dev/null

servers=() ports=()
trap 'kill ${servers[@]+"${servers[@]}"} 2> /dev/null || true' EXIT
python3 -I "$here/grpc_server.py" > "$out/plain.port" 2> "$out/plain.err" &
servers+=($!)
python3 -I "$here/grpc_server.py" --tls "$out/server.pem" "$out/server.key" > "$out/tls.port" 2> "$out/tls.err" &
servers+=($!)
for n in plain tls; do
  for ((i = 0; i < 600; ++i)); do [[ -s $out/$n.port ]] && break; sleep 0.05; done
  [[ -s $out/$n.port ]] || { echo "the server '$n' does not start:"; cat "$out/$n.err"; exit 1; }
  ports+=("$(< "$out/$n.port")")
done
mkdir -p "$out/data"
"$test" "${ports[@]}" "$out/ca.pem" "$out/data"
# What the servers had to say against the client is a failure too.
if grep -h SERVER "$out"/*.err; then exit 1; fi
