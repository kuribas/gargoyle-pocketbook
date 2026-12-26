#!/bin/sh
# Cross-compile Gargoyle for PocketBook. Needs build/deps (see README).
set -e
cd "$(dirname "$0")"
cmake -S garglk -B build/arm -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain/pocketbook.cmake" \
  -DCMAKE_BUILD_TYPE=Release -DINTERFACE=INKVIEW -DSOUND=NONE -DIMAGES=SYSTEM -DWITH_TTS=OFF \
  -DBUILD_SHARED_LIBS=OFF -DWITH_BUNDLED_FMT=ON -DWITH_FREEDESKTOP=OFF -DWITH_GLULXE=OFF "$@"
cmake --build build/arm -j6
