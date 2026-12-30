#!/usr/bin/env bash
# Build Craftknight Reforged from your own ROM dump.
# Linux, or Windows inside the "MSYS2 MINGW64" shell.
#   ./build.sh "path/to/Swordcraft Story 2.gba"
set -euo pipefail
ROM_ARG="${1:-}"
[ -n "$ROM_ARG" ] && ROM_ARG="$(realpath "$ROM_ARG")"
cd "$(dirname "$0")"
ROM=roms/swordcraft2_usa.gba
SHA1=cbc4382b1fff2e1b2d3112ae8fbf290aec662121

mkdir -p roms
if [ -n "$ROM_ARG" ] && ! [ "$ROM_ARG" -ef "$ROM" ]; then cp -f "$ROM_ARG" "$ROM"; fi
[ -f "$ROM" ] || { echo "ROM not found. Usage: ./build.sh path/to/game.gba"; exit 1; }
echo "$SHA1  $ROM" | sha1sum -c - >/dev/null 2>&1 || { echo "Wrong ROM: need the USA version (SHA-1 $SHA1)"; exit 1; }

git submodule update --init gbarecomp recomp-ui
# Only the engine's build dependencies (skips the large Android SDL checkout).
git -C gbarecomp submodule update --init external

# The patches build on each other, so they are applied as one series to a clean
# engine source tree. The stamp skips this when nothing changed.
PATCHES=("$PWD"/patches/*.patch)
STAMP=build/engine-patches.stamp
WANT="$(cat "${PATCHES[@]}" | sha1sum)"
if [ "$(cat "$STAMP" 2>/dev/null)" != "$WANT" ] ||
   ! git -C gbarecomp apply --reverse --check "${PATCHES[-1]}" 2>/dev/null; then
    git -C gbarecomp checkout -q -- src tools
    git -C gbarecomp clean -qfd -- src tools
    for p in "${PATCHES[@]}"; do git -C gbarecomp apply "$p"; done
    mkdir -p build
    echo "$WANT" > "$STAMP"
fi

# qa-stop = no interpreter: all game code is compiled ahead of time, and a
# function the recompiler missed stops the game with its address instead of
# being interpreted. INTERPRETER=1 ./build.sh restores the fallback.
PROFILE=qa-stop
if [ "${INTERPRETER:-0}" = 1 ]; then PROFILE=hle; fi

# Default is always Original Mode. Set BUILD_REMASTER=1 to build the separate
# experimental executable instead; the option is never enabled implicitly.
BUILD_TARGET=CraftknightReforged
REMASTER_APP=OFF
if [ "${BUILD_REMASTER:-0}" = 1 ]; then
    BUILD_TARGET=CraftknightRemaster
    REMASTER_APP=ON
fi

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DGBARECOMP_EXECUTION_PROFILE=$PROFILE \
    -DCRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP=$REMASTER_APP
# Each compile job can use a few GB of RAM. Raise JOBS if you have plenty.
cmake --build build --target "$BUILD_TARGET" -j "${JOBS:-4}"
echo "Done: build/$BUILD_TARGET"
