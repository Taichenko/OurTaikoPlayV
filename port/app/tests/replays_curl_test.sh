#!/usr/bin/env bash
# replays_curl_test against replays_site.py, with a certificate made for this run alone; nothing leaves this computer.
#   replays_curl_test.sh <program> <empty folder>
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
program=$1 dir=$2
cd "$dir"
for name in good bad; do
  openssl req -x509 -newkey rsa:2048 -nodes -days 2 -keyout $name.key -out $name.pem -subj "/CN=net.ourtaiko.org" \
    -extensions v3 -config <(printf '[req]\ndistinguished_name=n\n[n]\n[v3]\nsubjectAltName=DNS:net.ourtaiko.org\nbasicConstraints=CA:TRUE\n') 2> openssl.log
done
python3 -I "$here/replays_site.py" good bad port &
site=$!
trap 'kill $site 2> /dev/null || true' EXIT
for _ in $(seq 100); do [[ -s port ]] && break; sleep 0.1; done
unset http_proxy HTTPS_PROXY ALL_PROXY all_proxy NO_PROXY no_proxy
export https_proxy=http://127.0.0.1:$(cat port)
mkdir data
"$program" data good.pem
