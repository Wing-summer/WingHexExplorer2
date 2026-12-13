#!/usr/bin/env python3
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only

"""Build separate Darwin slices on Linux and combine their installed payloads."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import traceback
from zipfile import ZipFile

from release import APP, MATRIX, PACKAGING, ROOT, check_stage, command, configure, digest, package_job, version

ARCHITECTURES = {"arm64": "aarch64", "x86_64": "x86_64"}
BINARIES = (Path(f"{APP}.app/Contents/MacOS/{APP}"), Path("lib/libWingPlugin.dylib"))


def build_dependencies(sdk: Path, openssl: Path, availability_source: Path,
                       work: Path, architecture: str) -> tuple[Path, Path]:
    """Build target OpenSSL and LLVM availability builtins with the macOS SDK."""
    prefix = work / "openssl"
    runtime = work / "libclang_rt.osx.a"
    dependency_build = work / "openssl-build"
    dependency_build.mkdir(parents=True, exist_ok=True)
    target = f"--target={architecture}-apple-macos14.4"
    object_file = work / "availability.o"
    command("clang", target, "-isysroot", sdk, "-std=gnu17", "-fblocks",
            "-c", availability_source, "-o", object_file)
    command("llvm-ar", "rcs", runtime, object_file)
    commands = [
        ["env", "CC=clang", "AR=llvm-ar", "RANLIB=llvm-ranlib",
         str(openssl / "Configure"), f"darwin64-{architecture}-cc",
         "no-shared", "no-apps", "no-tests", f"--prefix={prefix}",
         "--libdir=lib", target, "-isysroot", str(sdk)],
        ["make", "-j", os.environ.get("WINGHEX_BUILD_JOBS", "2"), "build_libs"],
        ["make", "install_dev"],
    ]
    with (work / "openssl.log").open("w", encoding="utf-8") as log:
        for args in commands:
            subprocess.run(args, cwd=dependency_build, stdout=log, stderr=subprocess.STDOUT, check=True)
    return prefix, runtime


def build_slice(package_version: str, sdk: Path, qt_target: Path, qt_host: Path,
                openssl: Path, availability_source: Path, architecture: str,
                work_root: Path) -> None:
    """Compile and install a complete application payload for one target architecture."""
    job = next(job for job in MATRIX if job["platform"] == "Darwin"
               and job["arch"] == ARCHITECTURES[architecture])
    work = work_root / job["id"]
    dependencies, runtime = build_dependencies(sdk, openssl, availability_source, work, architecture)
    stage = work / "cross-install"
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir()
    configure(job, package_version, work / "build", stage, (
        f"-DCMAKE_TOOLCHAIN_FILE={PACKAGING / 'macos-linux.cmake'}",
        # Pass the SDK and architecture to QWindowKit's project-mode IPO probe.
        "-DCMAKE_POLICY_DEFAULT_CMP0137=NEW",
        f"-DCMAKE_OSX_SYSROOT={sdk}",
        f"-DCMAKE_FIND_ROOT_PATH={sdk};{qt_target};{dependencies}",
        f"-DCMAKE_PREFIX_PATH={qt_target};{dependencies}",
        f"-DQt6_DIR={qt_target / 'lib/cmake/Qt6'}",
        f"-DQT_HOST_PATH={qt_host}",
        f"-DOPENSSL_ROOT_DIR={dependencies}",
        "-DOPENSSL_USE_STATIC_LIBS=ON",
        f"-DWINGHEX_DARWIN_RUNTIME={runtime}",
        "-DWINGHEX_ENABLE_IPO=OFF",
    ))
    check_stage(stage, "Darwin")


def merge_slices(arm: Path, intel: Path, destination: Path) -> None:
    """Combine the Mach-O payloads and verify that all shared data is identical."""
    arm_paths = {item.relative_to(arm) for item in arm.rglob("*")}
    intel_paths = {item.relative_to(intel) for item in intel.rglob("*")}
    if arm_paths != intel_paths:
        raise ValueError(f"Different files in macOS slices: {sorted(arm_paths ^ intel_paths)}")
    for relative in sorted(arm_paths.difference(BINARIES)):
        left, right = arm / relative, intel / relative
        if left.is_symlink() and right.is_symlink() and left.readlink() == right.readlink():
            continue
        if left.is_dir() and right.is_dir() and not (left.is_symlink() or right.is_symlink()):
            continue
        if not left.is_file() or not right.is_file() or left.is_symlink() or right.is_symlink():
            raise ValueError(f"Unexpected file type in macOS slice: {relative}")
        if relative.name == "winghex_tr.pak":
            # CMake's ZIP operation records the time of each lrelease invocation.
            with ZipFile(left) as first, ZipFile(right) as second:
                if set(first.namelist()) == set(second.namelist()) and all(
                        first.read(name) == second.read(name) for name in first.namelist()):
                    continue
        if digest(left) != digest(right):
            raise ValueError(f"Different payload data in macOS slices: {relative}")
    for relative in BINARIES:
        for root, architecture in ((arm, "arm64"), (intel, "x86_64")):
            command("llvm-lipo", root / relative, "-verify_arch", architecture)
    if destination.exists():
        shutil.rmtree(destination)
    shutil.copytree(arm, destination, symlinks=True)
    for relative in BINARIES:
        merged = destination / relative
        command("llvm-lipo", "-create", arm / relative, intel / relative, "-output", merged)
        command("llvm-lipo", merged, "-verify_arch", "arm64", "x86_64")
    check_stage(destination, "Darwin")


def shortcuts(directory: Path, target: str, sdk: Path) -> None:
    """Build two mode bundles from one AppKit entry and sign each bundle."""
    from build import MODES, iconset
    from tempfile import TemporaryDirectory

    app_info = directory / f"{APP}.app/Contents/Info.plist"
    app_metadata = plistlib.loads(app_info.read_bytes())
    arches = ("arm64", "x86_64") if target == "universal2" else (
        "arm64" if target == "aarch64" else target,)
    with TemporaryDirectory() as temporary:
        work = Path(temporary)
        slices = []
        for arch in arches:
            output = work / f"open-{arch}"
            command("clang", f"--target={arch}-apple-macos14.4", "-isysroot", sdk,
                    "-fuse-ld=lld", "-fobjc-arc", "-fblocks", "-Wall", "-Wextra",
                    "-Werror", "-Os",
                    PACKAGING / "macos-mode.m", "-framework", "AppKit", "-framework",
                    "Foundation", "-o", output)
            slices.append(output)
        for name, mode, icon in MODES:
            bundle = directory / f"{name}.app"
            contents = bundle / "Contents"
            macos = contents / "MacOS"
            macos.mkdir(parents=True)
            executable = macos / name
            if len(slices) == 1:
                shutil.copy2(slices[0], executable)
            else:
                command("llvm-lipo", "-create", *slices, "-output", executable)
            executable.chmod(0o755)
            metadata = {
                "CFBundlePackageType": "APPL", "CFBundleName": name,
                "CFBundleDisplayName": name, "CFBundleExecutable": name,
                "CFBundleIdentifier": f"com.wingsummer.{name.lower()}",
                "CFBundleIconFile": f"{name}.icns",
                "CFBundleVersion": app_metadata["CFBundleVersion"],
                "CFBundleShortVersionString": app_metadata["CFBundleShortVersionString"],
                "WingHexMode": mode,
                "CFBundleDocumentTypes": [{
                    "CFBundleTypeName": "File", "CFBundleTypeRole": "Viewer",
                    "LSHandlerRank": "Alternate", "LSItemContentTypes": ["public.data"],
                }],
            }
            (contents / "Info.plist").write_bytes(plistlib.dumps(metadata))
            iconset(ROOT / f"shared/{icon}.svg", contents / f"Resources/{name}.icns")
            command("rcodesign", "--config-file", "/dev/null", "sign", bundle)


def main() -> None:
    """Build both architectures and assemble the universal2 installation."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tag", nargs="?")
    for argument in ("sdk", "qt-target"):
        parser.add_argument(f"--{argument}", type=lambda value: Path(value).resolve(strict=True),
                            required=True)
    for argument in ("qt-host", "openssl", "availability-source"):
        parser.add_argument(f"--{argument}", type=lambda value: Path(value).resolve(strict=True))
    purpose = parser.add_mutually_exclusive_group()
    purpose.add_argument("--check", action="store_true", help="build the arm64 application only")
    purpose.add_argument("--package-only", action="store_true", help="reuse both cross-install trees")
    purpose.add_argument("--release", action="store_true", help="build and package every architecture")
    options = parser.parse_args()
    if options.tag is None and not options.check:
        parser.error("a version tag is required for macOS packages")
    package_version = version(options.tag) if options.tag else ""
    work = ROOT / "build/packaging"
    ids = ("macos-arm64", "macos-x86_64", "macos-universal2")
    arm, intel, universal = (work / job / "cross-install" for job in ids)
    if not options.package_only:
        if not all((options.qt_host, options.openssl, options.availability_source)):
            parser.error("building requires --qt-host, --openssl and --availability-source")
    if options.check:
        build_slice(package_version, options.sdk, options.qt_target, options.qt_host,
                    options.openssl, options.availability_source, "arm64", work / "macos-check")
        return

    ready: dict[str, Path] = {}
    failed = False
    for arch, job, stage in zip(ARCHITECTURES, ids[:2], (arm, intel), strict=True):
        try:
            if not options.package_only:
                build_slice(package_version, options.sdk, options.qt_target, options.qt_host,
                            options.openssl, options.availability_source, arch, work)
            else:
                check_stage(stage, "Darwin")
            ready[job] = stage
        except (OSError, ValueError, subprocess.SubprocessError):
            traceback.print_exc()
            failed = True
    if len(ready) == 2:
        try:
            merge_slices(arm, intel, universal)
            ready[ids[2]] = universal
        except (OSError, ValueError, subprocess.SubprocessError):
            traceback.print_exc()
            failed = True
    if options.release or options.package_only:
        from wingsetup.model import SetupError

        for job, stage in ready.items():
            try:
                package_job(job, options.tag, None, prepared=stage,
                            qt_target=options.qt_target, sdk=options.sdk)
            except (OSError, ValueError, subprocess.SubprocessError, SetupError):
                traceback.print_exc()
                failed = True
    if failed:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
