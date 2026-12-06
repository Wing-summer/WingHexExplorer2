#!/usr/bin/env python3
"""Extract application messages into the maintained Qt translation catalogs."""

import argparse
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE_DIRS = (
    "src",
    "3rdparty/QConsoleWidget",
    "3rdparty/QHexView",
    "3rdparty/Qt-Advanced-Docking-System/src",
    "3rdparty/QWingRibbon",
)
CATALOGS = (
    "lang/zh_CN/winghex_zh_CN.ts",
    "lang/zh_TW/winghex_zh_TW.ts",
)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lupdate", help="Use the specified Qt 6 lupdate executable")
    args = parser.parse_args()
    lupdate = (
        shutil.which(args.lupdate)
        if args.lupdate
        else shutil.which("lupdate6") or shutil.which("lupdate")
    )
    if not lupdate:
        parser.error("Qt 6 lupdate was not found. Pass its path with --lupdate.")

    command = [
        str(Path(lupdate).absolute()),
        *SOURCE_DIRS,
        "-no-obsolete",
        "-ts",
        *CATALOGS,
    ]
    return subprocess.run(command, cwd=ROOT).returncode


if __name__ == "__main__":
    raise SystemExit(main())
