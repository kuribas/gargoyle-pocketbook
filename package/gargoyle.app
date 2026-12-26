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
    # The picker remembers the folder of the last game here.
    games=$(head -n 1 games-folder.txt 2>/dev/null | tr -d '\r')
    if [ -z "$games" ]; then
        games="$root/Interactive Fiction"
        mkdir -p "$games"
    fi

    rm -f "$choice"
    ./gargoyle --pick "$root" "$games" "$choice"
    [ -s "$choice" ] || break
    GARGLK_RESTORE=$(sed -n 2p "$choice") ./gargoyle "$(sed -n 1p "$choice")"
    echo "interpreter exit status: $?" >&2
done
rm -f "$choice"
