# Copyright (C) 2026 WingSummer SPDX-License-Identifier: AGPL-3.0-only
"""Build and execute the three independent Luau project examples."""
import argparse
import json
import os
import shutil
from pathlib import Path
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[2]
EXAMPLES = ROOT / 'examples/luau-project'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host', type=Path, required=True)
    parser.add_argument('--probe', type=Path, required=True)
    args = parser.parse_args()
    host, probe = args.host.resolve(), args.probe.resolve()
    with tempfile.TemporaryDirectory(prefix='wing-luau-project-') as temporary:
        output = Path(temporary)
        env = dict(os.environ, QT_QPA_PLATFORM='offscreen',
                   XDG_CONFIG_HOME=str(output / 'config'), XDG_DATA_HOME=str(output / 'data'))

        def run(*arguments):
            result = subprocess.run([str(host), *map(str, arguments)], env=env,
                                    capture_output=True, timeout=60)
            assert result.returncode == 0, (arguments, result.stdout, result.stderr)
            return result.stdout

        # Copy each project to a separate root to exercise it without sibling sources.
        script = shutil.copytree(EXAMPLES / 'script', output / 'script-source')
        descriptor = script / 'luau-project.wluaproj'
        def run_script_project(path):
            report = run('--headless', path)
            assert b'luau-project: ok' in report and b'bundle API: ok' in report, report

        run_script_project(descriptor)
        assert b'standalone: ok' in run('--headless', script / 'scripts/standalone.luau')
        compiled = output / 'compiled'
        run('--compile', descriptor, '--output', compiled)
        resource = Path('assets/note.md')
        assert (compiled / resource).read_bytes() == (script / resource).read_bytes()
        assert not (compiled / 'scripts').exists()
        assert (compiled / '.luaurc').exists()
        assert (compiled / 'main.luauc').read_bytes().startswith(b'WINGLBC\0')
        for mode, extension in (('source', 'luau'), ('bytecode', 'luauc')):
            script_bundle = output / f'example-{mode}.wscr'
            arguments = ['--package', descriptor, '--output', script_bundle]
            if mode == 'bytecode':
                arguments.append('--bytecode')
            run(*arguments)
            with zipfile.ZipFile(script_bundle) as archive:
                manifest = json.loads(archive.read('bundle.json'))
                assert manifest['kind'] == 'script' and manifest['mode'] == mode
                assert f'lib/summary.{extension}' in manifest['modules']
                assert archive.read(resource.as_posix()) == (script / resource).read_bytes()
                assert f'scripts/standalone.{extension}' not in archive.namelist()
            run_script_project(script_bundle)

        for kind, name, suffix in [('plugin', 'summary', '.wingplg'),
                                   ('device', 'memory', '.wingdrv')]:
            source = shutil.copytree(EXAMPLES / kind, output / f'{kind}-source')
            descriptor = source / f'{name}.wluaproj'
            for mode in ('source', 'bytecode'):
                package = output / f'{name}-{mode}{suffix}'
                arguments = ['--package', descriptor, '--output', package]
                if mode == 'bytecode':
                    arguments.append('--bytecode')
                run(*arguments)
                with zipfile.ZipFile(package) as archive:
                    manifest = json.loads(archive.read('bundle.json'))
                    assert manifest['kind'] == kind
                    assert manifest['SDK'] == 22
                    assert manifest['mode'] == mode
                    assert 'assets/LICENSE' in archive.namelist()
                    assert 'manifest.json' not in archive.namelist()
        for locale in ('en_US', 'zh_CN', 'zh_TW'):
            subprocess.run([str(probe), str(output), locale], env=env,
                           check=True, timeout=60)
    print('Ordinary scripts and both plugin kinds passed from the canonical example sources')


if __name__ == '__main__':
    main()
