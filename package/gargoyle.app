#!/bin/sh
# Gargoyle for PocketBook: pick a game, play it, and repeat until "Exit".
root=/mnt/ext1
dir=$root/applications/gargoyle
choice=/tmp/gargoyle-choice

export XDG_CONFIG_HOME=$dir      # so settings are read from $dir/garglk.ini
export GARGLK_SAVE_DIR=$dir/saves
cd "$dir" || exit 1
exec 2>"$dir/log.txt"

while :; do
    rm -f "$choice"
    ./gargoyle --pick "$root/Interactive Fiction" "$choice"
    [ -s "$choice" ] || break
    ./gargoyle "$(cat "$choice")"
    echo "interpreter exit status: $?" >&2
done
rm -f "$choice"
