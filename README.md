# Gargoyle for PocketBook

An unofficial port of [Gargoyle](https://github.com/garglk/garglk), the interactive fiction
player with nice typography, to PocketBook e-readers.

- Proportional fonts, ligatures, smart quotes and justified text
- On-screen keyboard, with pages of common words and compass directions
- Hold a finger on a word in the text to add it to your command
- Page buttons and taps turn the page
- Eight save slots per game, and a menu to continue from one when opening a game
- Interpreters for Z-machine, Glulx, TADS, Hugo, ADRIFT, Alan, AGT and more

It was made with the help of Claude, an AI assistant.

## Status

Runs on a PocketBook Verse Pro (PB634) with firmware 6.8. Other models are untested; the port
uses PocketBook's B288 SDK, so readers with the same chipset are the most likely to work.

Only Z-machine and Glulx games have been tried so far. There is no sound.

## Install

1. Download `gargoyle-pocketbook.zip` from the releases page and unzip it into the reader's main
   folder. This adds `gargoyle.app` and `gargoyle/` to `applications/`.
2. Put games in any folder on the reader. Gargoyle starts in `Interactive Fiction` in the main
   folder, and after that in the folder of the last game you played.
3. Eject the reader and open `gargoyle` from Apps.

Upgrading replaces `applications/gargoyle/garglk.ini`, so keep a copy if you changed it. Saved
games, in `applications/gargoyle/saves/`, are left alone.

## Controls

- **Tap** the left third of the text for the previous page, and the rest for the next page. The
  page buttons do the same.
- **Hold** a word to add it to your command.
- The top row switches between letters (**abc**), common **words**, the **compass**, and digits and
  symbols (**123**). **Hide** makes more room for the text.
- With **words**, tapping *examine*, holding *drawbridge* in the text, and tapping **Enter** is a
  whole command.
- Hold **Del** to keep deleting. On the pages with words and the compass, it deletes whole words.
- Gray keys, such as *look* and *N*, run a command right away.

If a game has saves, opening it offers to continue from one of them. This enters `restore` at the
game's first prompt. Some games start with a question instead, and don't accept that; use *restore*
on the **compass** page once the game has started.

## Settings

Edit `applications/gargoyle/garglk.ini`. The most useful settings are `propsize` (text size),
`leading` (line spacing), `justify`, and `zoom` (scales everything).

To use another font, add these lines below `propfont`, with the paths of your own font files:

```
propr  /mnt/ext1/system/fonts/MyFont-Regular.ttf
propi  /mnt/ext1/system/fonts/MyFont-Italic.ttf
propb  /mnt/ext1/system/fonts/MyFont-Bold.ttf
propz  /mnt/ext1/system/fonts/MyFont-BoldItalic.ttf
```

If something goes wrong, look in `applications/gargoyle/log.txt`.

## Build

On x86-64 Linux with git, curl, 7z, zstd, zip, cmake, make and pkg-config:

```
./setup.sh     # downloads about 1.5 GB, mostly the PocketBook SDK
./build.sh
./package.sh   # creates dist/gargoyle-pocketbook.zip
```

- `garglk/`: the Gargoyle source, from upstream commit `5dae685`. The port is in
  `garglk/garglk/sysinkview.cpp`, `launchinkview.cpp`, `fontinkview.cpp` and `CMakeLists.txt`.
  There is also a fix for justified text in `wintext.cpp`.
- `toolchain/`: CMake toolchain file, using KOReader's GCC with the SDK's InkView library
- `package/`: startup script and e-ink settings
- `mock/`: desktop stand-in for InkView that replays scripted taps and takes screenshots
- `hello/`: small app that reports a reader's screen, firmware and input events

Glulxe is left out because it needs a newer C library than the toolchain has. Git plays Glulx
games instead.

## Credits and license

Gargoyle is by Tor Andersson, Chris Spiegel and others. The compiler comes from KOReader's
[koxtoolchain](https://github.com/koreader/koxtoolchain). An
[earlier port by orontee](https://github.com/orontee/gargoyle-pocketbook-port) helped to find
the right SDK and libraries.

The port is under the GNU General Public License, version 2 or later, like Gargoyle itself (see
`LICENSE`). The interpreters, fonts and libraries have their own licenses, included in the package.
