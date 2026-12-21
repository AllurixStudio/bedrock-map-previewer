"""Use CMake presets, with MSVC discovery for ordinary Windows shells."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def local_toolchain():
    if os.name != 'nt':
        return
    provided = os.environ.get('MP_MSVC_TOOLS')
    if not provided and shutil.which('cl') and shutil.which('cmake'):
        return
    config = ROOT / '.deps' / 'msvc-tools.txt'
    if not provided and config.is_file():
        provided = config.read_text(encoding='utf-8-sig').strip()
        if provided and not Path(provided).is_absolute():
            raise SystemExit('Expected an absolute toolchain path in .deps/msvc-tools.txt.')
    cached = ROOT / '.deps' / 'host-msvc'
    tools = Path(provided).resolve() if provided else cached
    if not provided and not tools.is_dir():
        vswhere = Path(os.environ['ProgramFiles(x86)']) / 'Microsoft Visual Studio/Installer/vswhere.exe'
        if vswhere.is_file():
            installation = subprocess.check_output(
                [vswhere, '-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
                 '-property', 'installationPath', '-utf8'], encoding='utf-8-sig').strip()
            if installation:
                tools = Path(installation)
    if not str(tools).isascii() and tools.drive == ROOT.drive:
        subprocess.run(['pwsh', '-NoProfile', '-File', ROOT / 'scripts/windows-host.ps1', '-Tools', tools],
                       cwd=ROOT, check=True)
        tools = cached
    versions = tools / 'VC' / 'Tools' / 'MSVC'
    vc = max((p for p in versions.glob('*') if (p / 'bin/Hostx64/x64/cl.exe').is_file()),
             key=lambda p: tuple(int(v) for v in p.name.split('.') if v.isdigit()), default=None)
    if vc is None:
        raise SystemExit('Start an x64 MSVC developer shell before building.')
    cmake = tools / 'Common7' / 'IDE' / 'CommonExtensions' / 'Microsoft' / 'CMake'
    cmake_bin = ROOT / '.deps/host-cmake/bin' if tools == cached else cmake / 'CMake/bin'
    sdk = Path(os.environ['ProgramFiles(x86)']) / 'Windows Kits' / '10'
    version = max((p.name for p in (sdk / 'Include').glob('10.*')
                   if (sdk / 'Lib' / p.name / 'um/x64/kernel32.lib').is_file()
                   and (sdk / 'bin' / p.name / 'x64/rc.exe').is_file()),
                  key=lambda name: tuple(int(v) for v in name.split('.') if v.isdigit()), default=None)
    if version is None:
        raise SystemExit('Install the Windows 10 or 11 SDK before building.')
    include = sdk / 'Include' / version
    lib = sdk / 'Lib' / version

    def paths(*parts):
        return os.pathsep.join(map(str, parts))

    os.environ.update(
        PATH=paths(vc / 'bin/Hostx64/x64', sdk / 'bin' / version / 'x64',
                   cmake_bin, cmake / 'Ninja', os.environ['PATH']),
        INCLUDE=paths(vc / 'include', include / 'ucrt', include / 'shared', include / 'um', include / 'winrt'),
        LIB=paths(vc / 'lib/x64', lib / 'um/x64', lib / 'ucrt/x64'),
    )


def main():
    defaults = {'win32': 'windows-msvc-release', 'darwin': 'macos-release'}
    parser = argparse.ArgumentParser()
    parser.add_argument('target', nargs='?', default='')
    parser.add_argument('--preset', default=defaults.get(sys.platform, 'linux-release'))
    parser.add_argument('--test', action='store_true')
    parser.add_argument('--install', action='store_true')
    args = parser.parse_args()
    scratch = ROOT / 'build' / 'tool-temp'
    scratch.mkdir(parents=True, exist_ok=True)
    os.environ.update(TEMP=str(scratch), TMP=str(scratch), TMPDIR=str(scratch))
    local_toolchain()
    if args.target == 'package':
        if args.preset != 'windows-msvc-release' or os.name != 'nt':
            parser.error('The Windows installer requires windows-msvc-release on Windows.')
        subprocess.run(['cmake', '--workflow', '--preset', 'windows-package'], cwd=ROOT, check=True)
        return
    subprocess.run(['cmake', '--preset', args.preset], cwd=ROOT, check=True)
    command = ['cmake', '--build', '--preset', args.preset]
    if args.target:
        command.extend(['--target', args.target])
    subprocess.run(command, cwd=ROOT, check=True)
    if args.test:
        subprocess.run(['ctest', '--preset', args.preset], cwd=ROOT, check=True)
    if args.install:
        subprocess.run(['cmake', '--install', ROOT / 'build' / args.preset], cwd=ROOT, check=True)


if __name__ == '__main__':
    main()
