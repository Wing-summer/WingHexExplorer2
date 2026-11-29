#!/usr/bin/env bash
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
set -euo pipefail

work="$PWD/build/packaging/macos-universal2/openssl"
mkdir -p "$work"
archive="$work/source.tar.gz"
tag=openssl-3.5.4
curl --fail --location --retry 3 \
    "https://github.com/openssl/openssl/releases/download/$tag/$tag.tar.gz" --output "$archive"
curl --fail --location --retry 3 \
    "https://github.com/openssl/openssl/releases/download/$tag/$tag.tar.gz.sha256" --output "$archive.sha256"
expected=$(awk '{print $1}' "$archive.sha256")
actual=$(shasum -a 256 "$archive" | awk '{print $1}')
test "$expected" = "$actual"
for slice in arm64 x86_64; do
    mkdir -p "$work/source-$slice"
    tar -xzf "$archive" --strip-components=1 -C "$work/source-$slice"
    (
        cd "$work/source-$slice"
        target=darwin64-arm64-cc
        if [ "$slice" = x86_64 ]; then
            target=darwin64-x86_64-cc
        fi
        MACOSX_DEPLOYMENT_TARGET=14.4 ./Configure "$target" no-shared no-tests --prefix="$work/$slice"
        make -j 3
        make install_sw
    )
done
mkdir -p "$work/universal/lib"
cp -R "$work/arm64/include" "$work/universal/"
for library in libssl.a libcrypto.a; do
    lipo -create "$work/arm64/lib/$library" "$work/x86_64/lib/$library" \
        -output "$work/universal/lib/$library"
done
printf 'OPENSSL_ROOT_DIR=%s\nOPENSSL_USE_STATIC_LIBS=ON\n' "$work/universal" >> "$GITHUB_ENV"
