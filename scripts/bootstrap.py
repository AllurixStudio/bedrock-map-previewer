"""Prepare verified local sources. CMake itself does not fetch dependencies."""
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import sys
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
STAGE = ROOT / '.deps'


def fetch(name, spec, offline):
    dest = STAGE / spec.get('file', name + '.zip')
    if dest.exists():
        data = dest.read_bytes()
    elif offline:
        raise SystemExit(f'Missing dependency: {name}')
    else:
        with urllib.request.urlopen(spec['url'], timeout=120) as response:
            data = response.read()
    if hashlib.sha256(data).hexdigest() != spec['sha256']:
        raise SystemExit(f'Unexpected dependency digest: {name}')
    if not dest.exists():
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
    return data


def extract(data, folder):
    base = (STAGE / folder).resolve()
    if base.is_dir():
        return
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for item in archive.infolist():
            path = (STAGE / item.filename).resolve()
            if not path.is_relative_to(base):
                raise ValueError(item.filename)
            if item.is_dir():
                continue
            path.parent.mkdir(exist_ok=True, parents=True)
            with archive.open(item) as source, path.open('xb') as output:
                shutil.copyfileobj(source, output)


def main():
    STAGE.mkdir(exist_ok=True)
    lock = json.loads((ROOT / 'deps.lock.json').read_text(encoding='utf8'))
    for name, spec in lock.items():
        if name == 'nsis' and (os.name != 'nt' or '--packaging' not in sys.argv):
            continue
        if name == 'sdl-static' and os.name != 'nt' and '--bundled-sdl' not in sys.argv:
            continue
        data = fetch(name, spec, '--offline' in sys.argv)
        if 'folder' in spec:
            extract(data, spec['folder'])
        print('OK', name)


if __name__ == '__main__':
    main()
