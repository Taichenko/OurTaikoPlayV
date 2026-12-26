# For multi_server_test.sh and remote_server_test.sh, which have set `here` and `out`: two of grpc_server.py on this machine
# alone, whose `ports` are the plain one's and the one's behind TLS, with a certificate of $out/ca.pem's. They end with the
# script. `server_options`, where it is set: what else both are run with.
openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=test ca" -keyout "$out/ca.key" -out "$out/ca.pem" 2> /dev/null
openssl req -newkey rsa:2048 -nodes -subj /CN=localhost -keyout "$out/server.key" -out "$out/server.csr" 2> /dev/null
printf 'subjectAltName=DNS:localhost\n' > "$out/san"
openssl x509 -req -in "$out/server.csr" -CA "$out/ca.pem" -CAkey "$out/ca.key" -set_serial 1 -days 2 -extfile "$out/san" -out "$out/server.pem" 2> /dev/null

servers=() ports=()
trap 'kill ${servers[@]+"${servers[@]}"} 2> /dev/null || true' EXIT
python3 -I "$here/grpc_server.py" ${server_options[@]+"${server_options[@]}"} > "$out/plain.port" 2> "$out/plain.err" &
servers+=($!)
python3 -I "$here/grpc_server.py" ${server_options[@]+"${server_options[@]}"} --tls "$out/server.pem" "$out/server.key" > "$out/tls.port" 2> "$out/tls.err" &
servers+=($!)
for n in plain tls; do
  for ((i = 0; i < 600; ++i)); do [[ -s $out/$n.port ]] && break; sleep 0.05; done
  [[ -s $out/$n.port ]] || { echo "the server '$n' does not start:"; cat "$out/$n.err"; exit 1; }
  ports+=("$(< "$out/$n.port")")
done
