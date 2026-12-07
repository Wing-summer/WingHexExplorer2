#!/usr/bin/env python3
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
"""Build WingHexExplorer2 once per toolchain and package it with WingSetup."""

from __future__ import annotations

import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
from uuid import UUID

from wingsetup import BuildContext, ProjectHooks
from wingsetup.backends.flatpak import flatpak_options

from qt_sdk import qmake, qt_path

PACKAGING = Path(__file__).resolve().parent
ROOT = PACKAGING.parent
APP = "WingHexExplorer2"
APP_ID = "com.wingsummer.winghexexplorer2"
MODES = (("WingHexDiff", "--diff", "app-diff"),
         ("WingHexScript", "--script", "app-script"))
RECIPES = {"aur", "script"}
OPENSSL_SONAMES = ("libssl.so.3", "libcrypto.so.3")


def run(*args: str | Path, env: dict[str, str] | None = None) -> str:
    """Run a command and return its output."""
    return subprocess.check_output([str(item) for item in args], text=True, env=env).strip()


def copy(source: Path, destination: Path) -> None:
    """Copy a file or merge a directory while preserving relative symlinks."""
    destination.parent.mkdir(parents=True, exist_ok=True)
    if source.is_dir() and not source.is_symlink():
        shutil.copytree(source, destination, symlinks=True, dirs_exist_ok=True)
    else:
        if destination.is_symlink():
            destination.unlink()
        shutil.copy2(source, destination, follow_symlinks=False)


def documentation(destination: Path) -> None:
    """Install the previous package's documents plus both current READMEs."""
    for name in ("LICENSE", "README.md", "README_en.md", "authorband.svg",
                 "licenseband.svg", "screenshot.png", "Donate.jpg",
                 "CONTRIBUTING.md", "CODE_OF_CONDUCT.md", "images/application.svg"):
        copy(ROOT / name, destination / name)
    copy(ROOT / "images/author.jpg", destination / "author.jpg")

    for component in ("WingPlugin", "3rdparty/luau", "3rdparty/LuaBridge3",
                      "3rdparty/cpptrace", "3rdparty/CRaC", "3rdparty/WingLuauQt",
                      "3rdparty/WingCodeEdit", "3rdparty/cffi-luau", "3rdparty/qmicroz",
                      "3rdparty/Qt-Advanced-Docking-System", "3rdparty/qwindowkit",
                      "3rdparty/QHexView", "3rdparty/QConsoleWidget",
                      "3rdparty/QWingRibbon", "3rdparty/qtsingleapplication"):
        directory = ROOT / component
        for license_file in sorted(directory.iterdir()):
            if license_file.is_file() and license_file.name.lower().startswith(
                    ("license", "copying", "notice")):
                name = directory.name + "-" + license_file.name
                copy(license_file, destination / "licenses" / name)
    if libffi_root := os.environ.get("WINGHEX_LIBFFI_ROOT"):
        copyright_file = Path(libffi_root) / "share/libffi/copyright"
        if copyright_file.is_file():
            copy(copyright_file, destination / "licenses/libffi-copyright")


def translations(destination: Path, source: Path | None = None) -> None:
    """Deploy Qt's Simplified and Traditional Chinese UI catalogs."""
    tools = qt_path("BINS")
    if source is None:
        source = qt_path("TRANSLATIONS")
    converter = shutil.which("lconvert6") or shutil.which("lconvert-qt6")
    if converter is None:
        executable = "lconvert.exe" if sys.platform == "win32" else "lconvert"
        candidates = [tools / executable, qt_path("LIBEXECS") / executable]
        converter = next((str(p) for p in candidates if p.is_file()), None)
    for locale in ("zh_CN", "zh_TW"):
        base = source / f"qtbase_{locale}.qm"
        copy(base, destination / base.name)
        if converter is None:
            copy(source / f"qt_{locale}.qm", destination / f"qt_{locale}.qm")
            for catalog in source.glob(f"*_{locale}.qm"):
                copy(catalog, destination / catalog.name)
        else:
            # Flatten the meta-catalog so it does not need unused Qt module catalogs.
            catalogs = [base, *(file for name in ("qtactiveqt", "qtconnectivity")
                                if (file := source / f"{name}_{locale}.qm").is_file())]
            run(converter, "-o", destination / f"qt_{locale}.qm", *catalogs)


def runtime_files(source: Path, destination: Path) -> None:
    """Install executable-relative resources and create empty runtime directories."""
    for name in ("lang", "luaulib", "luaudef"):
        if (source / name).resolve() != (destination / name).resolve():
            copy(source / name, destination / name)
    for name in ("plugin", "devdrv", "certs", "scripts"):
        (destination / name).mkdir(parents=True, exist_ok=True)


def qt_configuration(app_dir: Path, plugins: Path, catalogs: Path) -> None:
    """Generate Qt paths relative to the executable for a non-bundle install."""
    (app_dir / "qt.conf").write_text(
        "[Paths]\nPrefix=.\n"
        f"Plugins={Path(os.path.relpath(plugins, app_dir)).as_posix()}\n"
        f"Translations={Path(os.path.relpath(catalogs, app_dir)).as_posix()}\n",
        encoding="utf-8")


def flatpak_runtime_libraries(ctx: BuildContext) -> dict[str, Path]:
    """Locate libraries provided by the installed Flatpak runtime."""
    options = flatpak_options(ctx)
    ref = f"{options.runtime}/{ctx.target.arch}/{options.runtime_version}"
    location = Path(run("flatpak", "info", f"--{options.installation}",
                        "--show-location", ref))
    files = location / "files"
    directories = (files / "lib", files / "lib64",
                   files / "lib" / f"{ctx.target.arch}-linux-gnu")
    return {file.name: file for directory in directories for file in directory.glob("*.so*")
            if file.is_file()}


def openssl_versions(file: Path) -> tuple[set[str], dict[str, set[str]]]:
    """Read the provided and required ELF OpenSSL symbol versions."""
    metadata = run("readelf", "--wide", "--dynamic", "--version-info", file,
                   env={**os.environ, "LC_ALL": "C"})
    definitions, _, dependencies = metadata.partition("Version needs section")
    pattern = r"\bName:\s+(OPENSSL_[A-Za-z0-9_.]+)"
    required = {name: set() for name in re.findall(
        r"\(NEEDED\)\s+Shared library: \[(lib(?:ssl|crypto)\.so\.[^\]]+)\]", metadata)}
    for entry in re.split(r"\bFile:\s+", dependencies)[1:]:
        name = entry.split(maxsplit=1)[0]
        if name in required:
            required[name] = set(re.findall(pattern, entry))
    return set(re.findall(pattern, definitions)), required


def flatpak_openssl(runtime: dict[str, Path], requirements: dict[str, set[str]]) -> tuple[Path, ...]:
    """Use a compatible runtime pair or return a single matching host pair."""
    def compatible(pair: tuple[Path, ...]) -> bool:
        if not all(path.is_file() for path in pair):
            return False
        ssl, crypto = pair
        ssl_versions, ssl_needs = openssl_versions(ssl)
        crypto_versions, _ = openssl_versions(crypto)
        return (requirements[ssl.name] <= ssl_versions
                and (requirements[crypto.name] | ssl_needs.get(crypto.name, set())) <= crypto_versions)

    if all(name in runtime for name in OPENSSL_SONAMES):
        pair = tuple(runtime[name] for name in OPENSSL_SONAMES)
        if compatible(pair):
            print("Flatpak uses the runtime OpenSSL pair")
            return ()

    host = Path(run("pkg-config", "--variable=libdir", "openssl"))
    pair = tuple(host / name for name in OPENSSL_SONAMES)
    if not compatible(pair):
        raise RuntimeError("Neither the Flatpak runtime nor the build host provides a compatible OpenSSL pair")
    print(f"Flatpak bundles both OpenSSL libraries from {host}")
    return pair


def unix_runtime(entry: Path, app_dir: Path, libraries: Path, plugins: Path,
                 *, flatpak_libraries: dict[str, Path] | None = None) -> None:
    """Bundle linked libraries and set relocatable ELF runpaths."""
    sdk_plugins = qt_path("PLUGINS")
    plugin_groups = {
        "platforms": ("libqxcb.so", "libqwayland*.so", "libqoffscreen.so"),
        "imageformats": ("libqsvg.so", "libqico.so", "libqjpeg.so"),
        "tls": ("libqopensslbackend.so", "libqcertonlybackend.so"),
        "wayland-decoration-client": ("*.so",),
        "wayland-graphics-integration-client": ("*.so",),
        "wayland-shell-integration": ("*.so",),
        "xcbglintegrations": ("*.so",),
        "printsupport": ("*.so",),
    }
    if flatpak_libraries is not None:
        plugin_groups["platformthemes"] = ("libqxdgdesktopportal.so",)
        # Decide the pair after reading the application's and Qt's requirements.
        for name in OPENSSL_SONAMES:
            (libraries / name).unlink(missing_ok=True)
    for group, patterns in plugin_groups.items():
        for pattern in patterns:
            files = tuple((sdk_plugins / group).glob(pattern))
            if group == "platforms" and not files and not (
                    sys.platform.startswith("freebsd") and "wayland" in pattern):
                raise RuntimeError(f"Missing Qt platform plugin {pattern}")
            if group == "platformthemes" and not files:
                raise RuntimeError(f"Missing Qt desktop portal plugin in {sdk_plugins}")
            for file in files:
                copy(file, plugins / group / file.name)

    sdk_libs = qt_path("LIBS").resolve()
    dependency_env = dict(os.environ)
    openssl_root = dependency_env.get("OPENSSL_ROOT_DIR")
    search_dirs = [str(libraries), str(sdk_libs)]
    if openssl_root:
        search_dirs.append(str(Path(openssl_root) / "lib"))
    dependency_env["LD_LIBRARY_PATH"] = os.pathsep.join(search_dirs)
    objects = [entry, *libraries.glob("*.so*"), *plugins.rglob("*.so")]
    visited = set()
    openssl_requirements: dict[str, set[str]] = {name: set() for name in OPENSSL_SONAMES}
    while objects:
        file = objects.pop()
        if file in visited or file.is_symlink():
            continue
        visited.add(file)
        dependencies = run("ldd", file, env=dependency_env)
        if "not found" in dependencies:
            raise RuntimeError(f"Unresolved dependencies for {file}:\n{dependencies}")
        if flatpak_libraries is not None and ("libssl.so" in dependencies or "libcrypto.so" in dependencies):
            _, required = openssl_versions(file)
            for name, versions in required.items():
                if name not in openssl_requirements:
                    raise RuntimeError(f"{file} directly requires unsupported Flatpak library {name}")
                openssl_requirements[name].update(versions)
        for line in dependencies.splitlines():
            match = re.search(r"=>\s+(/[^\s]+)", line)
            if not match:
                continue
            dependency = Path(match[1])
            if flatpak_libraries is not None and dependency.name.startswith(("libssl.so", "libcrypto.so")):
                continue
            missing_from_flatpak = (
                flatpak_libraries is not None and dependency.name not in flatpak_libraries)
            if (missing_from_flatpak
                    or dependency.name.startswith(("libQt6", "libssl.so", "libcrypto.so", "libffi.so"))
                    or dependency.resolve().is_relative_to(sdk_libs)
                    and dependency.name.startswith("libicu")):
                installed = libraries / dependency.name
                if not installed.exists():
                    copy(dependency.resolve(), installed)
                    objects.append(installed)
    if flatpak_libraries is not None:
        for library in flatpak_openssl(flatpak_libraries, openssl_requirements):
            installed = libraries / library.name
            copy(library.resolve(), installed)
            visited.add(installed)
    for file in visited:
        relative = Path(os.path.relpath(libraries, file.parent)).as_posix()
        run("patchelf", "--set-rpath", f"$ORIGIN/{relative}", file)


def hicolor_icon(source: Path, share: Path, context: str, identity: str) -> None:
    """Install SVG artwork in the scalable and standard size directories."""
    icons = share / "icons/hicolor"
    copy(source, icons / f"scalable/{context}/{identity}.svg")
    text = source.read_text(encoding="utf-8")
    start = text.index("<svg")
    end = text.index(">", start)
    root = text[start:end]
    if "viewBox=" not in root:
        raise ValueError(f"SVG has no viewBox: {source}")
    root = re.sub(r"""\s(?:width|height)=(?:"[^"]*"|'[^']*')""", "", root)
    for size in (16, 24, 32, 48, 64, 128, 256):
        output = icons / f"{size}x{size}/{context}/{identity}.svg"
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(text[:start] + root + f' width="{size}" height="{size}"'
                          + text[end:], encoding="utf-8")


def desktop_entries(share: Path, command: str, *, portable: bool = False,
                    single: bool = False) -> None:
    """Install entry metadata and the legacy workspace MIME icons."""
    entries = ((APP, "", "application"),) + (() if single else MODES)
    applications = share / "applications"
    applications.mkdir(parents=True, exist_ok=True)
    for name, option, icon in entries:
        identity = APP_ID if not option else f"{APP_ID}.{name}"
        source = ROOT / ("images/application.svg" if not option else f"shared/{icon}.svg")
        hicolor_icon(source, share, "apps", identity)
        template = PACKAGING / f"{identity}.desktop"
        text = template.read_text(encoding="utf-8")
        text = text.replace(f"Exec={APP} ", f"Exec={command} ", 1)
        if portable:
            text = text.replace(f"Icon={identity}",
                                f"Icon=@ROOT@/share/icons/hicolor/scalable/apps/{identity}.svg")
        (applications / template.name).write_text(text, encoding="utf-8")
    copy(PACKAGING / "x-winghex.xml", share / "mime/packages/x-winghex.xml")
    hicolor_icon(ROOT / "images/project.svg", share, "mimetypes", "application-x-winghex")


def portable_tree(stage: Path, destination: Path) -> None:
    """Assemble a relocatable Linux or FreeBSD tree with desktop registration."""
    app_dir = destination / "bin"
    entry = app_dir / APP
    copy(stage / APP, entry)
    runtime_files(stage, app_dir)
    libraries = destination / "lib"
    copy(stage / "lib", libraries)
    plugins = destination / "plugins"
    catalogs = destination / "translations"
    unix_runtime(entry, app_dir, libraries, plugins)
    translations(catalogs)
    qt_configuration(app_dir, plugins, catalogs)
    documentation(destination)
    desktop_entries(destination / "share", '"@ROOT@/bin/WingHexExplorer2"', portable=True)
    for name in ("register-shortcuts.sh", "unregister-shortcuts.sh"):
        copy(PACKAGING / name, destination / name)


def windows_shortcuts(directory: Path) -> None:
    """Write portable Windows Shell Links with relative targets and icons."""
    # MS-SHLLINK ShellLinkHeader and StringData. Omit absolute target data.
    shell_link = UUID("00021401-0000-0000-c000-000000000046").bytes_le
    relative_path, has_arguments, has_icon, unicode = 0x08, 0x20, 0x40, 0x80
    for name, option, icon in ((APP, "", ""), *MODES):
        flags = relative_path | unicode
        strings = [f".\\{APP}.exe"]
        if option:
            flags |= has_arguments | has_icon
            strings.extend((option, f".\\icons\\{icon}.ico"))
        header = struct.pack("<I16sIIQQQIiIHHII", 0x4C, shell_link, flags, 0,
                             0, 0, 0, 0, 0, 1, 0, 0, 0, 0)
        data = bytearray(header)
        for value in strings:
            encoded = value.encode("utf-16-le")
            data.extend(struct.pack("<H", len(encoded) // 2))
            data.extend(encoded)
        (directory / f"{name}.lnk").write_bytes(data + bytes(4))


def iconset(source: Path, destination: Path) -> None:
    """Convert artwork to an ICNS file for a macOS bundle."""
    import tempfile

    if sys.platform == "linux":
        chunks = bytearray()
        for size, kind in ((16, b"icp4"), (32, b"icp5"), (64, b"icp6"),
                           (128, b"ic07"), (256, b"ic08"), (512, b"ic09"),
                           (1024, b"ic10")):
            pixels = subprocess.check_output(["rsvg-convert", "-w", str(size),
                                              "-h", str(size), str(source)])
            chunks.extend(struct.pack(">4sI", kind, 8 + len(pixels)))
            chunks.extend(pixels)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(struct.pack(">4sI", b"icns", 8 + len(chunks)) + chunks)
        return

    with tempfile.TemporaryDirectory() as work:
        icons = Path(work) / "app.iconset"
        icons.mkdir()
        for size in (16, 32, 128, 256, 512):
            for scale in (1, 2):
                pixels = size * scale
                name = f"icon_{size}x{size}" + ("@2x" if scale == 2 else "")
                run("magick", source, "-background", "none", "-resize",
                    f"{pixels}x{pixels}", icons / f"{name}.png")
        destination.parent.mkdir(parents=True, exist_ok=True)
        run("iconutil", "-c", "icns", icons, "-o", destination)


class ApplicationHooks(ProjectHooks):
    """Add project resources to native WingSetup staging trees."""

    def deploy(self, ctx: BuildContext) -> None:
        """Place runtime files before the backend scans or signs binaries."""
        stage = Path(os.environ["WINGHEX_STAGE"])
        backend = ctx.target.backend
        if backend == "macos":
            return
        if backend == "archive":
            # The portable archive backend validates its entry at the staging root.
            # The final layout keeps the real entry inside the application directory.
            entry = (f"{APP}/{APP}.app/Contents/MacOS/{APP}"
                     if ctx.target.platform == "Darwin" else f"{APP}/bin/{APP}")
            (ctx.app_dir / ctx.executable_name).symlink_to(entry)
            return
        if backend in {"makeself", *RECIPES}:
            return
        if backend == "inno":
            runtime_files(stage, ctx.app_dir)
            copy(stage / "WingPlugin.dll", ctx.app_dir / "WingPlugin.dll")
            for _, _, icon in MODES:
                copy(ROOT / f"shared/{icon}.ico", ctx.app_dir / f"icons/{icon}.ico")
            windows_shortcuts(ctx.app_dir)
            copy(PACKAGING / "ChineseSimplified.isl",
                 ctx.app_dir / "installer/ChineseSimplified.isl")
            documentation(ctx.app_dir)
            return

        runtime_files(stage, ctx.app_dir)
        docs = ctx.prefix_dir / "share/doc/winghexexplorer2"
        documentation(docs)
        if backend == "deb":
            license_text = (ROOT / "LICENSE").read_text(encoding="utf-8")
            body = "\n".join(" " + (line or ".") for line in license_text.splitlines())
            (docs / "copyright").write_text(
                "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/\n"
                "Upstream-Name: WingHexExplorer2\n"
                "Source: https://github.com/Wing-summer/WingHexExplorer2\n\n"
                "Files: *\nCopyright: WingSummer\nLicense: AGPL-3.0-only\n\n"
                "License: AGPL-3.0-only\n" + body + "\n", encoding="utf-8")
        desktop_entries(ctx.prefix_dir / "share", APP, single=backend == "appimage")
        if backend == "appimage":
            metainfo = f"{APP_ID}.appdata.xml"
            copy(PACKAGING / metainfo, ctx.prefix_dir / "share/metainfo" / metainfo)
            copy(stage / "lib", ctx.layout.libraries)
            relative = Path(os.path.relpath(ctx.layout.libraries, ctx.app_dir)).as_posix()
            ctx.run(["patchelf", "--set-rpath", f"$ORIGIN/{relative}",
                     str(ctx.app_dir / APP)])
            translations(ctx.prefix_dir / "translations")
            return

        libraries = ctx.layout.libraries
        plugins = ctx.layout.plugins
        catalogs = ctx.prefix_dir / "translations"
        flatpak_libraries = None
        if backend in {"rpm", "arch"}:
            private = ctx.prefix_dir / "lib/winghexexplorer2"
            libraries, plugins, catalogs = (private / folder for folder in
                                             ("lib", "plugins", "translations"))
        if backend == "flatpak":
            catalogs = ctx.prefix_dir / "share/translations"
            flatpak_libraries = flatpak_runtime_libraries(ctx)
        copy(stage / "lib", libraries)
        unix_runtime(ctx.app_dir / APP, ctx.app_dir, libraries, plugins,
                     flatpak_libraries=flatpak_libraries)
        translations(catalogs)
        qt_configuration(ctx.app_dir, plugins, catalogs)

    def after_deploy(self, ctx: BuildContext) -> None:
        """Normalize per-platform metadata after the backend's deploy tool."""
        if ctx.target.backend == "archive":
            (ctx.app_dir / ctx.executable_name).unlink()
        if ctx.target.backend == "inno":
            translations(ctx.app_dir / "translations")
            qt_configuration(ctx.app_dir, ctx.app_dir, ctx.app_dir / "translations")
        if ctx.target.backend == "appimage":
            # The root PNG supplies the AppImage thumbnail. Desktop entries use SVG.
            thumbnail = ctx.deploy_dir / f"{APP_ID}.png"
            ctx.run(["rsvg-convert", "--width", "256", "--height", "256",
                     "--output", str(thumbnail), str(ctx.config.application.icon)])
            dir_icon = ctx.deploy_dir / ".DirIcon"
            dir_icon.unlink(missing_ok=True)
            dir_icon.symlink_to(thumbnail.name)
            # linuxdeploy's Qt plugin does not collect every dependency of the
            # Wayland plugins that were copied into the AppDir before deploy.
            unix_runtime(ctx.app_dir / APP, ctx.app_dir, ctx.layout.libraries,
                         ctx.layout.plugins)
            qt_configuration(ctx.app_dir, ctx.layout.plugins,
                             ctx.prefix_dir / "translations")
        if ctx.target.backend in {"rpm", "arch"}:
            base = ctx.prefix_dir / "lib/winghexexplorer2"
            for folder in ("lang", "luaulib", "luaudef", "scripts", "plugin", "devdrv", "certs"):
                destination = base / "bin" / folder
                destination.parent.mkdir(parents=True, exist_ok=True)
                (ctx.app_dir / folder).rename(destination)
            # Main entry and Qt content keep the relative geometry from the deploy stage.
            path = ctx.app_dir / APP
            path.rename(base / "bin" / APP)
            qt_configuration(base / "bin", base / "plugins", base / "translations")
            run("patchelf", "--set-rpath", "$ORIGIN/../lib", base / "bin" / APP)
            path.write_text('#!/bin/sh\nexec /usr/lib/winghexexplorer2/bin/WingHexExplorer2 "$@"\n',
                            encoding="utf-8")
            path.chmod(0o755)
            (ctx.app_dir / "qt.conf").unlink()


def package_config(job: dict, stage: Path, work: Path, version: str,
                   qt_target: Path | None = None) -> dict:
    """Return a WingSetup configuration for one checked-in matrix entry."""
    system = job["platform"]
    arch = job["arch"]
    executable = APP + {"Windows": ".exe", "Darwin": ".app"}.get(system, "")
    path = PACKAGING / f"{APP_ID}.desktop"
    application = {"id": APP_ID, "name": APP, "version": version,
                   "summary": "A free, powerful, cross-platform hex editor", "license": "AGPL-3.0-only",
                   "executable": str(stage / executable), "desktop": str(path),
                   "icon": str(ROOT / "images/application.svg")}
    options = {
        "appimage": {"appimagetool": str(PACKAGING / "appimagetool.sh"),
                     "plugins": ["qt"], "qt_platforms": ["xcb", "wayland", "offscreen"],
                     "libraries": [str(stage / "lib/libWingPlugin.so")],
                     "filename": "{name}-{version}-linux-{arch}.AppImage",
                     "update_information": f"zsync|https://github.com/Wing-summer/WingHexExplorer2/releases/download/v{version}/{APP}-{version}-linux-{arch}.AppImage.zsync",
                     "runtime_file": str(work / "tools" / f"runtime-{arch}"),
                     "environment": {"QMAKE": qmake() if "appimage" in job["targets"] else "qmake",
                                     "NO_STRIP": "1"}},
        "deb": {"package_name": "winghexexplorer2",
                "maintainer": "WingSummer <wing-summer@qq.com>",
                "depends": ["libc6", "libgl1", "libegl1", "libxcb-cursor0", "libxkbcommon-x11-0"]},
        "rpm": {"package_name": "winghexexplorer2"},
        "arch": {"package_name": "winghexexplorer2"},
        "flatpak": {"mode": "binary", "runtime": "org.freedesktop.Platform",
                    "sdk": "org.freedesktop.Sdk", "runtime_version": "25.08",
                    "installation": "user", "finish_args": [
                        "--share=ipc", "--socket=x11", "--socket=wayland",
                        "--share=network", "--filesystem=home", "--device=dri"]},
        "inno": {"formats": ["zip", "inno"], "script": str(PACKAGING / "installer.iss"),
                 "app_id": "{{2D42FCEE-E47D-4BF5-B77F-CCEF0A1C669B}",
                 "default_dir": "{commonpf}\\WingHexExplorer2",
                 "privileges": "admin",
                 "setup_icon": str(ROOT / "appicon.ico"),
                 "qt_args": ["--release", "--compiler-runtime", "--include-plugins",
                             "qwindows,qoffscreen,qopensslbackend"]},
        "macos": {"formats": ["app"],
                  "extra_executables": ["Contents/Frameworks/libWingPlugin.dylib",
                                        "Contents/PlugIns/platforms/libqoffscreen.dylib"]},
        "archive": {"payload": str(work / "portable")},
        "makeself": {"payload": str(work / "portable"),
                     "startup": str(PACKAGING / "self-extract.sh")},
        "aur": {"recipe": str(work / "recipe-input/aur")},
        "script": {"recipe": str(PACKAGING / "recipes/script"), "entry": "install.sh"},
    }
    if qt_target is not None:
        options["macos"].update(
            qt_sdk=str(qt_target),
            qt_plugins=[
                "platforms/libqcocoa.dylib", "styles/libqmacstyle.dylib",
                "imageformats/libqgif.dylib", "imageformats/libqico.dylib",
                "imageformats/libqjpeg.dylib", "imageformats/libqsvg.dylib",
                "iconengines/libqsvgicon.dylib", "tls/libqsecuretransportbackend.dylib",
                "networkinformation/libqapplenetworkinformation.dylib",
            ],
        )
    targets = {}
    for name in job["targets"]:
        target = {"arch": "any" if name in RECIPES else arch,
                  "platform": system, "backend": name,
                  "options": options[name]}
        if name == "inno":
            target["installation"] = {
                "publisher": "WingCloud", "homepage": "https://github.com/Wing-summer/WingHexExplorer2",
                "license_file": str(ROOT / "LICENSE"),
                "shortcuts": {"start_menu": False}, "launch_after_install": True,
                "file_types": [{"id": "workspace", "description": "WingHexExplorer2 workspace",
                                "extensions": [".wingpro"], "mime_type": "application/x-winghex",
                                "icons": {"windows": str(ROOT / "pro.ico")}}],
                "context_menu": [{"id": "open", "label": "Open with WingHexExplorer2",
                                  "targets": ["file"]}],
            }
        if name == "archive":
            target["executable"] = "{work}/winghex-archive-entry"
        targets[f"{job['id']}-{name}"] = target
    return {"schema_version": 1, "application": application, "targets": targets,
            "project": {"source": str(ROOT), "hooks": str(Path(__file__).resolve()) + ":ApplicationHooks"},
            "workspace": str(work / "stage"), "output": str(work / "dist")}


