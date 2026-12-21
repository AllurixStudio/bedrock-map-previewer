"""Check that both shipped binaries contain the complete pack and need no loose textures."""
import argparse
from pathlib import Path
import tarfile
import zipfile

SOURCE = Path(__file__).resolve().parents[1] / 'resources' / 'resource_pack.zip'


def packaged_files(path):
    if path.suffix == '.zip':
        with zipfile.ZipFile(path) as package:
            for entry in package.infolist():
                if not entry.is_dir():
                    yield entry.filename, package.read(entry)
    else:
        with tarfile.open(path, 'r:gz') as package:
            for entry in package:
                if entry.isdir():
                    continue
                if not entry.isfile():
                    raise SystemExit(f'Expected a regular file: {entry.name}')
                with package.extractfile(entry) as stream:
                    yield entry.name, stream.read()


def verify(path):
    with zipfile.ZipFile(SOURCE) as source:
        names = sorted(item.filename for item in source.infolist() if not item.is_dir())
        # Each binary must contain one contiguous, uncompressed copy of every source file.
        payload = b''.join(source.read(name) for name in names)
    suffix = '.exe' if path.suffix == '.zip' else ''
    expected = {'map-previewer' + suffix, 'mp-inspect' + suffix}
    for name, contents in packaged_files(path):
        if name.startswith('licenses/') and name.endswith('.txt'):
            continue
        if name not in expected:
            raise SystemExit(f'Unexpected or duplicate release entry: {name}')
        if not payload or contents.count(payload) != 1:
            raise SystemExit(f'Missing, duplicated or altered embedded pack: {name}')
        expected.remove(name)
        print(f'{name}: verified {len(names)} embedded files ({len(payload)} bytes)')
    if expected:
        raise SystemExit(f'Missing program(s) in {path.name}: {sorted(expected)}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    verify(parser.parse_args().archive)
