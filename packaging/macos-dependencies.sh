#!/usr/bin/env bash
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
set -euo pipefail

# CMake 3.31 bases Darwin rpath support on the host macOS version.
python -m pip install --disable-pip-version-check 'cmake==4.1.3' 'ds-store==1.3.4' 'mac-alias==2.2.4' 'Pillow==13.0.0'
cmake_bin="$(python -c 'import sysconfig; print(sysconfig.get_path("scripts"))')"
printf '%s\n' "$cmake_bin" >> "$GITHUB_PATH"
"$cmake_bin/cmake" --version

root="$(realpath -m "$1")"
mkdir -p "$root"
cd "$root"

if [[ ! -d qt ]]; then
    qt_version="$("$QT_ROOT_DIR/bin/qmake" -query QT_VERSION)"
    python "$GITHUB_WORKSPACE/build/WingSetup/ci/macos-qt.py" qt "$qt_version"
fi

fetch() {
    curl --fail --silent --show-error --location --retry 3 --proto '=https' "$1" -o "$2"
}
openssl=3.5.9
release="https://github.com/openssl/openssl/releases/download/openssl-$openssl"
fetch "$release/openssl-$openssl.tar.gz" openssl.tar.gz
fetch "$release/openssl-$openssl.tar.gz.sha256" openssl.sha256
checksum="$(awk 'NR == 1 {print $1}' openssl.sha256)"
[[ "$checksum" =~ ^[[:xdigit:]]{64}$ ]]
printf '%s  openssl.tar.gz\n' "$checksum" | sha256sum -c
mkdir -p openssl
tar -xf openssl.tar.gz --strip-components=1 --no-same-owner --no-same-permissions -C openssl

fetch https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-20.1.2/compiler-rt/lib/builtins/os_version_check.c availability.c
printf 'WINGHEX_DARWIN_OPENSSL_SOURCE=%s/openssl\nWINGHEX_DARWIN_AVAILABILITY_SOURCE=%s/availability.c\nWINGHEX_DARWIN_QT=%s/qt\n' "$root" "$root" "$root" >> "$GITHUB_ENV"
