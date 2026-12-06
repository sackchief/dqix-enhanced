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
if [ -f boot.sav ]; then cp boot.sav replay.sav; else rm -f replay.sav; fi
MODE=$(sed -n 's/^mode = //p' settings.ini | head -1)
echo "== replaying $NAME: $FRAMES frames"
env DQIX_RTC="$RTC" DQIX_UTC_OFFSET="$UTC" DQIX_INPUT_FILE=input.txt DQIX_COVER=coverage-replay.txt DQIX_NO_COUNT=1 \
    DQIX_MODE="${MODE:-enhanced}" SDL_AUDIODRIVER=dummy "$@" \
    "$GAME/dqix" "$GAME/data/dqix.nds" "$GAME/data/code" "$FRAMES" 1 replay.sav > replay.log 2>&1 || true
python3 - <<'PY'
import os
def cov(p):
    d = {}
    for l in open(p):
        if l.startswith("#"): continue
        w = l.split()
        if len(w) >= 5: d[(w[0], w[1])] = int(w[2])
    return d
# The names in the save were replaced, so they're drawn with other letters: the game takes slightly
# different time here and there, and functions that run all the time (interrupts, locks) run a few more
# or fewer times. The same functions running and the same save at the end is what "reproduced" means.
a, b = cov("coverage.txt"), cov("coverage-replay.txt") if os.path.exists("coverage-replay.txt") else {}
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
