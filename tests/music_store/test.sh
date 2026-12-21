#!/bin/sh
# Headless test of the music pack store (modstore.c, download.c, unzip.c) on Linux: a local TLS server
# plays GitHub and a cloud drive. The catalog comes through a redirect, in chunks; the first pack is a
# zip with two recordings (and a text file, left out); the second link gives a web page (not shared).
set -e
cd "$(dirname "$0")"; R=../../runtime
W=${TMPDIR:-/tmp}/music_store.$$; mkdir -p $W; trap 'kill $SRV 2>/dev/null || true; rm -rf $W' EXIT
SDLC=$(sdl2-config --cflags); SDLL=$(sdl2-config --libs)
gcc -O1 -Wall -Wno-unused-parameter -DDQIX_TLS -I$R $SDLC harness.c $R/modstore.c $R/download.c $R/unzip.c $R/relay_tls.c -o $W/h $SDLL $(pkg-config --cflags --libs openssl) -lpthread
openssl req -x509 -newkey rsa:2048 -nodes -keyout $W/c.key -out $W/c.pem -days 2 -subj "/CN=localhost" -addext "subjectAltName=DNS:localhost" 2>/dev/null
PORT=$((20000 + $$ % 20000))
python3 - $W $PORT <<'P'
import sys, zipfile, os
w, port = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(os.path.join(w, "pack.zip"), "w") as z:
    z.writestr("Test Pack/BG_002.flac", os.urandom(1000) + b"x" * 200000, compress_type=zipfile.ZIP_DEFLATED)
    z.writestr("Test Pack/ME_001 - Fanfare.ogg", b"OggS" + b"y" * 5000, compress_type=zipfile.ZIP_DEFLATED)
    z.writestr("Test Pack/notes.txt", b"not a song")
open(os.path.join(w, "catalog.txt"), "w").write(f"""# test catalog
[Test Pack: Orchestral]
by = Tester
about = Two recordings for a test.
link = https://localhost:{port}/pack.zip
size = 1 MB
songs = 2

[Not Shared]
by = Someone
link = https://localhost:{port}/page

[No link]
by = nobody
""")
P
python3 server.py $W/c.pem $W/c.key $PORT $W > $W/srv.log 2>&1 & SRV=$!
while ! grep -q ready $W/srv.log 2>/dev/null; do sleep 0.1; done
mkdir -p $W/game && cd $W/game
set +e; SSL_CERT_FILE=$W/c.pem DQIX_MUSIC_CATALOG=https://localhost:$PORT/catalog.txt timeout 60 $W/h https://localhost:$PORT/pack.zip https://localhost:$PORT/page; rc=$?; set -e
echo "files: $(ls music/packs/*/ | tr '\n' ' ')"
[ $rc = 0 ] && python3 -c "import zipfile,sys; z=zipfile.ZipFile('music/share/My Pack.zip'); assert z.testzip() is None; n=sorted(z.namelist()); print('zip:', n); assert n==['BG_002.flac','ME_001 - Fanfare.ogg','pack.txt']" && [ -f "music/packs/Test Pack_ Orchestral/BG_002.flac" ] && [ ! -f "music/packs/Test Pack_ Orchestral/notes.txt" ] && echo "ALL OK" || { echo "FAILED ($rc)"; exit 1; }
