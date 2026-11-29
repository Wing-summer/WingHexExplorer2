#!/usr/bin/env python3
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
"""Locate the selected Qt SDK and prepare its binding-generation metadata."""

import argparse
import hashlib
from http.client import IncompleteRead
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
from time import sleep
from urllib.error import HTTPError, URLError
from urllib.request import urlopen
import xml.etree.ElementTree as ET


REPOSITORY = "https://download.qt.io/online/qtsdkrepository"


def request(url: str, consume):
    """Retry transient failures while opening or reading a Qt repository response."""
    for attempt in range(3):
        try:
            with urlopen(url, timeout=90) as response:
                return consume(response)
        except (HTTPError, URLError, TimeoutError, ConnectionError, IncompleteRead) as error:
            if isinstance(error, HTTPError) and error.code not in (408, 429, 500, 502, 503, 504):
                raise
            if attempt == 2:
                raise
            print(f"Retrying {url} after {error}", flush=True)
            sleep(2 ** attempt)


def query(executable: str, key: str) -> str:
    """Read one property from a specific qmake."""
    return subprocess.check_output([executable, "-query", key], text=True).strip()


def qmake() -> str:
    """Locate qmake from the Qt SDK that builds the application."""
    root = os.environ.get("QT_ROOT_DIR")
    if root:
        sdk = Path(root) / "bin" / ("qmake.exe" if sys.platform == "win32" else "qmake")
        if not sdk.is_file():
            raise RuntimeError(f"Qt SDK qmake is missing: {sdk}")
        return str(sdk)
    for name in ("qmake6", "qmake-qt6", "qmake"):
        executable = shutil.which(name)
        if executable and query(executable, "QT_VERSION").startswith("6."):
            return executable
    raise RuntimeError("Qt 6 qmake is unavailable")


def qt_path(key: str) -> Path:
    """Resolve an installation directory using the selected qmake."""
    return Path(query(qmake(), "QT_INSTALL_" + key))


def package_archives(repository: str) -> dict[str, dict[str, str]]:
    """Map package IDs and archive names to URLs using Qt's metadata."""
    metadata = ET.fromstring(request(f"{repository}/Updates.xml", lambda response: response.read()))
    packages = {}
    for package in metadata.findall("PackageUpdate"):
        name = package.findtext("Name")
        version = package.findtext("Version")
        archives = package.findtext("DownloadableArchives")
        if name and version and archives:
            packages[name] = {archive: f"{repository}/{name}/{version}{archive}"
                              for archive in archives.split(", ")}
    return packages


def download(url: str, destination: Path) -> None:
    """Download an official archive and verify its published checksum."""
    print(f"Downloading {url}", flush=True)
    expected = request(f"{url}.sha1", lambda response: response.read()).decode("ascii").split()[0].lower()

    def save(response) -> None:
        """Start each archive transfer from an empty destination."""
        with destination.open("wb") as output:
            shutil.copyfileobj(response, output)

    request(url, save)
    with destination.open("rb") as archive:
        actual = hashlib.file_digest(archive, "sha1").hexdigest()
    if actual != expected:
        raise RuntimeError(f"Qt archive checksum mismatch: {url}")


def install_api_indexes() -> None:
    """Install the five QDoc indexes used by WingLuauQt beside the SDK docs."""
    sdk = qmake()
    version = query(sdk, "QT_VERSION")
    docs = Path(query(sdk, "QT_INSTALL_DOCS"))
    modules = ("qtcore", "qtgui", "qtnetwork", "qtuitools", "qtwidgets")
    indexes = [Path(module) / f"{module}.index" for module in modules]
    print(f"Qt {version} via {sdk}. QDoc indexes: {docs}", flush=True)
    if all((docs / path).is_file()
           and ET.parse(docs / path).getroot().get("version") == version
           for path in indexes):
        return

    # Qt shares these documentation archives across hosts and architectures.
    compact = version.replace(".", "")
    repository = f"{REPOSITORY}/all_os/qt/qt6_{compact}_unix_line_endings_src"
    archives = package_archives(repository)[f"qt.qt6.{compact}.doc"]
    with TemporaryDirectory() as directory:
        source = Path(directory)
        for path in indexes:
            archive = f"{path.stem}-documentation.tar.xz"
            download(archives[archive], source / archive)
            with tarfile.open(source / archive) as bundle:
                member = next((item for item in bundle
                               if item.name.removeprefix("./") == path.as_posix()
                               and item.isfile()), None)
                stream = bundle.extractfile(member) if member is not None else None
                if stream is None:
                    raise RuntimeError(f"Qt {version} QDoc index missing: {path}")
                with stream:
                    data = stream.read()
                if ET.fromstring(data).get("version") != version:
                    raise RuntimeError(f"Qt {version} QDoc index version mismatch: {path}")
                target = source / path
                target.parent.mkdir()
                target.write_bytes(data)
        for path in indexes:
            destination = docs / path
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source / path, destination)


def install_windows_x64(directory: Path, version: str) -> None:
    """Install the official MSVC x64 SDK from its split repository."""
    directory = directory.resolve()
    sdk = directory / version / "msvc2022_64"
    executable = sdk / "bin/qmake.exe"
    config = sdk / "bin/qt.conf"
    if not config.is_file():
        compact = version.replace(".", "")
        release = f"qt6_{compact}"
        repository = f"{REPOSITORY}/windows_x86/desktop/{release}/{release}_msvc2022_64"
        packages = package_archives(repository)
        package = f"qt.qt6.{compact}"
        archives = packages[f"{package}.win64_msvc2022_64"]
        archives.update(packages[f"{package}.addons.qtactiveqt.win64_msvc2022_64"])
        seven_zip = shutil.which("7z") or str(Path(os.environ["ProgramFiles"]) / "7-Zip/7z.exe")
        sdk.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory() as directory_name:
            temporary = Path(directory_name)
            for archive, url in archives.items():
                download(url, temporary / archive)
                subprocess.run([seven_zip, "x", "-y", "-bso0", f"-o{sdk}",
                                str(temporary / archive)], check=True)
        config.write_text("[Paths]\nPrefix=..\n", encoding="utf-8")
    if query(str(executable), "QT_VERSION") != version:
        raise RuntimeError(f"Incorrect Windows x64 Qt SDK version: {sdk}")
    for file, value in (("GITHUB_ENV", f"QT_ROOT_DIR={sdk}\nCMAKE_PREFIX_PATH={sdk}"),
                        ("GITHUB_PATH", str(sdk / "bin"))):
        with open(os.environ[file], "a", encoding="utf-8") as stream:
            stream.write(f"{value}\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("docs")
    windows = commands.add_parser("windows-x64")
    windows.add_argument("directory", type=Path)
    windows.add_argument("version")
    args = parser.parse_args()
    if args.command == "docs":
        install_api_indexes()
    else:
        install_windows_x64(args.directory, args.version)
