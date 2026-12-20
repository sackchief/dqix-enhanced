#!/bin/sh
# Headless test of the same-place join (relay.c: relay_near, relay_set_lan): a local TLS server plays the relay.
#   1. /near answers an address           -> relay_near gives it
#   2. /near answers "-"                  -> none
#   3. /near answers something else       -> none (an older relay's message)
#   and the host's request carries &lan=
set -e
cd "$(dirname "$0")"; R=../../runtime
W=${TMPDIR:-/tmp}/relay_near.$$; mkdir -p $W; trap 'kill $SRV 2>/dev/null || true; rm -rf $W' EXIT
gcc -O1 -Wall -DDQIX_TLS -I$R harness.c $R/relay.c $R/relay_tls.c -o $W/h $(pkg-config --cflags --libs openssl) -lpthread
openssl req -x509 -newkey rsa:2048 -nodes -keyout $W/c.key -out $W/c.pem -days 2 -subj "/CN=localhost" -addext "subjectAltName=DNS:localhost" 2>/dev/null
PORT=$((20000 + $$ % 20000)); fail=0
try() {  # label answer expect
    python3 server.py $W/c.pem $W/c.key $PORT "$2" > $W/srv.log & SRV=$!
    while ! grep -q ready $W/srv.log 2>/dev/null; do sleep 0.1; done
    set +e; out=$(SSL_CERT_FILE=$W/c.pem DQIX_RELAY=https://localhost:$PORT timeout 20 $W/h $3 2>&1); rc=$?; set -e
    sleep 0.3; kill $SRV 2>/dev/null; wait $SRV 2>/dev/null || true
    echo "--- $1: exit $rc"; echo "$out" | grep -E "^near|^host"; grep "role=host" $W/srv.log | sed 's/.*\(&lan=[^ &]*\).*/  host request: \1/'
    [ $rc = 0 ] || { echo "FAIL"; fail=1; }
    grep -q "role=host.*&lan=192.168.1.5:5000" $W/srv.log || { echo "FAIL: no &lan= in the host's request"; fail=1; }
}
try "an address" "192.168.1.5:5000" 1
try "not the same place" "-" 0
try "an older relay" "not found" 0
[ $fail = 0 ] && echo "ALL OK" || { echo "FAILED"; exit 1; }
