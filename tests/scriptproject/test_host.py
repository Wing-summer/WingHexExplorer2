"""End-to-end project, source/binary bundle and loose-source policy tests."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile
import hashlib
import sys
import shutil
from datetime import datetime, timedelta, timezone


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    binary = parser.parse_args().binary.resolve()
    with tempfile.TemporaryDirectory(prefix='wing-project-host-') as temp:
        root = Path(temp)
        project = root / 'project'
        (project / 'lib').mkdir(parents=True)
        (project / 'assets').mkdir()
        env = dict(os.environ, QT_QPA_PLATFORM='offscreen',
                   XDG_CONFIG_HOME=str(root / 'config'), XDG_DATA_HOME=str(root / 'data'))

        def run(*args, success=True):
            result = subprocess.run([str(binary), *map(str, args)], env=env,
                                    capture_output=True, timeout=60)
            assert (result.returncode == 0) == success, (args, result.returncode, result.stdout, result.stderr)
            return result.stdout + result.stderr

        descriptor = project / 'example.wluaproj'
        meta = dict(id='Example', name='Example', version='1.0.0', kind='script',
                    resources=['assets'], scripts=['lib/dynamic.luau'])
        descriptor.write_text(json.dumps(meta))
        (project / '.luaurc').write_text(json.dumps(dict(aliases=dict(code='./lib'))))
        (project / 'lib/value.luau').write_text('return { answer = 42 }')
        (project / 'lib/dynamic.luau').write_text('return { answer = 123 }')
        (project / 'assets/data.bin').write_bytes(b'A\0B')
        (project / 'assets/README.md').write_text('# Example')
        (project / 'unused.luau').write_text('not valid Luau')
        (project / 'main.luau').write_text('''local bundle = require("@s/bundle")
assert(bundle.info().id == "Example")
assert(require("@code/value").answer == 42)
assert(require("./lib/value.luau").answer == 42)
local path = "./lib/dynamic"
assert(require(path).answer == 123)
assert(buffer.tostring(bundle.read("assets/data.bin")) == "A" .. string.char(0) .. "B")
assert(#bundle.list("assets") == 2)
assert(not pcall(bundle.read, "main.luau"))
assert(not pcall(bundle.read, "../escape"))
print("project-bundle-ok")
''')
        assert b'project-bundle-ok' in run('--headless', descriptor)
        for bytecode in (False, True):
            target = root / ('compiled.wscr' if bytecode else 'source.wscr')
            args = ['--package', descriptor, '-o', target]
            if bytecode:
                args += ['--bytecode']
            run(*args)
            with zipfile.ZipFile(target) as archive:
                metadata = json.loads(archive.read('bundle.json'))
                assert 'formatVersion' not in metadata
                assert metadata['mode'] == ('bytecode' if bytecode else 'source')
                assert metadata['readme'] == 'assets/README.md'
                assert archive.read('assets/data.bin') == b'A\0B'
                assert 'unused.luau' not in archive.namelist()
                assert 'example.wluaproj' not in archive.namelist()
            assert b'project-bundle-ok' in run('--headless', target)
        run('--headless', project / 'main.luau', success=False)  # no project aliases/context
        (project / 'loose.luau').write_text('assert(require("@s/bundle").info() == nil)\nassert(require("./lib/value").answer == 42)\nprint("loose-ok")')
        assert b'loose-ok' in run('--headless', project / 'loose.luau')
        standalone = project / 'standalone.luau'
        standalone.write_text('print("standalone-package-ok")')
        standalone_package = standalone.with_suffix('.wscr')
        run('--package', standalone, '-o', standalone_package)
        assert b'standalone-package-ok' in run('--headless', standalone_package)
        alias_output = project / 'alias.luauc'
        alias_output.symlink_to(project / 'loose.luau')
        loose_before = (project / 'loose.luau').read_bytes()
        run('--compile', project / 'loose.luau', '-o', alias_output, success=False)
        assert (project / 'loose.luau').read_bytes() == loose_before
        alias_output.unlink()
        compiled_project = root / 'compiled-project'
        run('--compile', descriptor, '-o', compiled_project)
        run('--compile', descriptor, '-o', compiled_project)
        previous_entry = (compiled_project / 'main.luauc').read_bytes()
        main_before = (project / 'main.luau').read_bytes()
        (project / 'main.luau').write_text('invalid syntax !!!')
        run('--compile', descriptor, '-o', compiled_project, success=False)
        assert (compiled_project / 'main.luauc').read_bytes() == previous_entry
        (project / 'main.luau').write_bytes(main_before)
        raw = root / 'loose.luauc'
        run('--compile', project / 'loose.luau', '-o', raw)
        run('--headless', raw, success=False)
        (project / 'import-binary.luau').write_text('return require("../loose.luauc")')
        run('--headless', project / 'import-binary.luau', success=False)
        meta['entry'] = 'assets/conflict.luau'
        descriptor.write_text(json.dumps(meta))
        (project / 'assets/conflict.luau').write_text('return {}')
        target = root / 'source.wscr'
        previous = target.read_bytes()
        run('--package', descriptor, '-o', target, success=False)
        assert target.read_bytes() == previous
        # A separate executable directory gives certificate tests an isolated store.
        hostdir = root / 'signed-host'
        hostdir.mkdir()
        isolated = hostdir / binary.name
        try:
            os.link(binary, isolated)
        except OSError:
            shutil.copy2(binary, isolated)
        (hostdir / 'luaulib').symlink_to(binary.parent / 'luaulib', target_is_directory=True)
        certdir = hostdir / 'certs'
        certdir.mkdir()
        tool = Path(__file__).resolve().parents[2] / 'tools/wingcert.py'
        key = root / 'signer.pem'
        cert = certdir / 'signer.crt'
        subprocess.run([sys.executable, str(tool), 'gen-keypair', '--private-key', str(key),
                        '--certificate', str(cert)], check=True, capture_output=True)
        from cryptography import x509
        from cryptography.hazmat.primitives import serialization
        fingerprint = hashlib.sha256(x509.load_pem_x509_certificate(cert.read_bytes()).public_bytes(serialization.Encoding.DER)).hexdigest()
        cert.chmod(0o444)
        (project / 'assets/conflict.luau').unlink()
        meta['entry'] = 'main.luau'
        meta['certificate'] = fingerprint
        descriptor.write_text(json.dumps(meta))
        signed = root / 'signed.wscr'
        saved_binary = binary
        binary = isolated
        run('--package', descriptor, '--sign-key', key, '-o', signed)
        data = signed.read_bytes()
        assert data[-72:-64] == b'WINGSIG1'
        subprocess.run([sys.executable, str(tool), 'verify', '--input', str(signed),
                        '--certificate', str(cert)], check=True, capture_output=True)
        assert b'project-bundle-ok' in run('--headless', signed)
        cert.chmod(0o644)
        run('--headless', signed, success=False)
        cert.chmod(0o444)
        damaged = bytearray(data)
        damaged[40] ^= 1
        signed.write_bytes(damaged)
        run('--headless', signed, success=False)
        signed.write_bytes(data)
        (project / 'assets/example.PEM').write_bytes(b'PEM fixture')
        assert b'assets/example.PEM' in run('--package', descriptor, '--sign-key', key, '-o', signed)
        with zipfile.ZipFile(signed) as archive:
            assert archive.read('assets/example.PEM') == b'PEM fixture'
        (project / 'assets/example.PEM').unlink()
        signed.write_bytes(data)
        other_key = root / 'other.pem'
        other_cert = root / 'other.crt'
        subprocess.run([sys.executable, str(tool), 'gen-keypair', '--private-key', str(other_key),
                        '--certificate', str(other_cert)], check=True, capture_output=True)
        run('--package', descriptor, '--sign-key', other_key, '-o', signed, success=False)
        assert signed.read_bytes() == data
        certificate_bytes = cert.read_bytes()
        cert.unlink()
        run('--headless', signed, success=False)
        cert.write_bytes(certificate_bytes)
        cert.chmod(0o444)
        bad_signature = bytearray(data)
        bad_signature[-1] ^= 1
        signed.write_bytes(bad_signature)
        run('--headless', signed, success=False)
        signed.write_bytes(data)
        private = serialization.load_pem_private_key(key.read_bytes(), password=None)
        original = x509.load_pem_x509_certificate(certificate_bytes)
        expired = (x509.CertificateBuilder().subject_name(original.subject).issuer_name(original.issuer)
                   .public_key(private.public_key()).serial_number(x509.random_serial_number())
                   .not_valid_before(datetime.now(timezone.utc) - timedelta(days=2))
                   .not_valid_after(datetime.now(timezone.utc) - timedelta(days=1))
                   .sign(private, algorithm=None))
        expired_path = certdir / 'expired.crt'
        expired_path.write_bytes(expired.public_bytes(serialization.Encoding.PEM))
        expired_path.chmod(0o444)
        meta['certificate'] = hashlib.sha256(expired.public_bytes(serialization.Encoding.DER)).hexdigest()
        descriptor.write_text(json.dumps(meta))
        run('--package', descriptor, '--sign-key', key, '-o', signed, success=False)
        assert signed.read_bytes() == data
        expired_bundle = root / 'expired.wscr'
        run('--package', descriptor, '-o', expired_bundle)
        subprocess.run([sys.executable, str(tool), 'sign', '--input', str(expired_bundle),
                        '--private-key', str(key), '--single', '--overwrite'],
                       check=True, capture_output=True)
        run('--headless', expired_bundle, success=False)
        binary = saved_binary
    print('Project, bundle, resources and standalone policies passed')


if __name__ == '__main__':
    main()
