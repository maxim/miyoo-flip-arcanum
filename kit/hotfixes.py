"""Apply the dialogue and sound fixes published after UAP hotfixes CE 1.2.1,
and correct item descriptions and Thorvald's script in the player's own copy."""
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
item_texts = Path('data/mes/item_effect.mes')
thorvald = module / 'scr/01066ThorvaldDialogue.scr'
# SHA-256 of what the engine should actually see, after the sector merge
# and our corrections.
files = {
    item_texts: '24f09a037372898190980a5fc6fa026d916e2c51376428eb3dccfbde3f363465',
    thorvald: 'b20508f8cf636167f7547882fcf0e3286bddd34a3eef8b449102992a444defe4',
    module / 'dlg/01270Murgo.dlg': 'b9e339b048a51da543d70d286445594d6ed58af343cb2ac7a0acaa139d8ead3a',
    map_dir / '110662517971.sec': '2955c8c8318839c1d6ca5892a703db19998e8f35974b3ab51d4a413c68b297a6',
    map_dir / '110729626835.sec': '74355a6e9313abbb071af96f7f3392de8a421c4608b480e32912913afcb3ea9d',
    map_dir / '110729626836.sec': '88b338d7598017f9aba46061dca7d16bf57a66fd706d5dbc325e3aea1f807c42',
    map_dir / '110796735699.sec': '012867cb43ad42f2722bb9d21966bc8a97ae6f1dddd05fa4c07e82de9c2d3458',
    map_dir / '122473678404.sec': 'd4daf1f6b35f9e59b55cd00333dfb5c977219ae1ada85eac24971745af07581a',
}
# UAP 2.0.2 descriptions that contradict the item's own numbers. Its record,
# script and siblings agree with each other, so only the text is wrong.
# Number in item_effect.mes: (all that UAP says, all it should say).
corrections = {
    6176: ('D:3-6 Bypasses AC/DR', 'D:3-6 Bypasses DR'),  # Stiletto
    # Creep Armour. UAP corrected the same numbers of the Regenerative Jackets.
    8154: ('AC:10 DR:+5 FR:+5 NP:-10(+15) Backstab, Prowling +2', 'AC:8 DR:14 FR:5 NP:-10(+15) Backstab, Prowling +2'),
    8205: ('AC:3, Carry: +1000, WP: -2', 'DR:3, Carry: +1000, WP: -2'),  # Teamster Gloves
    # The magick chainmails are a step behind against electricity. The
    # original game said so, but UAP's wording lost it. Longer lines are cut off.
    8221: ('AC:12(+5) DR:23 FR:5 ER:-10 All Resistances(+5)', 'AC:12(+5) DR:23 FR:5 ER:-10 All(+5) but ER(+0)'),
    8222: ('AC:12(+5) DR:10 FR:5 ER:-10 All Resistances(+5)', 'AC:12(+5) DR:10 FR:5 ER:-10 All(+5) but ER(+0)'),
    8223: ('AC:12(+10) DR:23 FR:5 ER:-10 All Resistances(+10)', 'AC:12(+10) DR:23 FR:5 ER:-10 All(+10) but ER(+5)'),
    8224: ('AC:12(+10) DR:10 FR:5 ER:-10 All Resistances(+10)', 'AC:12(+10) DR:10 FR:5 ER:-10 All(+10) but ER(+5)'),
    8225: ('AC:12(+15) DR:23 FR:5 ER:-10 All Resistances(+15)', 'AC:12(+15) DR:23 FR:5 ER:-10 All(+15) but ER(+10)'),
    8226: ('AC:12(+15) DR:10 FR:5 ER:-10 All Resistances(+15)', 'AC:12(+15) DR:10 FR:5 ER:-10 All(+15) but ER(+10)'),
    8227: ('AC:12(+20) DR:23 FR:5 ER:-10 All Resistances(+20)', 'AC:12(+20) DR:23 FR:5 ER:-10 All(+20) but ER(+15)'),
    8228: ('AC:12(+20) DR:21 FR:5 ER:-10 All Resistances(+20)', 'AC:12(+20) DR:21 FR:5 ER:-10 All(+20) but ER(+15)'),
    # These burn. FT is the game's short form for fatigue, FD for fire.
    15132: ('D:5-30 FT:5-30', 'D:5-30 FD:5-30'),  # Explosive Grenade
    15134: ('D:100-200 FT:5-20', 'D:100-200 FD:5-20'),  # Dynamite
    15209: ('D:3-15 FT:3-15', 'D:3-15 FD:3-15'),  # Molotov Cocktail
}
# Thorvald's script (1066) in UAP 2.0.2, and in the hotfixes 1.2.1.
thorvald_sources = {
    'Arcanum5.dat': '8491a47f5f99ecc1e15355d6da048b4d510d459a4539bcf24f74280deea41725',
    'modules/Arcanum.PATCH8': '36f246698464220338819d5eb8072957d12a5c33466c98ecb3abd13fc39fe2c0',
}


def read_dat(archive, wanted):
    # Read just the index and the wanted entries (TIG database.c). WANTED has
    # their lower-case names with forward slashes, and what to call them here.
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
                    raise ValueError(f'Unexpected entry in {archive}: {name}')
                result[path] = data
    return result


def sectors(archive):
    # The five originals live in Arcanum.dat, not any of PATCH0/1/8/9.
    return read_dat(archive, {str(p.relative_to(module)).lower(): p for p in files if p.suffix == '.sec'})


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


def correct(original):
    # Comments behind the text stay. The final hash pins every other line.
    lines = original.split(b'\r\n')
    for number, (old, new) in corrections.items():
        before, after = (b'{%d}{%s}' % (number, text.encode('ascii')) for text in (old, new))
        places = [i for i, line in enumerate(lines) if line.startswith(b'{%d}' % number)]
        if len(places) != 1 or not lines[places[0]].startswith(before):
            raise ValueError(f"Item description {number} isn't the one from the English UAP 2.0.2. Nothing was changed.")
        lines[places[0]] = after + lines[places[0]][len(before):]
    data = b'\r\n'.join(lines)
    if hashlib.sha256(data).hexdigest() != files[item_texts]:
        raise ValueError("The item descriptions aren't the ones from the English UAP 2.0.2. Nothing was changed.")
    return data


def corrected_texts(game):
    # The engine doesn't merge copies of this file. Loose data/ wins, then the
    # last archive by name. Don't hide a newer copy than the one we know.
    name = str(item_texts.relative_to('data'))
    for path in sorted(game.glob('*.dat'), key=lambda path: path.name.lower(), reverse=True):
        found = read_dat(path, {name: name})
        if found:
            break
    else:
        raise ValueError('There are no item descriptions in the game folder')
    if path.name.lower() != 'arcanum5.dat':
        raise ValueError(f"The item descriptions come from {path.name}, not from UAP's Arcanum5.dat. Nothing was changed.")
    return correct(found[name])


def goto(line):
    # One action: its type, what its 8 operands are (3 is a number), and them.
    return struct.pack('<i8s8i', 3, b'\3', line, *bytes(7))


def renumber(uap, hotfix):
    # The hotfixes put a strength check in front of Thorvald's script, for the
    # reply that scares him into giving up his spectacles. That moved every
    # other line down by two. But replies 299 and 858, Magnus (1871) and the
    # script for entering a town (2709) ask for lines 17, 24, 29, 37, 39 and 41
    # by number. So he never went home, and other lines ran instead.
    #
    # Keep UAP's lines where they were, with its changes to 16 and 33, which
    # the hotfix had lost. Line 0 jumps behind the last one to the same check,
    # and then to what line 0 did. Like that, no caller has to change.
    size = 132  # a condition and two actions, 44 bytes each (script.h)
    lines, check = ([data[i:i + size] for i in range(64, len(data), size)] for data in (uap, hotfix))
    first = bytes(44) + goto(len(lines)) + bytes(44)
    again = lines[0][:88] + goto(1)
    result = [first, *lines[1:], *check[:2], again]
    # The header has the number of lines, and of those there's room for (50).
    return uap[:52] + struct.pack('<I', len(result)) + uap[56:64] + b''.join(result)


def corrected_script(game):
    name = str(thorvald.relative_to(module)).lower()
    patches = [path for path in sorted(game.glob('modules/Arcanum.PATCH*')) if read_dat(path, {name: name})]
    if not patches or patches[-1].name != 'Arcanum.PATCH8':
        raise ValueError("Thorvald's script doesn't come from the hotfixes' Arcanum.PATCH8. Nothing was changed.")
    copies = []
    for source, digest in thorvald_sources.items():
        data = read_dat(game / source, {name: name}).get(name, b'')
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Thorvald's script in {source} isn't the expected one. Nothing was changed.")
        copies.append(data)
    data = renumber(*copies)
    if hashlib.sha256(data).hexdigest() != files[thorvald]:
        raise ValueError("Thorvald's corrected script came out wrong. Nothing was changed.")
    return data


def verify(path, data):
    if hashlib.sha256(data).hexdigest() != files[path]:
        raise ValueError(f'Wrong UAP hotfix: {path}. Remove its cached download and retry.')


def write(target, data):
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open('xb') as output:
        output.write(data)


def assemble(game, downloads):
    made = {item_texts: corrected_texts(game), thorvald: corrected_script(game)}
    originals = sectors(game / 'modules/Arcanum.dat')
    for path in files:
        if path in made:
            write(game / path, made[path])
            continue
        source = (downloads / path.name).read_bytes()
        data = sound_fix(originals[path], source) if path.suffix == '.sec' else source
        verify(path, data)
        write(game / path, data)
    print('Added Murgo’s dialogue and five sectors with restored sounds')
    print(f'Corrected {len(corrections)} item descriptions and the line numbers of Thorvald’s script')


if __name__ == '__main__':
    assemble(Path(sys.argv[1]), Path(sys.argv[2]))
