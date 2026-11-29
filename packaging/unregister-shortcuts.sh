#!/bin/sh
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
applications=${XDG_DATA_HOME:-"$HOME/.local/share"}/applications
for entry in "$root"/share/applications/*.desktop; do
    installed="$applications/${entry##*/}"
    if [ -f "$installed" ] && grep -Fq -- "\"$root/bin/WingHexExplorer2\"" "$installed"; then
        rm -- "$installed"
    fi
done
