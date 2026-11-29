#!/usr/bin/env python3
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: BSD-3-Clause
"""Generate module-local declarations and stage/deploy the offline script library.
生成模块级声明，暂存及部署离线脚本库。
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8")


def copy(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    if not destination.exists() or source.read_bytes() != destination.read_bytes():
        shutil.copyfile(source, destination)


def module_types(module, imports='', enums=''):
    exports = module['exports']
    for key, signature in exports.items():
        if '->' in signature and not re.fullmatch(r'[a-z][a-z0-9_]*', key):
            raise ValueError('Public functions must use snake_case: ' + key)
    result = exports.get('$value')
    if not result:
        result = '{\n' + ''.join(f'    {key}: {value},\n' for key, value in exports.items()) + '}'
    return ('--!strict\n-- Generated from luaulib/api.json; do not edit.\n'
            + '-- ' + module['doc'] + '\n' + imports + module['types'] + '\n'
            + enums + 'export type Module = ' + result + '\n')


def declaration(content):
    return content + 'return (nil :: any) :: Module\n'


def qt_enums(header):
    from qtluau_codegen.discovery import discover_sdk
    from qtluau_codegen.extensions import qt_moc

    with tempfile.TemporaryDirectory(prefix='wing-luau-enums-') as directory:
        output = Path(directory) / 'enums.cpp'
        subprocess.run([qt_moc(), *discover_sdk(['QtCore']), '--output-json',
                        '-o', str(output), str(header)], check=True)
        metadata = json.loads(output.with_suffix('.cpp.json').read_text(encoding="utf-8"))
    return {f"{owner['qualifiedClassName']}::{enum['name']}": enum['values']
            for owner in metadata['classes'] for enum in owner.get('enums', [])}


def generate_builtins(root, output, prefix):
    """Generate native module declarations with the binding deployment."""
    api = json.loads((root / 'luaulib/api.json').read_text(encoding="utf-8"))
    modules = {}
    parsed_enums = {}
    for name, module in api.items():
        policy = module.get('builtin')
        if not policy:
            continue
        imports = ''
        for dep in policy.get('type_modules', []):
            if not re.fullmatch(r'[a-z][a-z0-9_]*', dep) or api[dep].get('builtin'):
                raise ValueError(f'Invalid type module for {name}: {dep}')
            dep_file = f'{prefix}_host_type_{dep}.d.luau'
            write(output / dep_file, declaration(module_types(api[dep])))
            imports += f'local {dep} = require("./{dep_file}")\n'
        enums = ''
        for alias, config in policy.get('enums', {}).items():
            header = root / config['header']
            if header not in parsed_enums:
                parsed_enums[header] = qt_enums(header)
            values = parsed_enums[header].get(config['type'])
            if not values:
                raise ValueError(f"Qt enum {config['type']} has no keys in {header}")
            enums += f'export type {alias} = {{\n'
            enums += ''.join(f'    [{json.dumps(key)}]: number,\n' for key in values)
            enums += '}\n'
        filename = f'{prefix}_host_{name}.d.luau'
        write(output / filename, declaration(module_types(module, imports, enums)))
        modules[name] = filename
    return modules


def public_module_names(api):
    """Return public filesystem module names from the standard library API."""
    return sorted({name.removesuffix('/init') for name, module in api.items()
                   if not module.get('builtin')})


def generate(source, output):
    api = json.loads((source / 'api.json').read_text(encoding="utf-8"))
    managed = set()
    for name, module in api.items():
        if module.get('builtin'):
            continue
        path = Path(name)
        if path.is_absolute() or '..' in path.parts or not source.joinpath(name + '.luau').is_file():
            raise ValueError('Invalid module: ' + name)
        content = module_types(module)
        write(output / (name + '.d.luau'), declaration(content))
        managed.add(name + '.d.luau')
        helper = name + '_api.luau'
        write(output / helper, content + 'return table.freeze({})\n')
        managed.add(helper)
    for path in sorted(source.rglob('*')):
        if path.is_file() and (path.suffix == '.luau' or path.name in {'LICENSE', 'manifest.json'}):
            relative = path.relative_to(source)
            copy(path, output / relative)
            managed.add(relative.as_posix())
    return managed


def record_managed(root, managed, inventory):
    legacy = root / '.wing-luaulib.json'
    previous_inventory = inventory if inventory.is_file() else legacy
    previous = (json.loads(previous_inventory.read_text(encoding="utf-8"))
                if previous_inventory.is_file() else {})
    for name, digest in previous.items():
        relative = Path(name)
        if relative.is_absolute() or '..' in relative.parts:
            raise ValueError('Invalid deployment inventory path')
        path = root / relative
        if name not in managed and path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == digest:
            path.unlink()
    write(inventory, json.dumps({name: hashlib.sha256((root / name).read_bytes()).hexdigest()
                                for name in sorted(managed)}, indent=2) + '\n')
    if inventory != legacy:
        legacy.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--deploy', type=Path)
    args = parser.parse_args()
    managed = generate(args.source, args.output)
    record_managed(args.output, managed, args.output / '.wing-luaulib.json')
    if args.deploy:
        for name in sorted(managed):
            copy(args.output / name, args.deploy / name)
        # macOS installs the complete build bundle. Keep its deployment
        # inventory in the build tree, outside both the bundle and the stage.
        destination = args.deploy.resolve()
        identity = hashlib.sha256(destination.as_posix().encode('utf-8')).hexdigest()
        inventory = args.output.with_name(f'{args.output.name}-deploy-{identity}.json')
        record_managed(args.deploy, managed, inventory)


if __name__ == '__main__':
    main()
