#!/usr/bin/env bash
# Starts the servers grpc_line_test talks to, on ports of their own on this machine alone, and runs it.
#   grpc_line_test.sh <the test> <grpc_tls13_front> <empty folder>         (port/scripts/test.sh does)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
test=$1 front=$2 out=$3
for n in ca other; do
  openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=test $n" -keyout "$out/$n.key" -out "$out/$n.pem" 2> /dev/null
done
openssl req -newkey rsa:2048 -nodes -subj /CN=localhost -keyout "$out/server.key" -out "$out/server.csr" 2> /dev/null
printf 'subjectAltName=DNS:localhost\n' > "$out/san"
openssl x509 -req -in "$out/server.csr" -CA "$out/ca.pem" -CAkey "$out/ca.key" -set_serial 1 -days 2 -extfile "$out/san" -out "$out/server.pem" 2> /dev/null

servers=() ports=()
trap 'kill ${servers[@]+"${servers[@]}"} 2> /dev/null || true' EXIT
serve() {  # name, command
  local name=$1; shift
  "$@" > "$out/$name.port" 2> "$out/$name.err" &
  servers+=($!)
}
port() {
  for ((i = 0; i < 600; ++i)); do [[ -s $out/$1.port ]] && break; sleep 0.05; done
  [[ -s $out/$1.port ]] || { echo "the server '$1' does not start:"; cat "$out/$1.err"; exit 1; }
  ports+=("$(< "$out/$1.port")")
}
serve plain python3 -I "$here/grpc_server.py"
serve tls python3 -I "$here/grpc_server.py" --tls "$out/server.pem" "$out/server.key"
serve old python3 -I "$here/grpc_server.py" --tls "$out/server.pem" "$out/server.key" --alpn http/1.1
port plain
serve tls13 "$front" "${ports[0]}" "$out/server.pem" "$out/server.key"
port tls; port tls13; port old
"$test" "${ports[@]}" "$out/ca.pem" "$out/other.pem"
# What the servers had to say against the client is a failure too.
if grep -h SERVER "$out"/*.err; then exit 1; fi
