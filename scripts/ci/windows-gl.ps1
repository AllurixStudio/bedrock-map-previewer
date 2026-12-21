#requires -Version 7.0
# The hosted Windows runner does not provide a hardware OpenGL context.
# Use an app-local driver only in the build tree; never install it or ship it.
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).ProviderPath
$bin = Join-Path $project 'build/windows-msvc-release/bin'
$archive = Join-Path $project 'build/mesa-26.3.2.7z'
$uri = 'https://github.com/pal1000/mesa-dist-win/releases/download/26.3.2/mesa3d-26.3.2-release-msvc.7z'
$digest = 'c84f03ab5732298821e9d72c9d459f5301a1f1a98ce9a195f0e5fabfc8056d08'
New-Item -ItemType Directory -Path $bin -Force | Out-Null
Invoke-WebRequest -Uri $uri -OutFile $archive -MaximumRetryCount 2 -TimeoutSec 180
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $digest) {
    throw 'Unexpected Mesa archive digest'
}
& 7z e $archive "-o$bin" -y x64/opengl32.dll x64/libgallium_wgl.dll
if ($LASTEXITCODE -ne 0) { throw 'Unable to unpack software OpenGL' }
foreach ($file in 'opengl32.dll', 'libgallium_wgl.dll') {
    if (!(Test-Path -LiteralPath (Join-Path $bin $file) -PathType Leaf)) {
        throw "Missing Mesa library: $file"
    }
}
