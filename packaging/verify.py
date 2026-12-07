# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
"""Exercise release artifacts from an isolated extraction or installation."""

from __future__ import annotations

from configparser import ConfigParser
import hashlib
import os
from pathlib import Path
import plistlib
import subprocess
import tarfile
import time
from tempfile import TemporaryDirectory
from zipfile import ZipFile

APP = "WingHexExplorer2"
APP_ID = "com.wingsummer.winghexexplorer2"


def execute(arguments: list[str | Path], **kwargs) -> None:
    """Run a native extraction or verification command."""
    subprocess.run([str(item) for item in arguments], check=True, **kwargs)


def launch(entry: Path, directory: Path, arguments: list[str], platform: str,
           environment: dict[str, str], startup_only: bool = False) -> None:
    """Run a headless script or require that a graphical mode starts."""
    log = directory / "launch.log"
    with log.open("wb") as stream:
        process = subprocess.Popen([str(entry), *arguments], cwd=directory,
                                   env=environment, stdout=stream, stderr=stream)
        try:
            code = process.wait(timeout=4 if startup_only else 30)
        except subprocess.TimeoutExpired:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            if startup_only:
                return
            raise
    output = log.read_text(encoding="utf-8", errors="replace")
    if code != 0 or startup_only:
        raise RuntimeError(f"{entry.name} {arguments} exited with {code}:\n{output}")
    if platform != "Windows" and "WINGHEX_PACKAGE_RUNTIME_OK" not in output:
        raise RuntimeError(f"No runtime probe result from {entry.name}:\n{output}")


def verify_wayland(entry: Path, scratch: Path, environment: dict[str, str]) -> None:
    """Start the AppImage on a private headless Weston compositor."""
    runtime = scratch / "wayland"
    runtime.mkdir(mode=0o700)
    logfile = scratch / "weston.log"
    wayland_env = {**environment, "XDG_RUNTIME_DIR": str(runtime),
                   "WAYLAND_DISPLAY": "winghex-package", "QT_QPA_PLATFORM": "wayland"}
    compositor = subprocess.Popen(
        ["weston", "--backend=headless-backend.so", "--socket=winghex-package",
         "--idle-time=0", f"--log={logfile}"], env=wayland_env)
    try:
        deadline = time.monotonic() + 10
        while not (runtime / "winghex-package").exists():
            if compositor.poll() is not None or time.monotonic() >= deadline:
                output = logfile.read_text(errors="replace") if logfile.exists() else ""
                raise RuntimeError(f"Weston failed to start:\n{output}")
            time.sleep(0.1)
        launch(entry, scratch, ["--diff"], "Linux", wayland_env, startup_only=True)
    finally:
        if compositor.poll() is None:
            compositor.terminate()
            compositor.wait(timeout=5)


def verify_entry(entry: Path, documentation: Path, scratch: Path,
                 platform: str, *, gui: bool = False, wayland: bool = False,
                 executable_assets: bool = True) -> None:
    """Verify mandatory texts, language packages and external Luau resources."""
    if not entry.is_file():
        raise ValueError(f"Missing packaged executable: {entry}")
    for name in ("README.md", "README_en.md", "LICENSE", "screenshot.png",
                 "authorband.svg", "licenseband.svg", "author.jpg", "images/application.svg"):
        if not (documentation / name).is_file():
            raise ValueError(f"Missing packaged document: {name}")
    app = entry.parent
    for name in ("lang/zh_CN/winghex_tr.pak", "lang/zh_TW/winghex_tr.pak",
                 "luaulib/hexdoc.luau", "luaulib/hexdoc_api.luau",
                 "luaudef/WingLuauBind_public.d.luau"):
        if not (app / name).is_file():
            raise ValueError(f"Missing packaged runtime data: {name}")
    if any(app.rglob(".luau-modules.json")) or any(app.rglob(".wing-luaulib.json")):
        raise ValueError("A Luau build manifest is present in a release payload")
    if any((app / "luaudef").rglob("*.json")):
        raise ValueError("A JSON file is present in the packaged Luau definitions")
    scripts = app / "scripts"
    if not scripts.is_dir() or any(scripts.iterdir()):
        raise ValueError("Expected an empty scripts directory in the release payload")
    if not executable_assets:
        return
    scratch.mkdir(parents=True, exist_ok=True)
    probe = scratch / "runtime.luau"
    probe.write_text(
        'assert(require("@s/bytes").to_hex("abc") == "616263")\n'
        'assert(require("@s/hexdoc").new)\n'
        'print("WINGHEX_PACKAGE_RUNTIME_OK")\n', encoding="utf-8")
    environment = dict(os.environ)
    for name in ("LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH"):
        environment.pop(name, None)
    if platform == "Windows":
        qt_root = environment.pop("QT_ROOT_DIR", "")
        if qt_root:
            environment["PATH"] = os.pathsep.join(
                value for value in environment["PATH"].split(os.pathsep)
                if not Path(value).is_relative_to(Path(qt_root)))
        for name in ("APPDATA", "LOCALAPPDATA"):
            environment[name] = str(scratch / name.lower())
    else:
        for name in ("XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "TMPDIR"):
            path = scratch / name.lower()
            path.mkdir(exist_ok=True)
            environment[name] = str(path)
    environment["QT_QPA_PLATFORM"] = "offscreen"
    environment["QT_FORCE_STDERR_LOGGING"] = "1"
    launch(entry, scratch, ["--headless", str(probe)], platform, environment)
    if gui:
        for arguments in ([], ["--diff"], ["--script"]):
            launch(entry, scratch, arguments, platform, environment, startup_only=True)
    if wayland:
        verify_wayland(entry, scratch, environment)


def verify_windows_shortcuts(directory: Path) -> None:
    """Launch the portable Shell Links after extraction to a new directory."""
    script = r"""
$ErrorActionPreference = 'Stop'
$root = $env:WINGHEX_SHORTCUT_TEST
$target = Join-Path $root 'WingHexExplorer2.exe'
$modes = [ordered]@{WingHexExplorer2 = ''; WingHexDiff = '--diff'; WingHexScript = '--script'}
foreach ($mode in $modes.GetEnumerator()) {
    $shortcut = Join-Path $root ($mode.Key + '.lnk')
    if (-not (Test-Path -LiteralPath $shortcut)) {
        throw "Missing portable shortcut $shortcut"
    }
    Start-Process -FilePath $shortcut -WorkingDirectory $root
    $instances = @()
    try {
        $deadline = (Get-Date).AddSeconds(10)
        do {
            $instances = @(Get-CimInstance Win32_Process -Filter "Name = 'WingHexExplorer2.exe'" |
                Where-Object { $_.ExecutablePath -eq $target })
            if ($instances.Count -eq 0) { Start-Sleep -Milliseconds 250 }
        } while ($instances.Count -eq 0 -and (Get-Date) -lt $deadline)
        if ($instances.Count -ne 1) {
            throw "Shortcut did not open the expected application: $shortcut"
        }
        $arguments = $instances[0].CommandLine -replace '^("[^"]+"|\S+)\s*', ''
        if ($arguments.Trim() -ne $mode.Value) {
            throw "Wrong startup arguments for $shortcut"
        }
    } finally {
        foreach ($instance in $instances) {
            $process = Get-Process -Id $instance.ProcessId -ErrorAction SilentlyContinue
            if ($process) {
                $process.Kill()
                $process.WaitForExit()
            }
        }
    }
}
"""
    environment = {**os.environ, "WINGHEX_SHORTCUT_TEST": str(directory),
                   "QT_QPA_PLATFORM": "offscreen"}
    execute(["powershell", "-NoProfile", "-NonInteractive", "-Command", script],
            env=environment, timeout=45)


def verify_cross_macos_bundle(bundle: Path, name: str, architecture: str) -> None:
    """Check a Linux-built bundle's metadata, architectures and signed Mach-O slices."""
    contents = bundle / "Contents"
    info = contents / "Info.plist"
    resources = contents / "_CodeSignature/CodeResources"
    metadata = plistlib.loads(info.read_bytes())
    entry = contents / "MacOS" / name
    required = {"arm64", "x86_64"} if architecture == "universal2" else {architecture}
    arches = subprocess.check_output(["llvm-lipo", "-archs", entry], text=True).split()
    if set(arches) != required or not os.access(entry, os.X_OK):
        raise ValueError(f"Wrong architectures or permissions in {bundle.name}")
    if metadata.get("CFBundleExecutable") != name or not resources.is_file():
        raise ValueError(f"Missing bundle metadata or signature in {bundle.name}")
    signed = [entry]
    if name == APP:
        for required_path in ("Frameworks/libWingPlugin.dylib", "PlugIns/platforms/libqcocoa.dylib",
                              "PlugIns/platforms/libqoffscreen.dylib", "Resources/translations/qt_zh_CN.qm",
                              "Resources/translations/qt_zh_TW.qm"):
            if not (contents / required_path).is_file():
                raise ValueError(f"Missing {required_path} in {bundle.name}")
        seals = plistlib.loads(resources.read_bytes())["files2"]
        for directory in ("lang", "luaulib", "luaudef", "scripts", "plugin", "devdrv", "certs"):
            key = f"MacOS/{directory}"
            link = contents / key
            target = f"../Resources/{directory}"
            if not link.is_symlink():
                raise ValueError(f"Expected a resource symlink at {key} in {bundle.name}")
            if os.readlink(link) != target or not link.is_dir():
                raise ValueError(f"Invalid resource symlink target at {key} in {bundle.name}")
            if seals.get(key, {}).get("symlink") != target:
                raise ValueError(f"Invalid resource symlink seal for {key} in {bundle.name}")
            for file in (contents / "Resources" / directory).rglob("*"):
                if file.is_file() and not file.is_symlink():
                    with file.open("rb") as stream:
                        digest = hashlib.file_digest(stream, "sha256").digest()
                    key = file.relative_to(contents).as_posix()
                    if seals.get(key, {}).get("hash2") != digest:
                        raise ValueError(f"Missing or invalid resource seal for {key} in {bundle.name}")
        signed.extend(contents.glob("Frameworks/*.dylib"))
        signed.extend(contents.glob("Frameworks/*.framework/Versions/A/Qt*"))
        signed.extend(contents.glob("PlugIns/**/*.dylib"))
    else:
        mode = "--diff" if name == "WingHexDiff" else "--script"
        icon = contents / f"Resources/{name}.icns"
        if (metadata.get("WingHexMode") != mode or not metadata.get("CFBundleDocumentTypes")
                or metadata.get("LSUIElement")):
            raise ValueError(f"Missing Finder mode or document types in {bundle.name}")
        if icon.read_bytes()[:4] != b"icns":
            raise ValueError(f"Invalid shortcut icon in {bundle.name}")
    for binary in signed:
        if not binary.is_file():
            continue
        binary_arches = subprocess.check_output(["llvm-lipo", "-archs", binary], text=True).split()
        if not required.issubset(binary_arches):
            raise ValueError(f"Missing target architectures in {binary}")
        report = subprocess.check_output(["rcodesign", "--config-file", "/dev/null",
                                          "print-signature-info", binary], text=True)
        if report.count("slot: CodeDirectory (0)") != len(binary_arches):
            raise ValueError(f"Missing code signature data in {binary}")
        if binary == entry:
            for label, path in (("Info (1)", info), ("Resources (3)", resources)):
                seal = hashlib.sha256(path.read_bytes()).hexdigest()
                if report.count(f"{label}: {seal}") != len(binary_arches):
                    raise ValueError(f"Invalid {label} signature seal in {bundle.name}")


def verify_flatpak_export(path: Path, workspace: Path) -> None:
    """Read back the exported desktop entry and runtime files from the bundle."""
    repo = workspace / "ostree"
    ostree = ["ostree", f"--repo={repo}"]
    execute([*ostree, "init", "--mode=archive"])
    execute(["flatpak", "build-import-bundle", repo, path])
    refs = subprocess.check_output([*ostree, "refs"], text=True).splitlines()
    [ref] = [ref for ref in refs if ref.startswith(f"app/{APP_ID}/")]
    desktop = f"share/applications/{APP_ID}.desktop"
    for directory in ("files", "export"):
        parser = ConfigParser(interpolation=None)
        parser.read_string(subprocess.check_output(
            [*ostree, "cat", ref, f"/{directory}/{desktop}"], text=True))
        entry = parser["Desktop Entry"]
        if (entry["Icon"] != APP_ID or entry["Exec"] != f"{APP} %F"
                or entry.getboolean("Hidden", fallback=False)
                or entry.getboolean("NoDisplay", fallback=False)):
            raise ValueError(f"Invalid Flatpak main desktop entry in /{directory}")
    execute([*ostree, "ls", ref, f"/export/share/icons/hicolor/scalable/apps/{APP_ID}.svg"])
    execute([*ostree, "ls", ref, "/files/plugins/platformthemes/libqxdgdesktopportal.so"])
    libraries = subprocess.check_output([*ostree, "ls", ref, "/files/lib"], text=True)
    if ("/files/lib/libssl.so.3" in libraries) != ("/files/lib/libcrypto.so.3" in libraries):
        raise ValueError("Flatpak contains only one member of the OpenSSL pair")


def verify_dmg_layout(root: Path) -> None:
    """Check the Finder installation items, background reference, and icon positions."""
    from ds_store import DSStore
    from mac_alias import Alias
    from PIL import Image

    applications = root / "Applications"
    if not applications.is_symlink() or applications.readlink() != Path("/Applications"):
        raise ValueError("DMG is missing its Applications link")
    visible_items = {entry.name for entry in root.iterdir() if not entry.name.startswith(".")}
    if visible_items != {APP, "Applications"}:
        raise ValueError(f"Unexpected Finder installation items: {sorted(visible_items)}")
    store = root / ".DS_Store"
    if not store.is_file():
        raise ValueError("DMG is missing its Finder layout")
    with DSStore.open(str(store)) as layout:
        view = layout["."]["icvp"]
        if view.get("backgroundType") != 2 or not view.get("backgroundImageAlias"):
            raise ValueError("DMG is missing its Finder background reference")
        background = Alias.from_bytes(view["backgroundImageAlias"])
        if (background.volume.name != APP
                or background.target.posix_path != "/.background/background.tiff"):
            raise ValueError("DMG Finder background does not point into its volume")
        with Image.open(root / ".background/background.tiff") as image:
            if image.format != "TIFF" or image.n_frames != 2:
                raise ValueError("DMG Finder background must be a two-frame TIFF")
            for frame, scale in enumerate((1, 2)):
                image.seek(frame)
                if image.size != (560 * scale, 300 * scale) or image.info.get("dpi") != (72 * scale, 72 * scale):
                    raise ValueError(f"Invalid DMG Finder background at {scale}×")
        app_x, app_y = layout[APP]["Iloc"]
        applications_x, applications_y = layout["Applications"]["Iloc"]
        if app_x >= applications_x or app_y != applications_y:
            raise ValueError("DMG Finder layout must place the application folder to the left")


def verify_artifact(path: Path, fmt: str, platform: str, *, execute_payload: bool = True,
                    mac_arch: str | None = None) -> None:
    """Inspect a packaged artifact and optionally exercise native entry points."""
    if not path.is_file() or not path.stat().st_size:
        raise ValueError(f"Missing or empty package: {path}")
    if fmt == "aur":
        with tarfile.open(path, "r:gz") as archive:
            members = [member for member in archive if member.name != "."]
            if (len(members) != 2 or any(not member.isfile() for member in members)
                    or {member.name.removeprefix("./") for member in members} != {"PKGBUILD", ".SRCINFO"}):
                raise ValueError(f"Invalid AUR recipe archive: {path}")
        return
    if fmt == "zsync" or (not execute_payload and fmt == "inno"):
        return
    with TemporaryDirectory(prefix="winghex-verify-") as temporary:
        workspace = Path(temporary)
        output = workspace / "extract"
        output.mkdir()
        if fmt == "zip" and platform == "Windows":
            with ZipFile(path) as archive:
                archive.extractall(output)
            if execute_payload:
                verify_windows_shortcuts(output)
            verify_entry(output / f"{APP}.exe", output, workspace / "probe", platform,
                         gui=True, executable_assets=execute_payload)
        elif fmt == "inno":
            execute([path, "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART",
                     "/NOICONS", f"/DIR={output}"])
            try:
                verify_entry(output / f"{APP}.exe", output, workspace / "probe",
                             platform, gui=True)
            finally:
                uninstallers = list(output.glob("unins*.exe"))
                if len(uninstallers) != 1:
                    raise ValueError("Expected one uninstaller in the fresh installation")
                execute([uninstallers[0], "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"])
        elif fmt in {"app.zip", "zip", "dmg", "tar.gz", "makeself"}:
            if fmt == "dmg" and mac_arch:
                from wingsetup.backends.macos_cross import extract_dmg

                extract_dmg(path, output, workspace / "image.hfs",
                            lambda args: subprocess.check_output(args, text=True))
            elif fmt == "dmg":
                execute(["hdiutil", "attach", "-readonly", "-nobrowse", "-mountpoint", output, path])
            try:
                if fmt in {"app.zip", "zip"}:
                    if mac_arch:
                        execute(["bsdtar", "-xf", path, "-C", output])
                    else:
                        execute(["ditto", "-x", "-k", path, output])
                elif fmt == "tar.gz":
                    with tarfile.open(path) as archive:
                        archive.extractall(output, filter="data")
                elif fmt == "makeself":
                    execute([path, "--noexec", "--target", output])
                group = output / APP
                if platform == "Darwin":
                    if fmt == "dmg":
                        verify_dmg_layout(output)
                    for name in (APP, "WingHexDiff", "WingHexScript"):
                        bundle = group / f"{name}.app"
                        if mac_arch:
                            verify_cross_macos_bundle(bundle, name, mac_arch)
                            continue
                        plistlib.loads((bundle / "Contents/Info.plist").read_bytes())
                        execute(["codesign", "--verify", "--deep", "--strict", bundle])
                        if name != APP:
                            script = bundle / "Contents/Resources/Scripts/main.scpt"
                            source = subprocess.check_output(["osadecompile", script], text=True)
                            argument = "--diff" if name == "WingHexDiff" else "--script"
                            if f"--args {argument}" not in source:
                                raise ValueError(f"Missing shortcut argument in {bundle.name}")
                    entry = group / f"{APP}.app/Contents/MacOS/{APP}"
                else:
                    entry = group / f"bin/{APP}"
                verify_entry(entry, group, workspace / "probe", platform,
                             gui=fmt in {"dmg", "tar.gz"}, executable_assets=execute_payload)
            finally:
                if fmt == "dmg" and not mac_arch:
                    execute(["hdiutil", "detach", output])
        elif fmt == "appimage":
            execute([path, "--appimage-extract"], cwd=output, stdout=subprocess.DEVNULL)
            root = output / "squashfs-root"
            with (root / ".DirIcon").open("rb") as thumbnail:
                if thumbnail.read(8) != b"\x89PNG\r\n\x1a\n":
                    raise ValueError("AppImage thumbnail .DirIcon must be a PNG")
            if not (root / f"usr/share/metainfo/{APP_ID}.appdata.xml").is_file():
                raise ValueError("AppImage is missing AppStream metadata")
            verify_entry(root / f"usr/bin/{APP}", root / "usr/share/doc/winghexexplorer2",
                         workspace / "probe", platform, gui=True, wayland=True,
                         executable_assets=execute_payload)
        elif fmt in {"deb", "rpm", "pkg.tar.zst"}:
            if fmt == "deb":
                execute(["dpkg-deb", "--extract", path, output])
            elif fmt == "rpm":
                with subprocess.Popen(["rpm2cpio", path], stdout=subprocess.PIPE) as archive:
                    execute(["cpio", "--extract", "--make-directories", "--quiet"],
                            cwd=output, stdin=archive.stdout)
                    if archive.wait() != 0:
                        raise RuntimeError("Could not unpack RPM")
            else:
                execute(["tar", "-xf", path, "-C", output])
            private = APP if fmt == "deb" else "winghexexplorer2"
            verify_entry(output / f"usr/lib/{private}/bin/{APP}",
                         output / "usr/share/doc/winghexexplorer2", workspace / "probe", platform,
                         executable_assets=execute_payload)
        elif fmt == "flatpak":
            verify_flatpak_export(path, workspace)
            if not execute_payload:
                return
            execute(["flatpak", "install", "--user", "--noninteractive", "--bundle", path])
            try:
                location = subprocess.check_output(
                    ["flatpak", "info", "--user", "--show-location", APP_ID], text=True).strip()
                root = Path(location) / "files"
                verify_entry(root / f"bin/{APP}", root / "share/doc/winghexexplorer2",
                             workspace / "probe", platform, executable_assets=False)
                execute(["flatpak", "run", "--command=WingHexExplorer2", APP_ID, "--version"])
            finally:
                execute(["flatpak", "uninstall", "--user", "--noninteractive", APP_ID])
        else:
            raise ValueError(f"No verification rule for {fmt}")
