#!/bin/sh
# Turn a Dragon Quest IX ROM into the PC game. Run by BUILD.bat inside MSYS2
# (UCRT64); also works on Linux with gcc, make, python3 (+ PyYAML) and SDL2.
#
#   tools/build-game.sh <rom.nds>
#
# Everything is made inside this folder:
#   build/   working files (the extracted code, the generated C, objects)
#   game/    the result: dqix.exe and everything it needs, including a copy
#            of the ROM, so the folder can be moved anywhere
set -e
STEP="starting"
# a step that fails without a message of its own still says which it was
# (also kept in build/last-error.txt: BUILD.bat --prepare ends on it for RecompLauncher)
trap 'rc=$?; if [ $rc -ne 0 ]; then echo; echo "   The build stopped while: $STEP (error $rc)."; mkdir -p build; echo "$STEP (error $rc)" > build/last-error.txt; fi' EXIT
cd "$(dirname "$0")/.."
rm -f build/last-error.txt
ROM="$1"
[ -f "$ROM" ] || { echo "No ROM given (or it doesn't exist): $ROM"; exit 1; }

STEP="checking the ROM"; echo "== Checking the ROM"
# no checksum: any version can be tried. The game code in the header says which it is.
CODE=$(dd if="$ROM" bs=1 skip=12 count=4 2>/dev/null | tr -cd 'A-Za-z0-9') || true
case "$CODE" in
YDQE) echo "   Dragon Quest IX (USA)" ;;
YDQP) echo "   Dragon Quest IX (Europe)" ;;
YDQJ) echo "   Dragon Quest IX (Japan): only the USA and European versions are supported; trying anyway" ;;
"")   echo "   Couldn't read the ROM file: $ROM"
      echo "   Is it still being copied, or open in another program? Is it a OneDrive file that isn't downloaded"
      echo "   (right-click it, Always keep on this device)? Then run this again."
      exit 1 ;;
*)    echo "   This doesn't look like Dragon Quest IX (game code '$CODE'); trying anyway" ;;
esac

PY=python3; command -v $PY >/dev/null 2>&1 || PY=python
command -v $PY >/dev/null 2>&1 || { echo "   Python is missing from the build tools (MSYS2). In the MSYS2 UCRT64 window run:"
    echo "   pacman -S mingw-w64-ucrt-x86_64-python mingw-w64-ucrt-x86_64-python-yaml"; echo "   then run this again."; exit 1; }
STEP="extracting the game's code (tools/extract_rom.py)"; echo "== Extracting the game's code"
$PY tools/extract_rom.py "$ROM" build/extract
STEP="recompiling it to C"; echo "== Recompiling it to C (about a minute)"
# the symbol map and address lists are the USA version's; region.py checks the ROM against them
# (a few changed calls are a ROM hack's own: build/region/mismatches.txt) and moves them for the European one
REGION=$($PY tools/region.py "$ROM" build/extract build/region)
if [ "$REGION" = eur ]; then CFG=build/region; CONFIG=build/region/arm9; else CFG=.; CONFIG=config/usa/arm9; fi
# code compiled for the other version (or before this check existed) doesn't link with this one: start over
if [ "$(cat build/obj/region.txt 2>/dev/null)" != "$REGION" ]; then
    rm -rf build/recomp build/obj/gen
    mkdir -p build/obj && echo "$REGION" > build/obj/region.txt
fi
# wrap.txt and the functions the cheats' live code mods patch (tools/cheats/livepatch.py, from the last build)
wrap_all() {
    if [ "$REGION" = eur ]; then LP=build/region/cheats-wrap.txt; else LP=build/cheats-wrap.txt; fi
    cat $CFG/wrap.txt > build/wrap-all.txt
    [ -f "$LP" ] && cat "$LP" >> build/wrap-all.txt || true
}
wrap_all
$PY recomp/build.py --extract build/extract --config $CONFIG --out build/recomp --hle $CFG/hle.txt --interpret $CFG/interpret.txt --patch $CFG/patches.txt --tags $CFG/tags.txt --wrap build/wrap-all.txt
$PY recomp/arm7.py --extract build/extract --out build/recomp7 --hle hle7.txt

# The Cheats menu's list (tools/cheats, from DQIX-Enhanced-AR by mogelpeter): every code checked against
# this ROM's own program. Optional: if it can't be made, the game builds without it.
STEP="making the cheat list"; echo "== Checking the cheats against your ROM"
mkdir -p game/data game/cheats
if ! cmp -s "$ROM" game/data/dqix.nds; then cp "$ROM" game/data/dqix.nds; fi   # (the list reads the monsters' names from it)
if $PY tools/cheats/catalog.py . >build/cheats.log 2>&1 && LIVE=$($PY tools/cheats/livepatch.py . build/recomp 2>>build/cheats.log); then
    if [ "$LIVE" = changed ]; then
        # code mods patch functions this build hasn't wrapped yet (the first build): those again, with the wraps
        STEP="recompiling the functions code mods patch"; echo "   recompiling the functions code mods change"
        [ "$REGION" = eur ] && $PY tools/region.py "$ROM" build/extract build/region >/dev/null
        wrap_all
        $PY recomp/build.py --extract build/extract --config $CONFIG --out build/recomp --hle $CFG/hle.txt --interpret $CFG/interpret.txt --patch $CFG/patches.txt --tags $CFG/tags.txt --wrap build/wrap-all.txt
    fi
    $PY tools/cheats/catalog.py . >>build/cheats.log 2>&1 || true
    grep -h "Cheat list:" build/cheats.log | tail -1
else
    echo "   (the cheat list couldn't be made: the game works without it; build/cheats.log says why)"
    rm -f game/cheats/catalog.txt
    $PY tools/cheats/livepatch.py --empty build/recomp
    if [ -s build/cheats-wrap.txt ]; then   # the last build wrapped functions for code mods: not any more
        rm -f build/cheats-wrap.txt build/region/cheats-wrap.txt; wrap_all
        $PY recomp/build.py --extract build/extract --config $CONFIG --out build/recomp --hle $CFG/hle.txt --interpret $CFG/interpret.txt --patch $CFG/patches.txt --tags $CFG/tags.txt --wrap build/wrap-all.txt
    fi
fi

# The program's icon: the game's own (the one the DS menu shows), made from the
# ROM like everything else, so nothing from the game is kept in this project.
# Optional: without it the exe has Windows' plain icon.
make_icon() {    # make_icon <rom> <dir> -> sets RES
    RES=
    mkdir -p "$2"
    command -v windres >/dev/null 2>&1 || return 0
    # The exe's details (Properties > Details): a program that says what it is and which version looks less
    # like an unknown one to antivirus programs (Windows Defender). (The compiler adds the manifest.)
    icon=
    ver=$(sed -n 's/^#define DQIX_VERSION "\(.*\)"/\1/p' runtime/version.h)
    nums=$(printf '%s' "$ver" | tr -c '0-9' ' ' | awk '{ printf "%d,%d,%d,0", $1, $2, $3 }')
    if $PY tools/rom_icon.py "$1" "$2/dqix.ico"; then icon='1 ICON "dqix.ico"'; fi
    cat > "$2/dqix.rc" <<RC
$icon
1 VERSIONINFO
FILEVERSION $nums
PRODUCTVERSION $nums
FILEOS 0x40004
FILETYPE 1
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904B0"
    BEGIN
      VALUE "CompanyName", "DQIX Enhanced (github.com/sackchief/dqix-enhanced)"
      VALUE "FileDescription", "Dragon Quest IX"
      VALUE "FileVersion", "$ver"
      VALUE "InternalName", "dqix"
      VALUE "LegalCopyright", "DQIX Enhanced contributors. Dragon Quest IX: Square Enix."
      VALUE "OriginalFilename", "dqix.exe"
      VALUE "ProductName", "DQIX Enhanced"
      VALUE "ProductVersion", "$ver"
      VALUE "Comments", "Built on this PC from the player's own copy of the game."
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
RC
    if (cd "$2" && windres dqix.rc -O coff -o dqix_res.o); then RES="$2/dqix_res.o"; [ -n "$icon" ] && echo "   icon: the game's own"; fi
}

# An update (the game's own, or RecompLauncher's) unpacks the files with the date they
# were committed, which can be older than this PC's last build: make then sees nothing
# new and keeps the old version's program (the game still says it's the old version).
# So the build remembers what the runtime looked like and compiles it again when it changed.
# (The generated C needs none of this: recomp/build.py only rewrites what changed.)
mkdir -p build/obj
RTSUM=$(cat build.mk runtime/* third_party/libslirp/*/* 2>/dev/null | cksum | tr -s ' ' '-')
CPUSUM=$(cat runtime/cpu.h runtime/coro.h 2>/dev/null | cksum | tr -s ' ' '-')
if [ "$(cat build/obj/runtime-sum.txt 2>/dev/null)" != "$RTSUM" ]; then
    rm -rf build/obj/rt build/obj/slirp
fi
# the game's code only depends on cpu.h; it takes long, so only when cpu.h really changed
# (a build from before this check counts as up to date)
if [ -f build/obj/cpu-sum.txt ] && [ "$(cat build/obj/cpu-sum.txt)" != "$CPUSUM" ]; then
    rm -rf build/obj/gen build/obj/gen7
fi

JOBS=$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)   # macOS has no nproc
# make, its output also kept in build/build.log; if it fails, the error lines again at the end
# (they scroll away among the warnings otherwise)
mk() {
    mkdir -p build
    { make "$@" 2>&1; echo $? > build/.make-rc; } | tee build/build.log
    rc=$(cat build/.make-rc 2>/dev/null || echo 1)
    if [ "$rc" != 0 ]; then
        echo
        echo "== What stopped it (all of it is in build/build.log):"
        grep -E "error|undefined reference|No rule to make" build/build.log | grep -v -E "Werror|^make.*Error [0-9]|warning" | head -25
        return "$rc"
    fi
}
STEP="compiling"; echo "== Compiling (the first time takes a while; later builds only redo what changed)"
mkdir -p game
case "$(uname -s)" in
MINGW*|MSYS*)
    EXE=game/dqix.exe
    make_icon "$ROM" build/icon
    # dqixcore.dll: the game again as a library, for the other players' DSes in a session
    mk -j"$JOBS" -f build.mk OS=Windows_NT GEN=build/recomp GEN7=build/recomp7 OBJ=build/obj FRONTEND=sdl OUT="$EXE" CORE=game/dqixcore.dll \
         CFLAGS="-O1 -w" DEFS=-DRECOMP_TRACE SDL_CFLAGS="$(sdl2-config --cflags)" SDL_LIBS="-lSDL2" \
         LDFLAGS="-static-libgcc -Wl,--stack,67108864" RES="$RES" "$EXE" core
    cp /ucrt64/bin/SDL2.dll game/
    # SDL3.dll too: the game uses SDL2, but some launchers (RecompLauncher) look for
    # SDL3.dll next to the game and stop with "failed loading SDL3 library" without it.
    # Best effort: a build without it still works.
    [ -f /ucrt64/bin/SDL3.dll ] || pacman -S --noconfirm --needed mingw-w64-ucrt-x86_64-sdl3 >/dev/null 2>&1 || true
    if [ -f /ucrt64/bin/SDL3.dll ]; then
        cp /ucrt64/bin/SDL3.dll game/
        # MSYS2's SDL3.dll needs DLLs of its own (libiconv-2.dll); without them next to the
        # game it can't load, and the launcher says it doesn't recognize it. Copy every
        # one it uses from /ucrt64/bin, and libiconv-2.dll in any case.
        for d in $(ldd /ucrt64/bin/SDL3.dll 2>/dev/null | grep -io '/ucrt64/bin/[^ ]*\.dll'); do cp "$d" game/; done
        [ -f /ucrt64/bin/libiconv-2.dll ] && cp /ucrt64/bin/libiconv-2.dll game/ || true
    else
        echo "   (SDL3.dll couldn't be added: only some launchers need it.)"
    fi ;;
*)
    EXE=game/dqix
    # with BUILD.sh's own build tools (build-tools/, no system SDL2): SDL2 goes next to the
    # game, which finds it there ($ORIGIN), so the game runs without the build tools. Their
    # SDL2 is sdl2-compat, which loads SDL3 (and SDL3 needs libiconv): those go there too.
    OWN_LD=
    if [ -n "$DQIX_OWN_SDL" ]; then
        OWN_LD='-static-libgcc -Wl,-rpath,\$$ORIGIN'
        for l in libSDL2-2.0.so.0 libSDL3.so.0 libiconv.so.2; do
            [ -e "$DQIX_OWN_SDL/$l" ] && cp -L "$DQIX_OWN_SDL/$l" game/
        done
    fi
    mk -j"$JOBS" -f build.mk GEN=build/recomp GEN7=build/recomp7 OBJ=build/obj FRONTEND=sdl OUT="$EXE" CORE=game/dqixcore.so PIC=-fPIC \
         CFLAGS="-O1 -w" DEFS=-DRECOMP_TRACE SDL_CFLAGS="${SDL_CFLAGS:-$(sdl2-config --cflags)}" SDL_LIBS="${SDL_LIBS:-$(sdl2-config --libs)}" \
         LDFLAGS="$OWN_LD" "$EXE" core
    # Their gcc also adds "-rpath <build-tools>/env/lib" to everything it links. That folder
    # has their own libGL, libEGL, libdrm, libX11...: SDL would load those instead of the
    # system's graphics drivers (software rendering, a black screen in Steam's Game Mode;
    # issue #72). Only the $ORIGIN part is kept.
    if [ -n "$DQIX_OWN_SDL" ]; then
        python3 tools/rpath_origin.py "$EXE" game/dqixcore.so || { echo "Couldn't set where the game finds its libraries."; exit 1; }
    fi ;;
esac

echo "$RTSUM" > build/obj/runtime-sum.txt; echo "$CPUSUM" > build/obj/cpu-sum.txt   # compiled: remember what from

echo "== Putting the game folder together"
mkdir -p game/data game/skins
rm -rf game/data/code && cp -r build/extract game/data/code     # the overlays (the game checks which is loaded)
if ! cmp -s "$ROM" game/data/dqix.nds; then cp "$ROM" game/data/dqix.nds; fi
cp skins/*.png skins/*.txt game/skins/ 2>/dev/null || true
mkdir -p game/backdrops && cp backdrops/*.png game/backdrops/ 2>/dev/null || true   # the main menu's art (Dynamic Widescreen)
mkdir -p game/fonts && cp fonts/* game/fonts/              # HD text (fonts/README.txt)
# optional files: the built-in Wi-Fi server's downloads and DQVC schedule
for src in extras/wfc wfc; do
    for g in "$src"/*/; do
        [ -f "$g/_list.txt" ] || continue
        mkdir -p "game/wfc/$(basename "$g")" && cp "$g"* "game/wfc/$(basename "$g")/"
    done
done
# DQVC's news: the one message that survives (Nintendo's last), from the fans'
# archive of Nintendo's download server. The quests and DQVC's sales are
# built into the game; the news is Square Enix's text, so it is fetched, not kept here.
if [ "$REGION" = eur ]; then GC=YDQP; NEWS=infomes_45.bin; else GC=YDQE; NEWS=infomes_47.bin; fi
if [ ! -f game/wfc/$GC/$NEWS ]; then
    mkdir -p game/wfc/$GC
    if curl -fsSL --max-time 30 -o game/wfc/$GC/$NEWS \
         https://raw.githubusercontent.com/InternalLoss/DLS1-Files/master/$GC/$NEWS; then
        echo "   DQVC news: fetched"
    else
        rm -f game/wfc/$GC/$NEWS; echo "   DQVC news: not fetched (optional; Sellma just has no news)"
    fi
fi
cat > game/play.bat <<'BAT'
@echo off
rem Dragon Quest IX (PC). Keys: arrows = D-pad, X = A, Z = B, S = X, A = Y, Q = L, W = R,
rem Enter = START, Right Shift = SELECT, mouse = touch screen, Tab = fast forward.
rem Every setting is in the menu bar at the top of the window.
cd /d "%~dp0"
dqix.exe data\dqix.nds data\code 0 1 dqix.sav
if errorlevel 1 pause
BAT
cat > game/play.sh <<'SH'
#!/bin/sh
cd "$(dirname "$0")" && exec ./dqix data/dqix.nds data/code 0 1 dqix.sav
SH
chmod +x game/play.sh
echo
case "$(uname -s)" in MINGW*|MSYS*) echo "== Done. The game is in the 'game' folder: double-click dqix.exe." ;; *) echo "== Done. The game is in the 'game' folder: run play.sh." ;; esac
