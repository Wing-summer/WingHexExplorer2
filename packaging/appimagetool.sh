#!/usr/bin/env bash
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
set -euo pipefail

# appimagetool writes the update index to its working directory.
output="${@: -1}"
cd -- "$(dirname -- "$output")"
exec appimagetool "$@"
