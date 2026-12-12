# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: BSD-3-Clause
"""Generation and deployment ownership regressions, without building the host."""
import importlib.util
import json
import re
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('luaulib_codegen', ROOT / 'tools/luaulib_codegen.py')
codegen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(codegen)


class CodegenTests(unittest.TestCase):
    def test_declarations_are_deterministic_and_module_local(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            managed = codegen.generate(ROOT / 'luaulib', output)
            first = {name: (output / name).read_bytes() for name in managed}
            second = codegen.generate(ROOT / 'luaulib', output)
            self.assertEqual(managed, second)
            self.assertEqual(first, {name: (output / name).read_bytes() for name in second})
            api = json.loads((ROOT / 'luaulib/api.json').read_text())
            self.assertEqual(
                codegen.public_module_names(api),
                sorted(name.removesuffix('/init') for name, entry in api.items()
                       if not entry.get('builtin')))
            for module, entry in api.items():
                if entry.get('builtin'):
                    self.assertNotIn(module + '.d.luau', managed)
                    self.assertNotIn(module + '_api.luau', managed)
                    continue
                source = (output / (module + '.d.luau')).read_text()
                self.assertIn('return (nil :: any) :: Module', source)
                self.assertNotIn('declare ', source)
                helper = (output / (module + '_api.luau')).read_text()
                self.assertIn('export type Module =', helper)
                self.assertTrue(helper.endswith('return table.freeze({})\n'))
                runtime = (output / (module + '.luau')).read_text()
                self.assertIn(' :: api.Module', runtime)
                for exported in re.findall(r'^export type (\w+)', entry['types'], re.M):
                    self.assertRegex(runtime, rf'(?m)^export type {exported}(?:<[^>]+>)? = api\.{exported}\b')
            self.assertIn('MIT', (output / 'mcp/LICENSE').read_text())
            self.assertNotIn('ash/init.d.luau', managed)

    def test_named_luau_functions_use_snake_case(self):
        import re
        for source in (ROOT / 'luaulib').rglob('*.luau'):
            for match in re.finditer(r'\bfunction\s+([\w.:]+)\s*\(', source.read_text()):
                name = re.split('[.:]', match[1])[-1]
                self.assertRegex(name, r'^_*[a-z][a-z0-9_]*$', str(source))

    def test_deployment_removes_only_unchanged_owned_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            deploy = root / 'bundle' / 'Contents' / 'MacOS' / 'luaulib'
            deploy.mkdir(parents=True)
            for name in ('old.luau', 'modified.luau', 'new.luau', 'user.luau'):
                (deploy / name).write_text('return true\n')
            legacy_inventory = deploy / '.wing-luaulib.json'
            codegen.record_managed(deploy, {'old.luau', 'modified.luau'}, legacy_inventory)
            (deploy / 'modified.luau').write_text('return "user edited"\n')
            inventory = root / 'deployment.json'
            codegen.record_managed(deploy, {'new.luau'}, inventory)
            self.assertFalse(legacy_inventory.exists())
            self.assertTrue(inventory.is_file())
            self.assertFalse((deploy / 'old.luau').exists())
            self.assertTrue((deploy / 'modified.luau').exists())
            self.assertTrue((deploy / 'user.luau').exists())
            self.assertTrue((deploy / 'new.luau').exists())


if __name__ == '__main__':
    unittest.main()
