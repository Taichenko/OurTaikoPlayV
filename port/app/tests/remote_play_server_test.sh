#!/usr/bin/env bash
# Two whole games against each other in every way remote_play_server_test.cpp knows, each pair in a room of its own on
# grpc_server.py, all on this machine alone.
#   remote_play_server_test.sh <the test> <unused> <empty folder>         (port/scripts/test.sh does)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
test=$1 out=$3
assets=${OTPV_ASSETS:-$here/../../../build/assets}
"$test" chart "$out/chart.json"
server_options=(--song fanmade "$out/chart.json")
. "$here/room_servers.sh"
players=() names=()
bad=0
for plan in ${OTPV_ONLY:-songs:40001 cut:41001 leaves:42001 voided:43001 late:44001 gone:45001 loads:46001}; do
  for seat in 1 2; do
    name=${plan%:*}.$seat
    mkdir -p "$out/$name"
    "$test" "${plan%:*}" "$seat" "${plan#*:}" "http://127.0.0.1:${ports[0]}" "$out/$name" "$assets" > "$out/$name.log" 2>&1 & players+=($!); names+=("$name")
  done
done
for i in "${!players[@]}"; do
  wait "${players[$i]}" || { echo "${names[$i]} failed"; bad=1; }
  sed "s/^/${names[$i]}: /" "$out/${names[$i]}.log"
done
# Song time 0 of the same song in both games, by this machine's clock.
for log in "$out"/*.1.log; do
  other=${log%.1.log}.2.log
  while read -r _ round at; do
    there=$(sed -n "s/^zero $round //p" "$other")
    [[ -n $there ]] || continue
    awk -v a="$at" -v b="$there" -v name="$(basename "${log%.1.log}") $round" 'BEGIN { d = (a - b) * 1000; printf "%s: 1P begins %.2f ms after 2P\n", name, d; exit d > 5 || d < -5 }' || { echo "too far apart"; bad=1; }
  done < <(grep '^zero ' "$log")
done
# What the servers had to say against the client is a failure too.
if grep -h SERVER "$out"/*.err; then bad=1; fi
exit $bad
