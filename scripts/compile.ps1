#requires -Version 7.0
param(
    [ValidateSet('build', 'test', 'portable', 'package', 'check-format')]
    [string]$Target = 'build',
    [ValidateSet('release', 'debug', 'relwithdebinfo')]
    [string]$Configuration = 'release'
)
$ErrorActionPreference = 'Stop'
$buildScript = Join-Path $PSScriptRoot 'build.py'
$buildArguments = @('--preset', "windows-msvc-$Configuration")
if ($Target -eq 'test') {
    $buildArguments += '--test'
} elseif ($Target -ne 'build') {
    $buildArguments += $Target
}
& python -B -X utf8 $buildScript @buildArguments
exit $LASTEXITCODE
