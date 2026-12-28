"""Apply the dialogue and sound fixes published after UAP hotfixes CE 1.2.1."""
import hashlib
from pathlib import Path
import struct
import sys
import zlib

# Flip, from Dergash (Unlicense), https://github.com/Dergash/arcanum-uap-hotfixes
# d1f25b88: no travelogue in Vooriden, including the low-INT reply.
# e22a1530, 79d162ba, 2ebaf0dd, 66d27471: Caladon cemetery and Dernholm
# pub, smithy and docks. See ../package for the exact revision.
module = Path('modules/Arcanum')
map_dir = module / 'maps/Arcanum1-024-fixed'
# SHA-256 of what the engine should actually see, after the sector merge.
files = {
    module / 'dlg/01270Murgo.dlg': 'b9e339b048a51da543d70d286445594d6ed58af343cb2ac7a0acaa139d8ead3a',
    map_dir / '110662517971.sec': '2955c8c8318839c1d6ca5892a703db19998e8f35974b3ab51d4a413c68b297a6',
    map_dir / '110729626835.sec': '74355a6e9313abbb071af96f7f3392de8a421c4608b480e32912913afcb3ea9d',
    map_dir / '110729626836.sec': '88b338d7598017f9aba46061dca7d16bf57a66fd706d5dbc325e3aea1f807c42',
    map_dir / '110796735699.sec': '012867cb43ad42f2722bb9d21966bc8a97ae6f1dddd05fa4c07e82de9c2d3458',
    map_dir / '122473678404.sec': 'd4daf1f6b35f9e59b55cd00333dfb5c977219ae1ada85eac24971745af07581a',
}


def sectors(archive):
    # The five originals live in Arcanum.dat, not any of PATCH0/1/8/9.
    # Read just the index and these compressed entries (TIG database.c).
    wanted = {str(p.relative_to(module)).lower(): p for p in files if p.suffix == '.sec'}
    result = {}
    with archive.open('rb') as stream:
        stream.seek(-4, 2)
        size, = struct.unpack('<I', stream.read(4))
        stream.seek(-size, 2)
        index = stream.read(size)
        count, = struct.unpack_from('<I', index)
        pos = 4
        for _ in range(count):
            length, = struct.unpack_from('<I', index, pos)
            pos += 4
            name = index[pos:pos + length].rstrip(b'\0').decode('latin1').replace('\\', '/')
            pos += length
            flags, raw, packed, offset = struct.unpack_from('<4x4I', index, pos)
            pos += 20
            path = wanted.get(name.lower())
            if path is not None:
                stream.seek(offset)
                data = zlib.decompress(stream.read(packed))
                if not flags & 2 or len(data) != raw or path in result:
                    raise ValueError(f'Unexpected sector in {archive}: {name}')
                result[path] = data
    return result


def sound_fix(original, edited):
    # The editor also reordered lights and rewrote object fields. Saves can
    # refer to them. Take only the tile script table (sector_load_game),
    # including Caladon's existing scripts. Ignore serialized next pointers
    # just as tile_script_list_load does. The final hashes pin the entire result.
    marker = struct.pack('<I', 0xAA0004)
    before, old = original.split(marker)
    _, new = edited.split(marker)
    old_count, = struct.unpack_from('<I', old)
    new_count, = struct.unpack_from('<I', new)
    node_size = 24
    table = bytearray(new[:4 + node_size * new_count])
    for pos in range(4, len(table), node_size):
        struct.pack_into('<I', table, pos + 20, 0)
    return before + marker + table + old[4 + node_size * old_count:]


def verify(path, data):
    if hashlib.sha256(data).hexdigest() != files[path]:
        raise ValueError(f'Wrong UAP hotfix: {path}. Remove its cached download and retry.')


def assemble(game, downloads):
    originals = sectors(game / 'modules/Arcanum.dat')
    for path in files:
        source = (downloads / path.name).read_bytes()
        data = sound_fix(originals[path], source) if path.suffix == '.sec' else source
        verify(path, data)
        target = game / path
        target.parent.mkdir(parents=True, exist_ok=True)
        with target.open('xb') as output:
            output.write(data)
    print('Added Murgo’s dialogue and five sectors with restored sounds')


if __name__ == '__main__':
    assemble(Path(sys.argv[1]), Path(sys.argv[2]))
