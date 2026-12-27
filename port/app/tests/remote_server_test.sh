#!/usr/bin/env bash
# Starts the room servers remote_server_test talks to, on ports of their own on this machine alone, and runs it: one by
# itself, and four that play against each other two by two.
#   remote_server_test.sh <the test> <unused> <empty folder>         (port/scripts/test.sh does)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
test=$1 out=$3
. "$here/room_servers.sh"
plain=http://127.0.0.1:${ports[0]} tls=https://localhost:${ports[1]}
players=() names=()
player() { mkdir -p "$out/data.$1"; "$test" "$1" "$2" "$out/ca.pem" "$out/data.$1" "$out/number" > "$out/$1.log" 2>&1 & players+=($!); names+=("$1"); }
player alone "$plain"
player quick-a "$plain"; player quick-b "$plain"  # over lines that break
player host "$tls"; player guest "$tls"           # by a private room's number, and all that may go wrong with a song
bad=0
for i in "${!players[@]}"; do
  wait "${players[$i]}" || { echo "${names[$i]} failed"; bad=1; }
  sed "s/^/${names[$i]}: /" "$out/${names[$i]}.log"
done
# What the servers had to say against the client is a failure too.
if grep -h SERVER "$out"/*.err; then bad=1; fi
exit $bad
