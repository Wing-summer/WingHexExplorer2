#!/usr/bin/env python3
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
"""Build, collect and review WingHexExplorer2 release artifacts."""

from __future__ import annotations

import argparse
from contextlib import ExitStack
from dataclasses import replace
from datetime import datetime, timezone
import hashlib
from io import BytesIO
import json
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import tomllib

PACKAGING = Path(__file__).resolve().parent
ROOT = PACKAGING.parent
MATRIX = json.loads((PACKAGING / "matrix.json").read_text(encoding="utf-8"))
APP = "WingHexExplorer2"
RECIPES = {"aur", "script"}


def version(tag: str) -> str:
    """Validate the version tag and return the package version."""
    if not re.fullmatch(r"v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-[0-9A-Za-z]+(?:[.-][0-9A-Za-z]+)*)?", tag):
        raise ValueError(f"Expected a WingHexExplorer2 version tag: {tag}")
    return tag[1:]


def digest(path: Path) -> str:
    """Compute the SHA-256 of a regular release file."""
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def command(*args: str | Path) -> None:
    """Execute one explicit argument vector."""
    subprocess.run([str(arg) for arg in args], check=True)


def command_with_log(log_path: Path, *args: str | Path) -> None:
    """Run a command while keeping its console output in a diagnostic file."""
    log_path.parent.mkdir(parents=True, exist_ok=True)
    argv = [str(arg) for arg in args]
    with log_path.open("w", encoding="utf-8", buffering=1) as log:
        with subprocess.Popen(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, encoding="utf-8", errors="replace") as process:
            assert process.stdout is not None
            for line in process.stdout:
                print(line, end="", flush=True)
                log.write(line)
            if exit_code := process.wait():
                raise subprocess.CalledProcessError(exit_code, argv)


def prepare_system_codegen(clang_version: str) -> None:
    """Install the binding generator with the system's LLVM libraries."""
    manifest = ROOT / "3rdparty/WingLuauQt/pyproject.toml"
    dependencies = tomllib.loads(manifest.read_text(encoding="utf-8"))["project"]["dependencies"]
    tsujikiri = next(requirement for requirement in dependencies if requirement.startswith("tsujikiri=="))
    command(sys.executable, "-m", "pip", "install", f"clang=={clang_version}",
            "jinja2>=3.1.6", "PyYAML>=6.0.3,<7")
    # Install the generator's runtime dependencies separately from the CLI tools.
    command(sys.executable, "-m", "pip", "install", "--no-deps", tsujikiri)
    command(sys.executable, "-c", "from clang.cindex import Index; Index.create()")


def subgroup(file: Path, payload: Path, arch: str, sdk: Path | None = None) -> None:
    """Place Finder shortcuts alongside the signed application."""
    from build import MODES, documentation, iconset

    app = payload / APP
    app.mkdir(parents=True)
    if sdk is None:
        command("ditto", "-x", "-k", file, app)
    else:
        command("bsdtar", "-xf", file, "-C", app)
        from macos_cross import shortcuts

        shortcuts(app, arch, sdk)
        documentation(app)
        return
    template = (PACKAGING / "macos-shortcut.applescript").read_text(encoding="utf-8")
    for name, option, icon in MODES:
        shortcut = app / f"{name}.app"
        command("osacompile", "-o", shortcut, "-e", template.replace("@MODE@", option))
        contents = shortcut / "Contents"
        plist = contents / "Info.plist"
        metadata = plistlib.loads(plist.read_bytes())
        metadata.update(CFBundleIdentifier=f"com.wingsummer.{name.lower()}",
                        CFBundleName=name, CFBundleDisplayName=name,
                        CFBundleIconFile=f"{name}.icns")
        metadata.pop("LSUIElement", None)
        plist.write_bytes(plistlib.dumps(metadata))
        iconset(ROOT / f"shared/{icon}.svg", contents / f"Resources/{name}.icns")
        executable = contents / "MacOS" / metadata["CFBundleExecutable"]
        slices = {"x86_64", "arm64"} if arch == "universal2" else {
            "arm64" if arch == "aarch64" else arch}
        command("lipo", executable, "-verify_arch", *sorted(slices))
        command("codesign", "--force", "--sign", "-", shortcut)
        command("codesign", "--verify", "--deep", "--strict", shortcut)
    documentation(app)


def render_dmg_background(destination: Path) -> None:
    """Save both Finder pixel densities in a single TIFF."""
    from PIL import Image

    appearance = os.environ.get("WINGHEX_DMG_APPEARANCE", "light")
    if appearance not in ("light", "dark"):
        raise ValueError("WINGHEX_DMG_APPEARANCE must be light or dark")
    name = "macos-dmg-background-dark.svg" if appearance == "dark" else "macos-dmg-background.svg"
    source = PACKAGING / name
    with ExitStack() as stack:
        images = []
        for scale in (1, 2):
            pixels = subprocess.check_output(["rsvg-convert", "--zoom", str(scale), source])
            frame = BytesIO()
            with Image.open(BytesIO(pixels)) as image:
                image.convert("RGB").save(frame, "TIFF", dpi=(72 * scale, 72 * scale))
            images.append(stack.enter_context(Image.open(frame)))
        images[0].save(destination, save_all=True, append_images=images[1:],
                       compression="tiff_deflate")


def dmg_finder_layout(directory: Path) -> None:
    """Render the background and position the two Finder installation items."""
    from ds_store import DSStore
    from mac_alias import (ALIAS_EJECTABLE_DISK, ALIAS_HFS_VOLUME_SIGNATURE,
                           ALIAS_KIND_FILE, ALIAS_NO_CNID, Alias, TargetInfo,
                           VolumeInfo)

    background = directory / ".background/background.tiff"
    background.parent.mkdir()
    render_dmg_background(background)
    image_path = background.relative_to(directory)
    # Resolve the image by volume-relative path. Catalog IDs and timestamps from
    # the staging filesystem do not identify anything on the new HFS+ volume.
    alias_date = datetime(2000, 1, 1, tzinfo=timezone.utc)
    alias = Alias(
        volume=VolumeInfo(APP, alias_date, ALIAS_HFS_VOLUME_SIGNATURE,
                          ALIAS_EJECTABLE_DISK, 0, b"\0\0", posix_path=f"/Volumes/{APP}"),
        target=TargetInfo(
            ALIAS_KIND_FILE, background.name, ALIAS_NO_CNID, ALIAS_NO_CNID,
            alias_date, b"\0" * 4, b"\0" * 4, posix_path=f"/{image_path.as_posix()}",
            carbon_path=":".join((APP, *image_path.parts))))

    with DSStore.open(str(directory / ".DS_Store"), "w+") as layout:
        layout["."]["vSrn"] = ("long", 1)
        layout["."]["icvl"] = ("type", b"icnv")
        layout["."]["bwsp"] = {
            "WindowBounds": "{{160, 140}, {560, 300}}",
            "ShowToolbar": False,
            "ShowStatusBar": False,
            "ShowPathbar": False,
            "ContainerShowSidebar": False,
        }
        layout["."]["icvp"] = {
            "viewOptionsVersion": 1,
            "backgroundType": 2,
            "backgroundImageAlias": alias.to_bytes(),
            "backgroundColorRed": 1.0,
            "backgroundColorGreen": 1.0,
            "backgroundColorBlue": 1.0,
            "arrangeBy": "none",
            "gridOffsetX": 0.0,
            "gridOffsetY": 0.0,
            "gridSpacing": 100.0,
            "iconSize": 88.0,
            "textSize": 13.0,
            "labelOnBottom": True,
            "showIconPreview": False,
            "showItemInfo": False,
        }
        layout[APP]["Iloc"] = (154, 130)
        layout["Applications"]["Iloc"] = (408, 130)


def configure(job: dict, package_version: str, build: Path, stage: Path,
              cmake_options: tuple[str, ...] = ()) -> None:
    """Compile the application and install the application components."""
    options = []
    if job["platform"] == "Darwin":
        slices = {"aarch64": "arm64", "x86_64": "x86_64", "universal2": "arm64;x86_64"}
        options.extend([f"-DCMAKE_OSX_ARCHITECTURES={slices[job['arch']]}",
                        "-DCMAKE_OSX_DEPLOYMENT_TARGET=14.4"])
    if os.environ.get("OPENSSL_USE_STATIC_LIBS") == "ON":
        options.append("-DOPENSSL_USE_STATIC_LIBS=ON")
    if job.get("system") in ("riscv64", "freebsd") or (
            job["platform"] == "Linux" and job["arch"] == "aarch64"):
        options.extend(["-DWINGHEX_USE_SYSTEM_CLANG=ON",
                        "-DWINGLUAUQT_BOOTSTRAP_PYTHON=OFF",
                        f"-DPython3_EXECUTABLE={sys.executable}"])
    if job.get("system") == "riscv64":
        options.extend(["-DWINGHEX_ENABLE_IPO=OFF", "-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG",
                        "-DCPPTRACE_USE_EXTERNAL_ZSTD=ON"])
        if os.environ.get("CCACHE_DIR"):
            options.extend(["-DCMAKE_C_COMPILER_LAUNCHER=ccache",
                            "-DCMAKE_CXX_COMPILER_LAUNCHER=ccache"])
    command_with_log(build / "configure.log", "cmake", "-S", ROOT, "-B", build,
                     "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                     f"-DWINGHEX_PACKAGE_VERSION={package_version}", *options, *cmake_options)
    command_with_log(build / "build.log", "cmake", "--build", build,
                     "--parallel", os.environ.get("WINGHEX_BUILD_JOBS", "2"))
    strip = [] if job["platform"] == "Windows" else ["--strip"]
    for component in ("WingHexPayload", "LuauModules", "LuauDefinitions"):
        command("cmake", "--install", build, "--prefix", stage, "--config",
                "Release", "--component", component, *strip)


def configure_mac_bundle(stage: Path, qt_target: Path | None = None) -> None:
    """Add bundle metadata before WingSetup deploys and signs the application."""
    from build import copy, iconset, qt_path, runtime_files, translations

    contents = stage / f"{APP}.app/Contents"
    resources = contents / "Resources"
    translations(resources / "translations", qt_target / "translations" if qt_target else None)
    iconset(ROOT / "images/application.svg", resources / "WingHexExplorer2.icns")
    iconset(ROOT / "images/project.svg", resources / "workspace.icns")
    plist = contents / "Info.plist"
    metadata = plistlib.loads(plist.read_bytes())
    metadata["CFBundleDisplayName"] = APP
    metadata["CFBundleIconFile"] = "WingHexExplorer2.icns"
    metadata["CFBundleDocumentTypes"] = [{
        "CFBundleTypeName": "WingHexExplorer2 workspace", "CFBundleTypeRole": "Editor",
        "CFBundleTypeExtensions": ["wingpro"], "CFBundleTypeIconFile": "workspace.icns"}]
    plist.write_bytes(plistlib.dumps(metadata))
    (resources / "qt.conf").write_text(
        "[Paths]\nPrefix=.\nPlugins=PlugIns\nTranslations=Resources/translations\n",
        encoding="utf-8")
    copy(stage / "lib/libWingPlugin.dylib", contents / "Frameworks/libWingPlugin.dylib")
    copy((qt_target / "plugins" if qt_target else qt_path("PLUGINS")) / "platforms/libqoffscreen.dylib",
         contents / "PlugIns/platforms/libqoffscreen.dylib")
    executables = contents / "MacOS"
    runtime_files(executables, executables)
    # Keep application-relative lookups while sealing data under Resources.
    for name in ("lang", "luaulib", "luaudef", "scripts", "plugin", "devdrv", "certs"):
        source = executables / name
        source.rename(resources / name)
        source.symlink_to(f"../Resources/{name}", target_is_directory=True)


def check_stage(stage: Path, platform: str) -> None:
    """Require translations, standard modules and declarations after CMake install."""
    from zipfile import ZipFile

    root = stage / f"{APP}.app/Contents/MacOS" if platform == "Darwin" else stage
    for locale in ("zh_CN", "zh_TW"):
        with ZipFile(root / f"lang/{locale}/winghex_tr.pak") as package:
            if set(package.namelist()) != {f"winghex_{locale}.qm", "about.md"} or package.testzip():
                raise ValueError(f"Invalid application language package for {locale}")
    if any(stage.rglob(".luau-modules.json")) or any(stage.rglob(".wing-luaulib.json")):
        raise ValueError("A Lua build-time inventory leaked into the installation")
    api = json.loads((ROOT / "luaulib/api.json").read_text(encoding="utf-8"))
    for name, entry in api.items():
        if not entry.get("builtin"):
            for suffix in (".luau", ".d.luau", "_api.luau"):
                if not (root / f"luaulib/{name}{suffix}").is_file():
                    raise ValueError(f"Missing installed system module: {name}{suffix}")
    for name in ("hexdoc.luau", "hexdoc_api.luau"):
        if not (root / "luaulib" / name).is_file():
            raise ValueError(f"Missing installed standard library file: {name}")
    definitions = root / "luaudef"
    if not (definitions / "WingLuauBind_public.d.luau").is_file():
        raise ValueError("Missing public Luau declarations")


def write_aur_pkgbuild(tag: str, recipe: str, destination: Path) -> Path:
    """Render the tagged or development AUR recipe."""
    package_version = version(tag)
    development = recipe == "aur-git"
    package_name = "winghexexplorer2-git" if development else "winghexexplorer2"
    ref = "#branch=dev" if development else "#tag=" + tag
    template = (PACKAGING / "recipes/PKGBUILD.in").read_text(encoding="utf-8")
    pkgbuild = destination / "PKGBUILD"
    destination.mkdir(parents=True, exist_ok=True)
    pkgbuild.write_text(template.replace("@NAME@", package_name)
                        .replace("@VERSION@", package_version.replace("-", ""))
                        .replace("@APP_VERSION@", package_version)
                        .replace("@REF@", ref), encoding="utf-8")
    return pkgbuild


def export_aur_recipes(tag: str, destination: Path) -> None:
    """Generate both local AUR Git checkout file pairs without building packages."""
    with TemporaryDirectory(prefix="winghex-aur-") as temporary:
        root = Path(temporary)
        for recipe, name in (("aur", "winghexexplorer2"), ("aur-git", "winghexexplorer2-git")):
            pkgbuild = write_aur_pkgbuild(tag, recipe, root / name)
            command("bash", "-n", pkgbuild)
            if recipe == "aur-git":
                snapshot = subprocess.check_output(
                    ["bash", "-ec", 'source "$1"; pkgver "$2" refs/remotes/origin/dev',
                     "bash", str(pkgbuild), str(ROOT)], text=True).strip()
                if not re.fullmatch(r"[0-9A-Za-z.]+", snapshot):
                    raise ValueError(f"Invalid AUR development version: {snapshot}")
                source = pkgbuild.read_text(encoding="utf-8")
                pkgbuild.write_text(re.sub(r"(?m)^pkgver=.*$", f"pkgver={snapshot}", source, count=1),
                                    encoding="utf-8")
            info = subprocess.check_output(["makepkg", "--printsrcinfo"], cwd=pkgbuild.parent, text=True)
            (pkgbuild.parent / ".SRCINFO").write_text(info, encoding="utf-8")
        for recipe in root.iterdir():
            output = destination / recipe.name
            output.mkdir(parents=True, exist_ok=True)
            for name in ("PKGBUILD", ".SRCINFO"):
                shutil.copyfile(recipe / name, output / name)


def package_job(job_id: str, tag: str, existing: Path | None,
                backends: list[str] | None = None, *, prepared: Path | None = None,
                qt_target: Path | None = None, sdk: Path | None = None) -> None:
    """Run the selected target lifecycle and export a checked job receipt."""
    from build import package_config, portable_tree, copy
    from wingsetup.config import load_config
    from wingsetup.core import run_target

    package_version = version(tag)
    job = dict(next(item for item in MATRIX if item["id"] == job_id))
    if backends is not None:
        if not set(backends).issubset(job["targets"]):
            raise ValueError("Backend does not belong to the selected job")
        job["targets"] = backends
    if os.environ.get("WINGHEX_RECIPES_ONLY") == "true":
        job["targets"] = [item for item in job["targets"] if item in RECIPES]
    elif os.environ.get("WINGHEX_SKIP_RECIPES") == "true":
        job["targets"] = [item for item in job["targets"] if item not in RECIPES]
    work = ROOT / "build/packaging" / job_id
    stage = work / "install"
    if prepared is not None and (not prepared.is_dir() or prepared.resolve() == stage.resolve()):
        raise ValueError(f"Expected a separate installed payload: {prepared}")
    if (qt_target is None) != (sdk is None):
        raise ValueError("Linux macOS packaging requires both the target Qt and the macOS SDK")
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    os.environ["WINGHEX_STAGE"] = str(stage)
    if set(job["targets"]) - RECIPES:
        if prepared is not None:
            shutil.copytree(prepared, stage, symlinks=True, dirs_exist_ok=True)
        elif existing is None:
            configure(job, package_version, work / "build", stage)
        else:
            for component in ("WingHexPayload", "LuauModules", "LuauDefinitions"):
                command("cmake", "--install", existing.resolve(), "--prefix", stage,
                        "--component", component)
        check_stage(stage, job["platform"])
        if job["platform"] == "Darwin":
            configure_mac_bundle(stage, qt_target)
        elif set(job["targets"]) & {"archive", "makeself"}:
            portable = work / "portable"
            if portable.exists():
                shutil.rmtree(portable)
            portable_tree(stage, portable / APP)

    if "aur" in job["targets"]:
        write_aur_pkgbuild(tag, "aur", work / "recipe-input/aur")

    config_path = work / "packages.json"
    config_path.write_text(json.dumps(package_config(job, stage, work, package_version, qt_target)),
                           encoding="utf-8")
    config = load_config(config_path)
    output = work / "receipt"
    if output.exists():
        shutil.rmtree(output)
    output.mkdir()
    recipes = work / "recipes"
    if recipes.exists():
        shutil.rmtree(recipes)
    items = []

    def record(path: Path, format_name: str, backend: str) -> None:
        """Archive one immutable output and describe it in the receipt."""
        suffix = {"zip": "zip", "inno": "exe", "makeself": "run"}.get(
            format_name, format_name)
        system = {"Darwin": "macos", "Windows": "windows"}.get(job["platform"],
                                                               job["platform"].lower())
        architecture = "arm64" if job["arch"] == "aarch64" else job["arch"]
        if format_name in ("appimage", "zsync"):
            filename = path.name
        elif backend == "aur":
            filename = f"{APP}-{package_version}-aur.tar.gz"
        else:
            filename = f"{APP}-{package_version}-{system}-{architecture}.{suffix}"
        destination = output / filename
        if destination.exists():
            raise ValueError(f"Duplicate release attachment {filename}")
        copy(path, destination)
        if sdk is not None or os.environ.get("GITHUB_ACTIONS") == "true":
            from verify import verify_artifact

            verify_artifact(destination, format_name, job["platform"], execute_payload=False,
                            mac_arch=architecture if sdk is not None else None)
        items.append({"file": filename, "sha256": digest(destination),
                      "format": format_name, "target": backend, "platform": system,
                      "arch": "any" if backend == "aur" else job["arch"]})

    for target, backend in zip(config.targets, job["targets"], strict=True):
        # Native package ordering and the application/release label have separate contracts.
        application = config.application
        if "-" in package_version and backend in ("rpm", "arch", "deb"):
            base, pre = package_version.split("-", 1)
            native = base + (pre.replace("-", ".") if backend == "arch"
                             else "~" + pre.replace("-", "."))
            application = replace(application, version=native)
        target_output = config.output / target.name
        if target_output.exists():
            shutil.rmtree(target_output)
        artifacts = run_target(replace(config, application=application), target)
        if backend in RECIPES:
            for item in artifacts:
                if item.kind != "recipe":
                    raise ValueError(f"Unexpected recipe artifact {item.path}")
                if backend == "aur":
                    record(item.path, item.format, backend)
                else:
                    copy(item.path, recipes / target.name / item.path.name)
            continue
        if backend == "macos":
            portable = work / "portable"
            if portable.exists():
                shutil.rmtree(portable)
            subgroup(artifacts[0].path, portable, job["arch"], sdk)
            for fmt in ("app.zip", "zip"):
                destination = work / f"family.{fmt}"
                destination.unlink(missing_ok=True)
                if sdk is None:
                    command("ditto", "-c", "-k", "--sequesterRsrc", "--keepParent",
                            portable / APP, destination)
                else:
                    command("bsdtar", "-a", "-cf", destination, "-C", portable, APP)
                record(destination, fmt, backend)
            dmg_root = work / "dmg"
            if dmg_root.exists():
                shutil.rmtree(dmg_root)
            copy(portable / APP, dmg_root / APP)
            (dmg_root / "Applications").symlink_to("/Applications", target_is_directory=True)
            dmg_finder_layout(dmg_root)
            destination = work / "family.dmg"
            destination.unlink(missing_ok=True)
            if sdk is None:
                command("hdiutil", "create", "-volname", APP, "-srcfolder", dmg_root,
                        "-format", "UDZO", destination)
            else:
                from wingsetup.backends.macos_cross import create_dmg

                create_dmg(dmg_root, destination, APP,
                           lambda args: subprocess.check_output(args, text=True))
            record(destination, "dmg", backend)
            continue
        for item in artifacts:
            if item.path.name.endswith(".AppImage"):
                form = "appimage"
            elif item.path.name.endswith(".AppImage.zsync"):
                form = "zsync"
            else:
                form = "inno" if backend == "inno" and item.path.suffix == ".exe" else item.format
            record(item.path, form, backend)

    if items:
        (output / "receipt.json").write_text(json.dumps(
            {"job": job_id, "tag": tag, "sha": os.environ.get("GITHUB_SHA", ""),
             "assets": items}, indent=2) + "\n", encoding="utf-8")


def formats(target: str) -> set[str]:
    """Return the expected formats for a matrix target."""
    return {"appimage": {"appimage", "zsync"}, "inno": {"zip", "inno"},
            "macos": {"dmg", "app.zip", "zip"}, "archive": {"tar.gz"},
            "arch": {"pkg.tar.zst"}}.get(target, {target})


def index(directory: Path, assets: list[dict], tag: str, sha: str) -> None:
    """Write a deterministic attachment manifest and SHA-256 file."""
    assets.sort(key=lambda item: item["file"])
    (directory / "release.json").write_text(json.dumps(
        {"tag": tag, "sha": sha, "prerelease": "-" in version(tag), "assets": assets},
        indent=2) + "\n", encoding="utf-8")
    (directory / "SHA256SUMS.txt").write_text(
        "".join(f"{item['sha256']}  {item['file']}\n" for item in assets),
        encoding="utf-8")


def checksum_table(checksum_file: Path, file_label: str) -> str:
    """Render the verified checksum list as a Markdown table."""
    lines = checksum_file.read_text(encoding="utf-8").splitlines()
    if not lines:
        return ""
    rows = [f"| {file_label} | SHA-256 |", "| --- | --- |"]
    for line in lines:
        digest, filename = line.split("  ", 1)
        filename = filename.replace("|", r"\|")
        rows.append(f"| `{filename}` | `{digest}` |")
    return "\n".join(rows)


def release_jobs() -> list[dict]:
    """Return the jobs enabled for automatic tagged releases."""
    return [job for job in MATRIX if job.get("release", True)]


def collect(source: Path, destination: Path, tag: str, sha: str) -> None:
    """Build the public attachment set only from complete and verified receipts."""
    jobs = {job["id"]: job for job in release_jobs()}
    expected = {job_id: {(target, fmt) for target in job["targets"]
                         if target != "script" for fmt in formats(target)}
                for job_id, job in jobs.items()}
    destination.mkdir()
    attachments = []
    for receipt in sorted(source.rglob("receipt.json")):
        data = json.loads(receipt.read_text(encoding="utf-8"))
        if data["job"] not in jobs:
            raise ValueError(f"Unexpected release receipt: {data['job']}")
        job = jobs[data["job"]]
        found = expected.pop(data["job"])
        platform = {"Windows": "windows", "Darwin": "macos"}.get(
            job["platform"], job["platform"].lower())
        if data["tag"] != tag or data["sha"] != sha:
            raise ValueError("Release receipt does not match the tag commit")
        for asset in data["assets"]:
            found.remove((asset["target"], asset["format"]))
            expected_arch = "any" if asset["target"] == "aur" else job["arch"]
            if asset["arch"] != expected_arch or asset["platform"] != platform:
                raise ValueError("Receipt platform or architecture does not match its job")
            name = asset["file"]
            if Path(name).name != name or name in {"release.json", "SHA256SUMS.txt"} or name.startswith("."):
                raise ValueError(f"Invalid attachment name: {name}")
            file = receipt.parent / name
            if digest(file) != asset["sha256"] or (destination / name).exists():
                raise ValueError(f"Duplicate or invalid release attachment: {name}")
            shutil.copy2(file, destination / name)
            attachments.append(asset)
        if found:
            raise ValueError(f"Missing assets for {data['job']}: {found}")
    if expected:
        raise ValueError(f"Missing release receipts: {', '.join(expected)}")
    index(destination, attachments, tag, sha)


def gitee_candidates(manifest: dict) -> list[dict]:
    """Select the mirror installers and prioritize the tagged AUR recipe."""
    wanted = {("windows", "x86_64", "inno"), ("linux", "x86_64", "appimage"),
              ("macos", "aarch64", "dmg")}
    candidates = []
    aur = None
    for asset in manifest["assets"]:
        key = (asset["platform"], asset["arch"], asset["format"])
        if key in wanted:
            wanted.remove(key)
            candidates.append(asset)
        elif key == ("linux", "any", "aur") and asset.get("target") == "aur":
            aur = asset
    if wanted:
        raise ValueError(f"Missing Gitee candidates: {wanted}")
    return [aur, *candidates] if aur is not None else candidates


def prepare_gitee(source: Path, destination: Path, limit: int, budget: int) -> None:
    """Prepare a private review artifact for the supported mirror assets."""
    manifest = json.loads((source / "release.json").read_text(encoding="utf-8"))
    destination.mkdir()
    selected = []
    notes = [f"# {APP} {manifest['tag']}", "",
             f"预发行 / Pre-release: {manifest['prerelease']}", ""]
    for asset in gitee_candidates(manifest):
        name = asset["file"]
        if Path(name).name != name:
            raise ValueError(f"Invalid Gitee attachment name: {name}")
        path = source / name
        if digest(path) != asset["sha256"]:
            raise ValueError(f"Invalid Gitee attachment checksum: {name}")
        size = path.stat().st_size
        if size > limit or size > budget:
            notes.append(f"- 跳过 / Skipped `{name}` ({size} bytes). 超出附件配额 / Quota exceeded.")
        else:
            budget -= size
            shutil.copy2(path, destination / name)
            selected.append(asset)
            notes.append(f"- 待审 / For review `{name}` ({size} bytes).")
    index(destination, selected, manifest["tag"], manifest["sha"])
    (destination / "RELEASE_NOTES.md").write_text("\n".join(notes) + "\n", encoding="utf-8")


def workflow_matrix() -> dict:
    """Group macOS packages into one runner while retaining per-target receipts."""
    enabled = release_jobs()
    jobs = [{"system": "native", "qt": "", **job}
            for job in enabled if job["platform"] != "Darwin"]
    macos = [job for job in enabled if job["platform"] == "Darwin"]
    if macos:
        hosts = {(job["runner"], job["qt"]) for job in macos}
        if len(hosts) != 1:
            raise ValueError("All macOS targets must share a runner and a host Qt SDK")
        [(runner, host_qt)] = hosts
        jobs.append({"system": "macos-cross", "runner": runner, "platform": "Darwin",
                     "arch": "universal2", "qt": host_qt, "id": "macos"})
    return {"include": jobs}


def main() -> None:
    """Dispatch the packaging and release-validation commands."""
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("matrix")
    codegen = sub.add_parser("prepare-system-codegen")
    codegen.add_argument("--clang-version", default="21.1.7")
    package = sub.add_parser("package")
    package.add_argument("job")
    package.add_argument("tag")
    package.add_argument("--build-dir", type=Path)
    package.add_argument("--backend", action="append")
    aur = sub.add_parser("aur-recipes", help="Export PKGBUILD and .SRCINFO for both AUR recipes")
    aur.add_argument("tag")
    aur.add_argument("destination", type=Path)
    combined = sub.add_parser("collect")
    combined.add_argument("source", type=Path)
    combined.add_argument("destination", type=Path)
    combined.add_argument("tag")
    combined.add_argument("sha")
    mirror = sub.add_parser("gitee")
    mirror.add_argument("source", type=Path)
    mirror.add_argument("destination", type=Path)
    mirror.add_argument("--limit", type=int, default=100_000_000)
    mirror.add_argument("--budget", type=int, default=1_000_000_000)
    args = parser.parse_args()
    if args.command == "matrix":
        print(json.dumps(workflow_matrix(), separators=(",", ":")))
    elif args.command == "prepare-system-codegen":
        prepare_system_codegen(args.clang_version)
    elif args.command == "package":
        package_job(args.job, args.tag, args.build_dir, args.backend)
    elif args.command == "aur-recipes":
        export_aur_recipes(args.tag, args.destination)
    elif args.command == "collect":
        collect(args.source, args.destination, args.tag, args.sha)
    else:
        prepare_gitee(args.source, args.destination, args.limit, args.budget)


if __name__ == "__main__":
    main()
