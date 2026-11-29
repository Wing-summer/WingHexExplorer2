# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Production headless entrypoints and parallel repository configuration."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'headless'))
from test_service import connect, service


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    binary = parser.parse_args().binary.resolve()
    with tempfile.TemporaryDirectory(prefix='wing-repository-host-') as temporary:
        root = Path(temporary)
        config = root / 'config/WingCloudStudio/WingHexExplorer2.conf'
        config.parent.mkdir(parents=True)
        config.write_text('[General]\nscript.enable=true\nplugin.enableplugin=false\n')
        # Debug hosts enable QStandardPaths test mode, which uses HOME rather
        # than XDG_DATA_HOME. Isolate both layouts before starting the host.
        test_config = root / 'home/.qttest/config/WingCloudStudio/WingHexExplorer2.conf'
        test_config.parent.mkdir(parents=True)
        test_config.write_text(config.read_text())
        runtime = root / 'runtime'
        runtime.mkdir(mode=0o700)
        env = dict(os.environ, QT_QPA_PLATFORM='offscreen',
                   XDG_CONFIG_HOME=str(root / 'config'),
                   XDG_DATA_HOME=str(root / 'data'),
                   XDG_CACHE_HOME=str(root / 'cache'),
                   XDG_RUNTIME_DIR=str(runtime), HOME=str(root / 'home'))

        def run(*args):
            result = subprocess.run([str(binary), *map(str, args)], env=env,
                                    capture_output=True, timeout=30)
            assert result.returncode == 0, (args, result.stdout, result.stderr)
            return result

        data_roots = [root / 'data/WingCloudStudio/WingHexExplorer2',
                      root / 'home/.qttest/share/WingCloudStudio/WingHexExplorer2']
        for index, data_root in enumerate(data_roots):
            modules = data_root / 'luaulib'
            modules.mkdir(parents=True)
            (modules / 'repository-test-root.luau').write_text(f'return {index}')
        probe = root / 'probe.luau'
        probe.write_text("println('repository-root-' .. require('@u/repository-test-root'))")
        probe_output = run('--headless', probe).stdout
        selected = 1 if b'repository-root-1' in probe_output else 0
        assert f'repository-root-{selected}'.encode() in probe_output, probe_output
        store = data_roots[selected] / 'scripts'
        store.mkdir(parents=True)
        (store / '.luaurc').write_text(json.dumps({'aliases': {'outside': './outside'}}))
        (store / 'outside.luau').write_text('return 999')
        entries = []
        for index in (1, 2):
            repository = store / f'repo{index}'
            repository.mkdir()
            # Direct execution does not require registration as a menu entry.
            (repository / '.wingscripts.json').write_text('{"version":1,"entries":[]}')
            (repository / '.luaurc').write_text(json.dumps({'aliases': {'value': './value'}}))
            (repository / 'value.luau').write_text(f'return {index}')
            main_file = repository / 'main.luau'
            main_file.write_text(
                f"assert(require('@value') == {index})\n"
                "assert(not pcall(require, '@outside'))\n"
                f"println('repository-{index}-ok')\n")
            descriptor = repository / 'project.wluaproj'
            descriptor.write_text(json.dumps({'id': f'Repository{index}', 'name': f'Repository{index}', 'kind': 'script'}))
            assert f'repository-{index}-ok'.encode() in run('--headless', descriptor).stdout
            # Require again after both tasks are resident to exercise callbacks
            # with interleaved repository navigation on the shared runtime.
            main_file.write_text(
                "local core = require('@b/core')\nlocal timer = core.timer.new()\n"
                "timer:set_single_shot(true)\ntimer:connect('timeout', function()\n"
                f"assert(require('@value') == {index})\n"
                "assert(not pcall(require, '@outside'))\n"
                f"println('parallel-{index}-ok')\nend)\ntimer:start(100)\n")
            if index == 1:
                entries.append(descriptor)
            else:
                bundle = root / 'parallel.wscr'
                run('--package', descriptor, '--bytecode', '--output', bundle)
                entries.append(bundle)
        with service(binary, env) as (_, port, output, _):
            rpc = connect(port)
            for index, entry in enumerate(entries):
                rpc.call('task.execute', {'taskId': str(index), 'path': str(entry)})
            for index in range(len(entries)):
                rpc.state(str(index), 'resident')
            deadline = time.monotonic() + 5
            while not all(f'parallel-{index}-ok'.encode() in b''.join(output) for index in (1, 2)):
                assert time.monotonic() < deadline, (output, rpc.call('task.list'))
                time.sleep(.01)
            rpc.call('service.shutdown')
            rpc.socket.close()
        print('Repository host entrypoints and parallel callbacks passed')


if __name__ == '__main__':
    main()
