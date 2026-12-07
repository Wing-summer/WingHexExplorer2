#!/usr/bin/env bash
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
set -euo pipefail

case "$1" in
    linux)
        sudo apt-get -o Acquire::Retries=5 update
        sudo apt-get -o Acquire::Retries=5 install -y ninja-build libssl-dev libffi-dev libxkbcommon-dev libxkbcommon-x11-dev \
            libgl1-mesa-dev libegl-dev libxcb-cursor0 libx11-dev libxcb1-dev libx11-xcb-dev \
            libxcb-ewmh-dev libxcb-icccm4-dev libxcb-keysyms1-dev libxcb-util-dev \
            appstream desktop-file-utils librsvg2-bin shared-mime-info libarchive-tools fakeroot zstd makepkg pacman-package-manager \
            binutils pkg-config patchelf rpm cpio makeself zsync flatpak ostree xvfb weston
        flatpak remote-add --user --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo
        flatpak install --user -y flathub org.freedesktop.Platform//25.08 org.freedesktop.Sdk//25.08
        arch="$2"
        if [ "$arch" = aarch64 ]; then
            sudo apt-get -o Acquire::Retries=5 install -y clang-20 libclang-20-dev
            printf '%s\n' /usr/lib/llvm-20/bin >> "$GITHUB_PATH"
        fi
        tools="$PWD/build/packaging/$3/tools"
        mkdir -p "$tools"
        for name in linuxdeploy linuxdeploy-plugin-qt appimagetool; do
            organization=linuxdeploy
            if [ "$name" = appimagetool ]; then
                organization=AppImage
            fi
            image="$tools/$name-$arch.AppImage"
            curl --fail --location --retry 3 \
                "https://github.com/$organization/$name/releases/download/continuous/$name-$arch.AppImage" \
                --output "$image"
            chmod +x "$image"
            printf '#!/bin/sh\nexec "%s" --appimage-extract-and-run "$@"\n' "$image" > "$tools/$name"
            chmod +x "$tools/$name"
        done
        curl --fail --location --retry 3 \
            "https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-$arch" \
            --output "$tools/runtime-$arch"
        printf '%s\n' "$tools" >> "$GITHUB_PATH"
        ;;
    macos)
        brew install imagemagick librsvg makeself
        if [ "$2" != universal2 ]; then
            printf 'OPENSSL_ROOT_DIR=%s\n' "$(brew --prefix openssl@3)" >> "$GITHUB_ENV"
        else
            packaging/universal-openssl.sh
        fi
        ;;
    riscv64)
        apt-get update
        apt-get install -y sudo cmake ninja-build g++ git python3 python3-venv python3-pip \
            clang-21 libclang-21-dev libffi-dev libzstd-dev pkg-config ccache \
            qt6-base-dev qt6-base-private-dev qt6-svg-dev qt6-wayland qt6-tools-dev \
            qt6-l10n-tools qt6-translations-l10n libssl-dev libx11-xcb-dev \
            libxkbcommon-dev libxkbcommon-x11-dev libxcb-cursor0 libxcb-ewmh-dev \
            libxcb-icccm4-dev libxcb-keysyms1-dev libxcb-util-dev libegl-dev libgl1-mesa-dev \
            rpm cpio patchelf desktop-file-utils shared-mime-info libarchive-tools \
            makepkg pacman-package-manager fakeroot zstd makeself
        ;;
esac
