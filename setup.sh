#!/bin/sh
# Download the toolchain, InkView, Gargoyle and the libraries it needs, and
# build the libraries. Steps that are already done are skipped.
set -e
cd "$(dirname "$0")"
root=$PWD

for tool in git curl 7z zstd cmake make; do
    command -v $tool >/dev/null || { echo "please install $tool" >&2; exit 1; }
done

fetch() { # url file sha256
    [ -f "$2" ] || curl -fL --retry 3 -o "$2" "$1"
    echo "$3  $2" | sha256sum -c -
}

clone() { # dir tag url
    [ -d "$1" ] || git -c advice.detachedHead=false clone -q --depth 1 -b "$2" "$3" "$1"
}

mkdir -p sdk/kox deps build

if [ ! -d sdk/kox/x-tools ]; then
    fetch https://github.com/koreader/koxtoolchain/releases/download/2026.08/pocketbook.tar.zst \
        sdk/pocketbook.tar.zst 3dbd22d7f3f485681ca9e4baef7ed463f540ffeca88fa38ffc51b6d336ec2112
    tar --zstd -xf sdk/pocketbook.tar.zst -C sdk/kox
fi

inkview=SDK-B288/usr/arm-obreey-linux-gnueabi/sysroot/usr/local
if [ ! -f sdk/$inkview/include/inkview.h ]; then
    # A 1.3 GB download, of which only the InkView headers and library are used.
    fetch https://github.com/pocketbook/SDK_6.3.0/releases/download/6.8/SDK-B288-6.8.7z \
        sdk/SDK-B288-6.8.7z b924fbeba90e9258854e910c2c29a3105e6fb9c6e0e6de4cb13a015be3fc23e2
    7z x -y -bso0 -osdk sdk/SDK-B288-6.8.7z "$inkview/include" "$inkview/lib/libinkview.so"
fi

if [ ! -d garglk ]; then
    git init -q garglk
    git -C garglk remote add origin https://github.com/garglk/garglk.git
    git -C garglk fetch -q --depth 1 origin "$(cat patches/BASE)"
    git -C garglk checkout -q -b pocketbook FETCH_HEAD
    git -C garglk -c user.name=setup -c user.email=setup@localhost am -q "$root"/patches/*.patch
fi

clone deps/zlib v1.3.1 https://github.com/madler/zlib.git
clone deps/libpng v1.6.43 https://github.com/pnggroup/libpng.git
clone deps/libjpeg-turbo 3.0.3 https://github.com/libjpeg-turbo/libjpeg-turbo.git
clone deps/freetype VER-2-13-3 https://github.com/freetype/freetype.git

lib() { # name library cmake-options...
    name=$1 file=$2; shift 2
    [ -f "build/deps/lib/$file" ] && return
    cmake -S "deps/$name" -B "build/dep-$name" -DCMAKE_TOOLCHAIN_FILE="$root/toolchain/pocketbook.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$root/build/deps" -DCMAKE_INSTALL_LIBDIR=lib \
        -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON "$@"
    cmake --build "build/dep-$name" -j6
    cmake --install "build/dep-$name"
}
lib zlib libz.a
rm -f build/deps/lib/libz.so* # link statically
lib libpng libpng16.a -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DPNG_EXECUTABLES=OFF
lib libjpeg-turbo libturbojpeg.a -DENABLE_SHARED=OFF -DWITH_JPEG8=ON \
    -DCMAKE_ASM_FLAGS="-march=armv7-a -mfpu=neon -mfloat-abi=softfp"
lib freetype libfreetype.a -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON -DFT_DISABLE_BZIP2=ON \
    -DFT_DISABLE_PNG=ON -DFT_DISABLE_ZLIB=ON

echo "Ready: run ./build.sh, then ./package.sh"
