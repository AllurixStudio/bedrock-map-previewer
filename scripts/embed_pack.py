"""Build one immutable byte array and a sorted, allocation-free file index."""
import argparse
from pathlib import Path
import re
import zipfile


def generate(archive, output):
    with zipfile.ZipFile(archive) as source:
        files = sorted(info.filename for info in source.infolist() if not info.is_dir())
        required = {'blocks.json', 'manifest.json', 'textures/terrain_texture.json',
                    'textures/flipbook_textures.json', 'font/default8.png'}
        if not required.issubset(files) or len(files) != len(set(files)):
            raise SystemExit('Invalid resource pack: missing index, extra directory level or duplicate names')
        raw = bytearray()
        index = []
        for name in files:
            if not re.fullmatch(r'[a-zA-Z0-9_./-]+[.](json|png|tga)', name) or '..' in name or name.startswith('/'):
                raise SystemExit(f'Unexpected resource name: {name}')
            data = source.read(name)
            if not data:
                raise SystemExit(f'Empty resource: {name}')
            index.append('    {"%s", {payload + %d, %d}},' % (name, len(raw), len(data)))
            raw.extend(data)

    # Numeric bytes avoid compiler string literal limits and endian assumptions.
    temporary = output.with_suffix('.tmp')
    with temporary.open('w', encoding='ascii', newline='\n') as inc:
        inc.write('constexpr unsigned char payload[] = {\n')
        numbers = [str(i) for i in range(256)]
        for start in range(0, len(raw), 64):
            inc.write(','.join(numbers[i] for i in raw[start:start + 64]) + ',\n')
        inc.write('};\nconstexpr EmbeddedFile entries[] = {\n')
        inc.write('\n'.join(index))
        inc.write('\n};\n')
    temporary.replace(output)
    print(f'Embedded {len(files)} resources ({len(raw)} bytes)')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    generate(args.archive, args.output)
