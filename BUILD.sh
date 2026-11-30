#!/bin/sh
# Dragon Quest IX for PC on Linux (and the Steam Deck): turns your own DQIX ROM
# into the PC game, in the "game" folder next to this file.
#
#   ./BUILD.sh <your ROM>              build (a .nds, or a .zip with one inside)
#   ./BUILD.sh                         the first .nds in the "rom" folder, or the last ROM used
#   ./BUILD.sh --prepare <your ROM>    for RecompLauncher (recomplauncher.json "prepare"):
#                                      the same, and if it fails, its last line says why
#   ./BUILD.sh --tools                 only get the build tools ready (and check them)
#
# Uses the system's gcc, make, python3 (with PyYAML) and SDL2's development files
# when they are all there (Debian/Ubuntu: sudo apt install build-essential
# python3-yaml libsdl2-dev; Fedora: sudo dnf install gcc make python3-pyyaml
# SDL2-devel; Arch: sudo pacman -S base-devel python-yaml sdl2). Otherwise (the
# Steam Deck, and any Linux without them) it downloads its own, once, into
# build-tools/ here (or ~/.local/share/dqix-enhanced/build-tools when this
# folder's path has a space): the same pinned set as the AppImage's (about
# 400 MB), no root or system changes needed. DQIX_OWN_TOOLS=1 uses them even when the
# system has its own.
cd "$(dirname "$0")" || exit 1

fail() { echo; echo "BUILD FAILED: $*"; exit 1; }

PREPARE= TOOLS_ONLY=
if [ "$1" = "--prepare" ]; then PREPARE=1; shift; fi
if [ "$1" = "--tools" ]; then TOOLS_ONLY=1; shift; fi

# the build tools: the system's, or our own in build-tools/ (see the top). Our own
# can't be in a folder whose path has a space (RecompLauncher installs into
# "Recomp Library"): the installer writes the path unquoted into scripts such as
# sdl2-config, and make cuts the compiler's path at the space. Then they go into
# ~/.local/share/dqix-enhanced/build-tools instead, the same for every copy.
TOOLS="$(pwd)/build-tools"
case "$TOOLS" in *" "*) TOOLS="${XDG_DATA_HOME:-$HOME/.local/share}/dqix-enhanced/build-tools" ;; esac
system_tools() {
    for t in gcc make python3 sdl2-config; do command -v $t >/dev/null 2>&1 || return 1; done
    python3 -c "import yaml" 2>/dev/null
}
use_own_tools() {
    ENV="$TOOLS/env"
    export PATH="$ENV/bin:$PATH" CONDA_PREFIX="$ENV" PYTHONNOUSERSITE=1
    if [ -d "$ENV/etc/conda/activate.d" ]; then
        for a in "$ENV"/etc/conda/activate.d/*.sh; do [ -f "$a" ] && . "$a"; done
    fi
    CC=; for c in "$(uname -m)-conda-linux-gnu-cc" "$(uname -m)-conda-linux-gnu-gcc"; do
        [ -x "$ENV/bin/$c" ] && { CC="$ENV/bin/$c"; break; }
    done
    [ -n "$CC" ] || return 1
    export CC
    export DQIX_OWN_SDL="$ENV/lib"          # tools/build-game.sh puts SDL2 next to the game and links to it there
    "$ENV/bin/python3" -c "import yaml" 2>/dev/null && [ -x "$ENV/bin/make" ] && [ -x "$ENV/bin/sdl2-config" ]
}
get_own_tools() {
    case "$(uname -m)" in
    x86_64)        PLAT=linux-64;      YML=packaging/linux/environment.yml ;;
    aarch64|arm64) PLAT=linux-aarch64; YML=packaging/linux/environment-aarch64.yml ;;
    *) fail "this computer's processor ($(uname -m)) has no ready-made build tools. Install gcc, make, python3 (with PyYAML) and SDL2's development files (see the top of BUILD.sh), then try again." ;;
    esac
    case "$TOOLS" in *" "*) fail "the build tools need a folder whose path has no space, and $TOOLS has one. Move this folder to one without spaces (or set XDG_DATA_HOME to one), then try again." ;; esac
    if [ -f "$TOOLS/ready" ] && [ "$(cat "$TOOLS/ready")" = "$(cksum < "$YML")" ] && use_own_tools; then return 0; fi
    echo "== Getting the build tools (only the first time: about 400 MB, a few minutes)"
    rm -rf "$TOOLS"; mkdir -p "$TOOLS" || fail "couldn't make the folder for the build tools ($TOOLS)."
    MM="$TOOLS/micromamba"
    URL="https://github.com/mamba-org/micromamba-releases/releases/latest/download/micromamba-$PLAT"
    if command -v curl >/dev/null 2>&1; then curl -fsSL --retry 3 -o "$MM" "$URL"
    elif command -v wget >/dev/null 2>&1; then wget -q -O "$MM" "$URL"
    else false; fi || fail "couldn't download the build tools (is the internet connected?). Or install gcc, make, python3 (with PyYAML) and SDL2's development files (see the top of BUILD.sh)."
    chmod +x "$MM"
    MAMBA_ROOT_PREFIX="$TOOLS/mamba" "$MM" create -y -q -p "$TOOLS/env" -f "$YML" \
        || fail "couldn't download the build tools (is the internet connected?). Try again; if it keeps failing, install gcc, make, python3 (with PyYAML) and SDL2's development files (see the top of BUILD.sh)."
    rm -rf "$TOOLS/mamba/pkgs"                     # the downloads, no longer needed
    use_own_tools || fail "the downloaded build tools don't work. Delete the folder $TOOLS and try again."
    cksum < "$YML" > "$TOOLS/ready"
    echo "   Build tools ready."
}
if [ -z "$DQIX_OWN_TOOLS" ] && system_tools; then
    echo "Build tools: this system's"
else
    get_own_tools
    echo "Build tools: our own ($TOOLS)"
fi
if [ -n "$TOOLS_ONLY" ]; then
    ${CC:-gcc} --version | head -1 && make --version | head -1 && python3 --version && echo "SDL2 $(sdl2-config --version)" || fail "the build tools don't work."
    exit 0
fi
ROM="$1"
if [ -z "$ROM" ]; then
    for f in rom/*.nds rom/*.zip; do [ -f "$f" ] && { ROM="$f"; break; }; done
fi
if [ -z "$ROM" ] && [ -f rom/last-rom.txt ]; then ROM=$(cat rom/last-rom.txt); fi
[ -n "$ROM" ] || fail "no ROM given. Run ./BUILD.sh <your Dragon Quest IX .nds>, or put it in the \"rom\" folder."
[ -f "$ROM" ] || fail "the ROM wasn't found (\"$ROM\"). Choose your own Dragon Quest IX .nds file, or a .zip with it inside."

# a ROM in a zip: take the .nds out into the "rom" folder
mkdir -p rom
case "$ROM" in
*.zip|*.ZIP)
    NDS=$(python3 - "$ROM" rom <<'PY'
import sys, zipfile, os
try:
    z = zipfile.ZipFile(sys.argv[1])
    names = [n for n in z.namelist() if n.lower().endswith('.nds')]
    if names:
        out = os.path.join(sys.argv[2], os.path.basename(names[0]))
        with open(out, 'wb') as f: f.write(z.read(names[0]))
        print(out)
except Exception:
    pass
PY
)
    [ -n "$NDS" ] || fail "no Dragon Quest IX ROM was found in the zip. Choose the .nds file itself, or a .zip with the .nds in it."
    ROM="$NDS" ;;
esac
case "$ROM" in /*) ;; *) ROM="$(pwd)/$ROM" ;; esac
echo "$ROM" > rom/last-rom.txt
echo "ROM: $ROM"

if sh tools/build-game.sh "$ROM"; then
    echo
    echo "Finished. Play with game/play.sh (or game/dqix)."
    exit 0
fi
if [ -n "$PREPARE" ] && [ -f build/last-error.txt ]; then fail "while $(cat build/last-error.txt)"; fi
fail "the text above says why."
