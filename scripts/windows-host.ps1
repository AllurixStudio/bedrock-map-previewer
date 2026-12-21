#requires -Version 7.0
# This MSVC distribution's CMake exits during the ABI probe under a non-ASCII
# installation path. Expose a local alias only, without copying the toolchain.
param([Parameter(Mandatory)][string]$Tools)
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).ProviderPath
$sourceDir = (Resolve-Path -LiteralPath $Tools).ProviderPath
function Add-LocalAlias([string]$Name, [string]$Target) {
    $link = Join-Path $project ".deps/$Name"
    $existing = Get-Item -LiteralPath $link -Force -ErrorAction SilentlyContinue
    if ($existing) {
        if ($existing.LinkType -ne 'Junction' -or $existing.Target -ne $Target) {
            throw "Refusing to replace a different .deps/$Name entry."
        }
        return
    }
    New-Item -ItemType Junction -Path $link -Target $Target -ErrorAction Stop | Out-Null
}
Add-LocalAlias 'host-msvc' $sourceDir

# CMake resolves junctions on its executable when locating its own modules.
# A hard link preserves the ASCII launch path without copying the binaries.
$cmakeRoot = Join-Path $sourceDir 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake'
$bin = Join-Path $project '.deps/host-cmake/bin'
[IO.Directory]::CreateDirectory($bin) | Out-Null
Add-LocalAlias 'host-cmake/share' (Join-Path $cmakeRoot 'share')
foreach ($tool in @('cmake.exe', 'ctest.exe', 'cpack.exe', 'cmcldeps.exe')) {
    $path = Join-Path $bin $tool
    $origin = Join-Path $cmakeRoot "bin/$tool"
    if (!(Test-Path -LiteralPath $path)) {
        New-Item -ItemType HardLink -Path $path -Target $origin -ErrorAction Stop | Out-Null
    } elseif ((Get-Item -LiteralPath $path).LinkType -ne 'HardLink') {
        throw "Unexpected compiler tool: $path"
    }
}
