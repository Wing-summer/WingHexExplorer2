"""Package a Luau project using the host's shared dependency collector.
通过宿主共享的依赖收集服务打包 Luau 项目。
"""
from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import subprocess


def package(source: Path, destination: Path, host: Path | None = None,
            *, bytecode: bool = False, private_key: Path | None = None) -> None:
    executable = str(host.resolve()) if host else shutil.which('WingHexExplorer2')
    if not executable:
        raise ValueError('Pass --host with the WingHexExplorer2 executable')
    arguments = [executable, '--package', str(source.resolve(strict=True)),
                 '--output', str(destination.absolute())]
    if bytecode:
        arguments.append('--bytecode')
    if private_key:
        arguments += ['--sign-key', str(private_key.resolve(strict=True))]
    subprocess.run(arguments, check=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='.wluaproj file or standalone source')
    parser.add_argument('output', type=Path)
    parser.add_argument('--host', type=Path)
    parser.add_argument('--bytecode', action='store_true')
    parser.add_argument('--sign-key', type=Path)
    args = parser.parse_args()
    package(args.source, args.output, args.host,
            bytecode=args.bytecode, private_key=args.sign_key)


if __name__ == '__main__':
    main()
