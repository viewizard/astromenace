#!/bin/bash
# Web build, everything we need for web server will be in build-web/dist
#
# usage: web/build.sh [Release|Debug|RelWithDebInfo]
#
# EMSDK - path to Emscripten SDK (https://emscripten.org), ~/git/vendor/emsdk by default.
# Native build is used for gamedata.vfs creation, so, all native dependencies are needed too.

set -e

TYPE="${1:-Release}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build-web"
DIST="$OUT/dist"
EMSDK="${EMSDK:-$HOME/git/vendor/emsdk}"
JOBS="$(nproc)"

mkdir -p "$DIST"

# game data
cmake -S "$ROOT" -B "$OUT/native" -DCMAKE_BUILD_TYPE=Release -DDONTCREATEVFS=1 > /dev/null
cmake --build "$OUT/native" -j"$JOBS"
if [ ! -f "$OUT/gamedata.vfs" ] || [ -n "$(find "$ROOT/gamedata" "$ROOT/src/utils/fs2vfs.cpp" "$ROOT/src/build_config.h" -newer "$OUT/gamedata.vfs" -print -quit)" ]; then
	"$OUT/native/astromenace" --pack --rawdata="$ROOT/gamedata/" --dir="$OUT/"
fi
if [ "$OUT/gamedata.vfs" -nt "$DIST/gamedata.vfs.gz" ]; then
	gzip -9 -n -c "$OUT/gamedata.vfs" > "$DIST/gamedata.vfs.gz"
fi

# the game
# shellcheck disable=SC1091
source "$EMSDK/emsdk_env.sh" 2> /dev/null
emcmake cmake -S "$ROOT" -B "$OUT/$TYPE" -DCMAKE_BUILD_TYPE="$TYPE" > /dev/null
cmake --build "$OUT/$TYPE" -j"$JOBS"
cp "$OUT/$TYPE"/astromenace.{js,wasm} "$DIST/"

# the page, content hashes are used for data caching
hash() { sha256sum "$1" | cut -c1-16; }
sed -e "s/@DATA_HASH@/$(hash "$DIST/gamedata.vfs.gz")/" \
    -e "s/@DATA_SIZE@/$(stat -c %s "$OUT/gamedata.vfs")/" \
    -e "s/@GAME_HASH@/$(cat "$DIST"/astromenace.{js,wasm} | sha256sum | cut -c1-16)/" \
    "$ROOT/web/page.js" > "$DIST/page.js"
SIZE="$(( ($(stat -c %s "$DIST/gamedata.vfs.gz" "$DIST"/astromenace.{js,wasm} | paste -sd+) + 500000) / 1000000 ))"
sed -e "s/@DOWNLOAD_SIZE@/$SIZE/" "$ROOT/web/index.html" > "$DIST/index.html"
cp "$ROOT/web/touch.js" "$ROOT/share/astromenace_128.png" "$DIST/"
rm -rf "$DIST/licenses"
cp -r "$ROOT/licenses" "$DIST/licenses"
cp "$ROOT/LICENSE.md" "$DIST/licenses/"
echo "Done, see $DIST"
