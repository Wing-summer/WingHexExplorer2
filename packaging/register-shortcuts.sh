#!/bin/sh
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
applications=${XDG_DATA_HOME:-"$HOME/.local/share"}/applications
mkdir -p -- "$applications"
case "$root" in
    *\"*|*\$*|*\`*|*\\*|*%*) printf '%s\n' "Unsupported desktop entry path: $root" >&2; exit 1 ;;
esac
for entry in "$root"/share/applications/*.desktop; do
    awk -v root="$root" '{
        remaining = $0
        while ((offset = index(remaining, "@ROOT@")) != 0) {
            printf "%s%s", substr(remaining, 1, offset - 1), root
            remaining = substr(remaining, offset + 6)
        }
        print remaining
    }' "$entry" > "$applications/${entry##*/}"
done
