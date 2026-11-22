# Copyright (C) 2026 WingSummer SPDX-License-Identifier: AGPL-3.0-only
"""Exercise compilation and packaging through the production application."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zipfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    binary = parser.parse_args().binary.resolve()
    with tempfile.TemporaryDirectory(prefix='wing-build-cli-') as temporary:
        root = Path(temporary)
        env = dict(os.environ, QT_QPA_PLATFORM='offscreen',
                   XDG_CONFIG_HOME=str(root / 'config'), XDG_DATA_HOME=str(root / 'data'))

        def run(*args, success=True):
            result = subprocess.run([str(binary), *map(str, args)], env=env,
                                    capture_output=True, timeout=60)
            assert (result.returncode == 0) == success, (args, result.returncode, result.stdout, result.stderr)
            return result

        def envelope(data):
            assert data[:8] == b'WINGLBC\0'
            assert data[8:12] == bytes([1, 1, 1, 0])
            assert struct.unpack_from('<I', data, 12)[0] == len(data) - 48
            assert hashlib.sha256(data[48:]).digest() == data[16:48]

        project = root / 'project'
        (project / 'modules').mkdir(parents=True)
        (project / 'wingluau.json').write_text('ordinary resource')
        (project / 'main.luau').write_text("assert(require('./modules/value').answer == 42)\nassert(require('./modules/value.luau').answer == 42)\nassert(require('@project/value').answer == 42)\nprint('compiled-project-ok')")
        (project / 'modules/value.luau').write_text('return {answer = 42}')
        (project / 'types.d.luau').write_text('declare Example: number')
        (project / '.luaurc').write_text(json.dumps(dict(aliases=dict(project='./modules'))))
        (project / '.wingignore').write_text('.wingluau-build\n.git/\n')
        output = root / 'main.luauc'
        run('--compile', project / 'main.luau', '-o', output)
        envelope(output.read_bytes())
        previous = output.read_bytes()
        run('--compile', '--script', project / 'main.luau', '-o', output, success=False)
        run('--compile', project / 'main.luau', '-o', output, '--optimization', '3', success=False)
        run('--compile', project / 'main.luau', success=False)
        assert output.read_bytes() == previous
        compiled = root / 'compiled'
        run('--compile', project, '-o', compiled)
        assert (compiled / 'wingluau.json').read_text() == 'ordinary resource'
        envelope((compiled / 'main.luauc').read_bytes())
        envelope((compiled / 'modules/value.luauc').read_bytes())
        assert (compiled / 'types.d.luau').read_bytes() == (project / 'types.d.luau').read_bytes()
        assert b'compiled-project-ok' in run('--headless', compiled / 'main.luauc').stdout
        run('--compile', project / 'wingluau.json', '-o', root / 'invalid.luauc', success=False)
        run('--compile', project, '-o', project / 'build', success=False)
        (project / 'modules/value.luau').write_text('local =')
        run('--compile', project, '-o', compiled, success=False)
        assert (compiled / 'main.luauc').read_bytes() == previous
        (project / 'modules/value.luau').write_text('return {answer = 42}')
        (project / 'manifest.json').write_text(json.dumps(dict(Id='BuildCliTest')))
        package = root / 'plugin.wingplg'
        run('--package', project, '-o', package)
        with zipfile.ZipFile(package) as archive:
            envelope(archive.read('main.luauc'))
            envelope(archive.read('modules/value.luauc'))
            assert 'main.luau' not in archive.namelist()
            assert archive.read('wingluau.json') == b'ordinary resource'
        run('--package', project, '-o', root / 'device.wingdrv')
        original_package = package.read_bytes()
        (project / 'modules/value.luauc').write_bytes(b'raw-bytecode')
        run('--package', project, '-o', package, success=False)
        assert package.read_bytes() == original_package
        output.write_bytes(previous[48:])
        result = run('--headless', output, success=False)
        assert b'header' in result.stdout + result.stderr
        help_result = run('--compile', '--help')
        assert b'--package' in help_result.stdout
    print('Production CLI compilation, project execution, packaging and failure publication passed')


if __name__ == '__main__':
    main()
