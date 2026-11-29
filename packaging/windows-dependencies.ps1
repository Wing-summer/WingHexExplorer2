# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only

param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('x64', 'arm64')]
    [string] $Architecture
)

$ErrorActionPreference = 'Stop'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$component = if ($Architecture -eq 'arm64') {
    'Microsoft.VisualStudio.Component.VC.Tools.ARM64'
} else {
    'Microsoft.VisualStudio.Component.VC.Tools.x86.x64'
}
$visualStudio = & $vswhere -latest -products '*' -requires $component -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $visualStudio) {
    throw "Visual Studio with MSVC for $Architecture was not found"
}
$vcvars = Join-Path $visualStudio 'VC/Auxiliary/Build/vcvarsall.bat'
$msvcEnvironment = & $env:ComSpec /d /c "call `"$vcvars`" $Architecture && set"
if ($LASTEXITCODE -ne 0) {
    throw "Could not load the MSVC environment for $Architecture"
}
foreach ($line in $msvcEnvironment) {
    if ($line -cmatch '^([a-zA-Z_][a-zA-Z0-9_()]*)=(.*)$') {
        $name = $Matches[1]
        $value = $Matches[2]
        if ([Environment]::GetEnvironmentVariable($name) -cne $value) {
            [Environment]::SetEnvironmentVariable($name, $value)
            "$name=$value" | Out-File -FilePath $env:GITHUB_ENV -Append
        }
    }
}

$env:VCPKG_ROOT = $env:VCPKG_INSTALLATION_ROOT
"VCPKG_ROOT=$env:VCPKG_ROOT" | Out-File -FilePath $env:GITHUB_ENV -Append
$opensslTriplet = "$Architecture-windows"
$libffiTriplet = "$Architecture-windows-static-md"
$vcpkg = Join-Path $env:VCPKG_ROOT 'vcpkg.exe'
& $vcpkg install "openssl:$opensslTriplet" "libffi:$libffiTriplet"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$openssl = Join-Path $env:VCPKG_INSTALLATION_ROOT "installed/$opensslTriplet"
$libffi = Join-Path $env:VCPKG_INSTALLATION_ROOT "installed/$libffiTriplet"
"OPENSSL_ROOT_DIR=$openssl" | Out-File -FilePath $env:GITHUB_ENV -Append
"WINGHEX_LIBFFI_ROOT=$libffi" | Out-File -FilePath $env:GITHUB_ENV -Append
"$openssl/bin" | Out-File -FilePath $env:GITHUB_PATH -Append
