#!/bin/sh
# Replays a research session (Help > Research mode) exactly, and says whether it reproduced:
#   tools/research/replay.sh <session.zip> <game folder> [more environment, e.g. DQIX_TRACEFN=...]
# The game folder is a built game (dqix, data/dqix.nds, data/code). The session is unpacked in
# research-sessions/<zip name>/; afterwards it holds coverage-replay.txt (the functions that ran in the
# replay) and replay.sav (the save at the end), which are compared with the session's own.
# Headless by default (DQIX_HEADLESS=0 shows the window; SDL_VIDEODRIVER etc. pass through).
set -e
ZIP=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); GAME=$(cd "$2" && pwd); shift 2
NAME=$(basename "$ZIP" .zip)
OUT=research-sessions/$NAME
rm -rf "$OUT"; mkdir -p "$OUT"
python3 -c "import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); [open(sys.argv[2] + '/' + n.split('/')[-1], 'wb').write(z.read(n)) for n in z.namelist() if not n.endswith('/')]" "$ZIP" "$OUT"
cd "$OUT"
val() { sed -n "s/^$1: //p" info.txt | head -1 | cut -d' ' -f1; }
FRAMES=$(val frames); RTC=$(val rtc_base); UTC=$(val utc_offset)
cp settings.txt settings.ini
# Sessions from before v36.9-nightly7 replaced the names in the save's second block (the one a game is resumed from)
# without writing its checksums again, so the game wouldn't load it: written again here, in both saves.
python3 - <<'PY'
import os, struct, zlib
def fix(path):
    if not os.path.exists(path): return
    d = bytearray(open(path, "rb").read())
    for s in (0, 0x8000):
        b = d[s:s + 0x8000]
        if len(b) < 28644: continue
        r = lambda o: struct.unpack_from("<I", b, o)[0]
        if r(16) == zlib.crc32(b[20:36]) and r(36) == zlib.crc32(b[40:132]) and r(132) != zlib.crc32(b[136:28644]):
            struct.pack_into("<I", d, s + 132, zlib.crc32(b[136:28644]))
    open(path, "wb").write(d)
fix("boot.sav"); fix("now.sav")
PY
if [ -f boot.sav ]; then cp boot.sav replay.sav; else rm -f replay.sav; fi
MODE=$(sed -n 's/^mode = //p' settings.ini | head -1)
echo "== replaying $NAME: $FRAMES frames"
env DQIX_RTC="$RTC" DQIX_UTC_OFFSET="$UTC" DQIX_INPUT_FILE=input.txt DQIX_COVER=coverage-replay.txt DQIX_NO_COUNT=1 \
    DQIX_MODE="${MODE:-enhanced}" SDL_AUDIODRIVER=dummy "$@" \
    "$GAME/dqix" "$GAME/data/dqix.nds" "$GAME/data/code" "$FRAMES" 1 replay.sav > replay.log 2>&1 || true
python3 - <<'PY'
import os
def cov(p, since=0):
    d = {}
    for l in open(p):
        if l.startswith("#"): continue
        w = l.split()
        if len(w) >= 5 and int(w[4]) >= since: d[(w[0], w[1])] = d.get((w[0], w[1]), 0) + int(w[2])   # (overlays sharing an address: one line each since nightly7)
    return d
def first(p):
    f = [int(l.split()[3]) for l in open(p) if not l.startswith("#") and len(l.split()) >= 5]
    return min(f) if f else 0
# The names in the save were replaced, so they're drawn with other letters: the game takes slightly
# different time here and there, and functions that run all the time (interrupts, locks) run a few more
# or fewer times. The same functions running and the same save at the end is what "reproduced" means.
# (Some sessions only began counting after a while, at the frame of their first function: the replay is compared
# from there.)
since = first("coverage.txt")
a, b = cov("coverage.txt"), cov("coverage-replay.txt", since) if os.path.exists("coverage-replay.txt") else {}
if since: print(f"(the session counted from frame {since})")
same = sum(1 for k in a if b.get(k) == a[k])
print(f"functions: {len(a)} in the session, {len(b)} in the replay ({len(a.keys() & b.keys())} the same; "
      f"{same} ran exactly as many times)")
save_same = None
if os.path.exists("now.sav") and os.path.exists("replay.sav"):
    x, y = open("now.sav", "rb").read(), open("replay.sav", "rb").read()
    diff = sum(1 for i in range(min(len(x), len(y))) if x[i] != y[i])
    save_same = diff == 0 and len(x) == len(y)
    print("the save at the end:", "the same" if save_same else f"{diff} bytes differ")
print("reproduced" if a.keys() == b.keys() and save_same is not False else "NOT reproduced")
PY
