#requires -Version 7.0
param([Parameter(Mandatory)][string]$Setup, [string]$World)
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).ProviderPath
$packages = (Resolve-Path -LiteralPath (Join-Path $project 'dist/packages')).ProviderPath
$setupFile = Get-Item -LiteralPath $Setup
if ($setupFile.DirectoryName -ne $packages -or $setupFile.Name -notmatch '^MapPreviewer-\d+\.\d+\.\d+-windows-x64-setup\.exe$') {
    throw 'Expected the generated installer in dist/packages.'
}
$prefix = $setupFile.FullName -replace '-setup\.exe$', ''
foreach ($line in Get-Content -LiteralPath "$prefix-SHA256SUMS.txt") {
    $digest, $name = $line -split '  ', 2
    if ($name -ne [IO.Path]::GetFileName($name) -or (Get-FileHash -LiteralPath (Join-Path $packages $name)).Hash -ne $digest) {
        throw 'Package checksum mismatch.'
    }
}
& python -B (Join-Path $PSScriptRoot 'verify_resource_pack.py') "$prefix-portable.zip"
if ($LASTEXITCODE -ne 0) { throw 'Embedded resources failed verification.' }
$testRoot = Join-Path $project ('build/package-test/' + [guid]::NewGuid().ToString('N'))
$install = Join-Path $testRoot '中文 安装目录'
$previousTemp = $env:TEMP
$previousTmp = $env:TMP
[IO.Directory]::CreateDirectory($testRoot) | Out-Null
function Invoke-IsolatedSetup {
    $process = Start-Process -FilePath $setupFile.FullName -ArgumentList @('/S', '/NOREGISTER', "/D=$install") -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "Installer returned $($process.ExitCode)" }
}
try {
    $env:TEMP = $testRoot
    $env:TMP = $testRoot
    Invoke-IsolatedSetup
    $extracted = Join-Path $testRoot 'portable'
    Expand-Archive -LiteralPath "$prefix-portable.zip" -DestinationPath $extracted
    $payload = Get-ChildItem -LiteralPath $extracted -File -Recurse
    foreach ($file in $payload) {
        $relative = [IO.Path]::GetRelativePath($extracted, $file.FullName)
        if ($relative -notmatch '^(map-previewer\.exe|mp-inspect\.exe|licenses[\\/][\w.-]+\.txt)$') {
            throw "Unexpected file: $relative"
        }
        $installed = Join-Path $install $relative
        if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $installed).Hash) {
            throw "Different payload for $relative"
        }
    }
    if (Test-Path -LiteralPath (Join-Path $install 'resource_pack')) { throw 'Unexpected external textures' }
    $inspect = Join-Path $install 'mp-inspect.exe'
    & $inspect --help | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Inspector failed' }
    if ($World) {
        $inputFile = (Resolve-Path -LiteralPath $World).ProviderPath
        $info = & $inspect $inputFile | ConvertFrom-Json
        if ($LASTEXITCODE -ne 0 -or !$info.dimensions) { throw 'Failed to read the test map' }
        $materials = & $inspect $inputFile --auto | ConvertFrom-Json
        if ($LASTEXITCODE -ne 0 -or $materials.textures -lt 2) { throw 'Bundled texture lookup failed' }
        $image = Join-Path $testRoot 'render.png'
        $viewer = Join-Path $install 'map-previewer.exe'
        $render = Start-Process -FilePath $viewer -ArgumentList @('"' + $inputFile + '" --capture "' + $image + '" --projection spatial --clean') -WindowStyle Hidden -Wait -PassThru
        if ($render.ExitCode -ne 0 -or !(Test-Path -LiteralPath $image)) { throw 'Capture failed' }
    }
    if (Get-ChildItem -LiteralPath (Join-Path $install 'temp') -Force -ErrorAction SilentlyContinue) {
        throw 'Snapshot files left behind after exit'
    }
    $history = Join-Path $install 'recent-maps.json'
    if (Test-Path -LiteralPath $history) { throw 'Headless mode unexpectedly wrote history' }
    Set-Content -LiteralPath $history -Value '[]' -NoNewline
    $userFile = Join-Path $install 'resource_pack/vanilla/textures/blocks/personal.txt'
    [IO.Directory]::CreateDirectory((Split-Path -Parent $userFile)) | Out-Null
    Set-Content -LiteralPath $userFile -Value 'untouched' -NoNewline
    Invoke-IsolatedSetup
    $uninstaller = Join-Path $install 'Uninstall.exe'
    $process = Start-Process -FilePath $uninstaller -ArgumentList '/S' -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw 'Uninstall failed' }
    foreach ($file in $payload) {
        $relative = [IO.Path]::GetRelativePath($extracted, $file.FullName)
        if (Test-Path -LiteralPath (Join-Path $install $relative)) { throw "Failed to remove $relative" }
    }
    if ((Get-Content -LiteralPath $history -Raw) -ne '[]' -or (Get-Content -LiteralPath $userFile -Raw) -ne 'untouched') {
        throw 'User files were not preserved'
    }
    Write-Host "Verified $($payload.Count) payload files, reinstall, uninstall and user file preservation."
} finally {
    $env:TEMP = $previousTemp
    $env:TMP = $previousTmp
}
# A failure leaves the single isolated test run available to diagnose.
$verified = (Resolve-Path -LiteralPath $testRoot).ProviderPath
$parent = [IO.Path]::GetFullPath('build/package-test', $project)
if ((Split-Path -Parent $verified) -ne $parent -or (Split-Path -Leaf $verified) -notmatch '^[a-f0-9]{32}$' -or (Get-Item -LiteralPath $verified).LinkType) {
    throw 'Refusing to clean an unexpected test path'
}
Remove-Item -LiteralPath $verified -Recurse -Force
