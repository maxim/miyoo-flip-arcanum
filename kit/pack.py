#!/usr/bin/env python3
"""Pack what the engine made on its first start, so that it starts quickly from a card.

    pack.py SETTINGS GAME DEST

SETTINGS is what's switched on, and GAME a game folder in which a new game has
been started with it. DEST gets defaults.cfg, ArcanumZFlip.dat and mods.tar.gz.
"""
import gzip
import hashlib
import io
from pathlib import Path
import re
import struct
import sys
import tarfile
import zlib

# Isolated Python (-I) doesn't add the script directory to the import path.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import hotfixes

MODULE = Path('modules/Arcanum')


def pack(settings_file, game, dest):
    # Not the game folder's own copy. The engine has added all the player's options
    # to that, and defaults.cfg would then undo their choices at every start.
    settings = settings_file.read_text()

    # The launcher keeps the end of the log by itself, written once at the end.
    settings = re.sub(r'^log file=.*$', 'log file=0', settings, flags=re.M)
    (dest / 'defaults.cfg').write_text(settings)

    mods = sorted(re.findall(r'^mod ([a-z0-9-]+)=1$', settings, re.M))
    pack_cache(game, dest / 'ArcanumZFlip.dat', mods)
    pack_mods(game, dest / 'mods.tar.gz', mods)


# ----- Maps and creatures -----

def pack_cache(game, target, mods):
    files = {'maps': None, 'proto': None, 'flip': None}

    # With no bundles active the last writable repository is data/.
    creatures = 'ce-mods/*/proto/*.pro' if mods else 'data/proto/*.pro'
    for folder, pattern in [('maps', MODULE / 'maps/*'), ('proto', creatures)]:
        # The sound sectors are module files, not generated map caches.
        paths = [p for p in game.glob(str(pattern)) if p != game / hotfixes.map_dir]
        if not paths:
            raise SystemExit(f'The engine made no {folder}')

        for path in paths:
            if folder == 'proto' and mods and path.parent.parent.name not in mods:
                raise SystemExit(f'Creature in a mod that is off: {path}')
            if not path.is_file() or path.is_symlink():
                raise SystemExit(f'Not a file: {path}')
            files[f'{folder}\\{path.name.lower()}'] = path

        print(f'{folder}: {len(paths)}')

    # Which things the story needs. Finding out means reading every dialog.
    files['flip\\arcanum-story.txt'] = game / MODULE / 'flip-story.txt'
    write_dat(target, files)


def write_dat(target, files):
    """Write one of the game's own archives. It searches them by name, so the
    names have to be sorted and in lower case, and folders need entries too."""
    index = bytearray()
    names_size = offset = 0

    with target.open('wb') as out:
        for key, path in sorted(files.items()):
            name = key.encode('ascii') + b'\0'
            index += struct.pack('<I', len(name)) + name
            names_size += len(name)

            if path is None:
                index += struct.pack('<5I', 0, 0x400, 0, 0, 0)
                continue

            data = creature(path) if path.suffix == '.pro' else path.read_bytes()
            packed = zlib.compress(data, 6)
            index += struct.pack('<5I', 0, 2, len(data), len(packed), offset)
            out.write(packed)
            offset += len(packed)

        # The first length counts itself, and the last one the index, the number
        # of files and the three numbers at the end.
        out.write(struct.pack('<II', offset + 4, len(files)))
        out.write(index)
        out.write(struct.pack('<4sII', b' TAD', names_size, len(index) + 16))


def creature(path):
    """A creature's file has 12 bytes that nothing reads, and they're different
    each time. Clear them, so the same game always makes the same archive."""
    data = path.read_bytes()
    version, blocked, kind, number = struct.unpack_from('<Ih22xh6xi', data)
    if (version, blocked, kind, number) != (119, -1, 1, int(path.name[:6])):
        raise SystemExit(f'Unknown kind of creature file: {path}')
    return data[:40] + bytes(12) + data[52:]


# ----- Mods -----

def pack_mods(game, target, mods):
    """Only the mods that are on. The launcher unpacks them into memory."""
    with gzip.GzipFile(target, 'wb', mtime=0) as stream:
        with tarfile.open(mode='w', fileobj=stream, format=tarfile.USTAR_FORMAT) as tar:
            # An older launcher would open the legacy saves with the preset's
            # rules. A directory where it expects to write a file stops it.
            defaults = target.with_name('defaults.cfg').read_bytes()
            if defaults.startswith(b'# rules: '):
                digest = hashlib.sha256(target.with_name('arcanum').read_bytes()).hexdigest()
                for name, contents in [('rules.cfg', defaults), ('engine.sha256', f'{digest}  arcanum\n'.encode())]:
                    entry = tarfile.TarInfo(f'arcanum-ce.cfg/{name}')
                    entry.size = len(contents)
                    tar.addfile(entry, io.BytesIO(contents))

            # Loose module files take precedence over the original archives.
            for name in hotfixes.files:
                data = (game / name).read_bytes()
                hotfixes.verify(name, data)
                entry = tarfile.TarInfo(str(name))
                entry.size = len(data)
                tar.addfile(entry, io.BytesIO(data))

            for mod in mods:
                folder = game / 'ce-mods' / mod
                if not (folder / 'features.cfg').is_file():
                    raise SystemExit(f'Missing mod: {mod}')

                for path in sorted(folder.rglob('*')):
                    if not path.is_file() or path.suffix == '.pro' or path.name == 'missing.dat':
                        continue
                    entry = tarfile.TarInfo(str(path.relative_to(game)))
                    entry.size = path.stat().st_size
                    with path.open('rb') as source:
                        tar.addfile(entry, source)

    print('Mods:', ', '.join(mods))


if __name__ == '__main__':
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    pack(*map(Path, sys.argv[1:]))
