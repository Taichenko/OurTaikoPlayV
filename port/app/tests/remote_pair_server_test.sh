#!/usr/bin/env bash
# Two whole games of two players who only have the screen and the buttons, in every way remote_pair_server_test.cpp knows.
# Each pair has a room of its own on grpc_server.py, and each player a line of their own to it, all on this machine alone.
#   remote_pair_server_test.sh <the test> <unused> <empty folder>         (port/scripts/test.sh does)
# OTPV_ONLY="songs far": only these.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
test=$1 out=$3
assets=${OTPV_ASSETS:-$here/../../../build/assets}
"$test" chart "$out/chart.json"
server_options=(--song fanmade "$out/chart.json")
. "$here/room_servers.sh"
players=() names=()
bad=0
for plan in ${OTPV_ONLY:-songs near far farther cuts quiet lost leaves lacks}; do
  case $plan in  # what each way to the server is like: ms, ms, packets in a hundred
    near) way=(--late 20 --jitter 10 --lost 1) ;;
    far) way=(--late 80 --jitter 30 --lost 2) ;;
    farther) way=(--late 200 --jitter 60 --lost 3) ;;
    *) way=() ;;
  esac
  for seat in 1 2; do
    name=$plan.$seat
    mkdir -p "$out/$name"
    python3 -I "$here/bad_line.py" "${ports[0]}" ${way[@]+"${way[@]}"} --seed "$seat" > "$out/$name.line" 2> "$out/$name.err" & servers+=($!)
    for ((i = 0; i < 600; ++i)); do [[ -s $out/$name.line ]] && break; sleep 0.05; done
    read -r line orders < "$out/$name.line"
    "$test" "$plan" "$seat" "$out" "http://127.0.0.1:$line" "$orders" "$out/$name" "$assets" > "$out/$name.log" 2>&1 & players+=($!); names+=("$name")
  done
done
for i in "${!players[@]}"; do
  wait "${players[$i]}" || { echo "${names[$i]} failed"; bad=1; }
  sed "s/^/${names[$i]}: /" "$out/${names[$i]}.log"
done
for log in "$out"/*.1.log; do
  other=${log%.1.log}.2.log name=$(basename "${log%.1.log}")
  # Song time 0 of the same song in both games, by this machine's clock. A slow way both ways alike costs nothing; what is
  # uneven about it goes into the measurement.
  limit=5
  case $name in near) limit=15 ;; far) limit=30 ;; farther) limit=60 ;; esac
  while read -r _ round at; do
    there=$(sed -n "s/^zero $round //p" "$other")
    [[ -n $there ]] || { echo "$name $round: 2P never began"; bad=1; continue; }
    awk -v a="$at" -v b="$there" -v name="$name $round" -v limit="$limit" 'BEGIN { d = (a - b) * 1000; printf "%s: 1P begins %.2f ms after 2P\n", name, d; exit d > limit || d < -limit }' || { echo "too far apart"; bad=1; }
  done < <(grep '^zero ' "$log")
  diff <(grep '^backdrop ' "$log") <(grep '^backdrop ' "$other") > /dev/null || { echo "$name: two backdrops"; bad=1; }
  # What each has counted for itself is what the other shows of it, and what the other counts from its strikes.
  for pair in "$log $other" "$other $log"; do
    read -r shows has <<< "$pair"
    while IFS= read -r line; do
      grep -qxF "own ${line#* }" "$has" || { echo "$name: $(basename "$shows") has of the other: $line"; bad=1; }
    done < <(grep -E '^(partner|recounted) ' "$shows" || true)
  done
  echo "$name: $(cat "$log" "$other" | grep -cE '^(partner|recounted) ' || true) counts compared"
done
if grep -h SERVER "$out"/*.err; then bad=1; fi
exit $bad
