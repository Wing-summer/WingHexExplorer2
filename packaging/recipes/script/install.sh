#!/bin/sh
set -eu
if [ "$#" -ne 1 ]; then
    printf '%s\n' 'Usage: install.sh /path/to/extracted/WingHexExplorer2' >&2
    exit 2
fi
exec "$1/register-shortcuts.sh"
