#!/usr/bin/env bash
# Starts the room servers multi_server_test talks to, on ports of their own on this machine alone, and runs it.
#   multi_server_test.sh <the test> <unused> <empty folder>         (port/scripts/test.sh does)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
test=$1 out=$3
. "$here/room_servers.sh"
mkdir -p "$out/data"
"$test" "${ports[@]}" "$out/ca.pem" "$out/data"
# What the servers had to say against the client is a failure too.
if grep -h SERVER "$out"/*.err; then exit 1; fi
