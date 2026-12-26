#!/bin/sh
# Collect the ARM build into dist/gargoyle-pocketbook.zip; unzip it onto the reader.
set -e
cd "$(dirname "$0")"
strip=$PWD/sdk/kox/x-tools/arm-pocketbook-linux-gnueabi/bin/arm-pocketbook-linux-gnueabi-strip
out=build/package; app=$out/applications/gargoyle
rm -rf "$out"; mkdir -p "$app/licenses" dist
cp package/gargoyle.app "$out/applications/"
for f in build/arm/garglk/gargoyle build/arm/terps/*; do
    [ -f "$f" ] && [ -x "$f" ] && "$strip" -o "$app/$(basename "$f")" "$f"
done
cp garglk/fonts/Gargoyle-*.ttf garglk/fonts/unifont*.otf package/garglk.ini "$app/"
cp -r garglk/themes "$app/"
cp garglk/License.txt garglk/licenses/* "$app/licenses/" 2>/dev/null || cp garglk/License.txt "$app/licenses/"
cp deps/zlib/LICENSE "$app/licenses/zlib.txt"
cp deps/libpng/LICENSE "$app/licenses/libpng.txt"
cp deps/libjpeg-turbo/LICENSE.md "$app/licenses/libjpeg-turbo.txt"
cp deps/libjpeg-turbo/README.ijg "$app/licenses/libjpeg-ijg.txt"
cp deps/freetype/docs/FTL.TXT "$app/licenses/freetype.txt"
# The GPL asks for the source to be offered along with the binaries.
git -C garglk archive --prefix=garglk/ -o "$PWD/dist/gargoyle-pocketbook-source.tar.gz" HEAD
rm -f dist/gargoyle-pocketbook.zip
(cd "$out" && zip -qr ../../dist/gargoyle-pocketbook.zip applications)
