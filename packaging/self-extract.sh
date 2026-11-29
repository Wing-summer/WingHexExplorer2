#!/bin/sh
set -eu
destination=${1:-"$HOME/.local/opt"}
mkdir -p -- "$destination"
if [ -e "$destination/WingHexExplorer2" ]; then
    printf '%s\n' "WingHexExplorer2 already exists in $destination" >&2
    exit 1
fi
cp -Rp -- WingHexExplorer2 "$destination/"
printf '%s\n' "$destination/WingHexExplorer2"
