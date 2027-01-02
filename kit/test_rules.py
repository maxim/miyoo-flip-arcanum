"""Run on Linux after ./prepare. Exercise the actual launcher with a stand-in for the game."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hotfixes
import pack

KIT = Path(__file__).resolve().parent


class ItemTexts(unittest.TestCase):
    """Needs no game: the lines to correct, in a stand-in for UAP's archive."""
    name = 'mes/item_effect.mes'

    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.game = Path(temp.name)
        before, after = (b''.join(b'{%d}{%s} // \x92\r\n' % (number, texts[i].encode())
                                  for number, texts in hotfixes.corrections.items()) for i in (0, 1))
        self.before, self.after = (b'{1}{Other}\r\n' + lines + b'{9}{}' for lines in (before, after))
        pins = {**hotfixes.files, hotfixes.item_texts: hashlib.sha256(self.after).hexdigest()}
        replace = patch.object(hotfixes, 'files', pins)
        replace.start()
        self.addCleanup(replace.stop)

    def archive(self, name, text):
        source = self.game / 'text'
        source.write_bytes(text)
        pack.write_dat(self.game / name, {'mes': None, self.name.replace('/', '\\'): source})

    def refuse(self, message):
        # Before anything is written, or any other fix is even looked for.
        with self.assertRaisesRegex(ValueError, message):
            hotfixes.assemble(self.game, self.game / 'downloads')
        self.assertFalse((self.game / 'data').exists())
        self.assertFalse((self.game / 'modules').exists())

    def test_correct_only_the_listed_lines(self):
        self.archive('arcanum4.dat', b'{6176}{}')
        self.archive('Arcanum5.dat', self.before)
        self.assertEqual(hotfixes.corrected_texts(self.game), self.after)

    def test_refuse_other_descriptions(self):
        gloves = b'{8205}{AC:3, '
        self.assertEqual(self.before.count(gloves), 1)
        for text, message in [
            (self.before.replace(gloves, b'{8205}{RK:3, '), '8205'),
            (self.before.replace(gloves, b'{8204}{AC:3, '), '8205'),
            (self.before + b'\r\n{8205}{}', '8205'),
            (self.before.replace(b'Other', b'Another'), 'English UAP'),
            (self.after, 'English UAP'),
        ]:
            self.archive('Arcanum5.dat', text)
            self.refuse(message)

    def test_refuse_a_game_without_uap_or_with_a_newer_copy(self):
        self.refuse('no item descriptions')
        self.archive('arcanum4.dat', self.before)
        self.refuse('arcanum4.dat')
        self.archive('Arcanum5.dat', self.before)
        self.archive('Arcanum8.dat', self.before)
        self.refuse('Arcanum8.dat')


class ThorvaldScript(unittest.TestCase):
    """Needs no game: made-up lines in stand-ins for UAP's archive and the hotfixes'."""
    name = 'scr/01066thorvalddialogue.scr'

    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.game = Path(temp.name)
        (self.game / 'modules').mkdir()
        self.line = lambda number: bytes([number]) * 88 + struct.pack('<i8x8i', *bytes(9))
        self.lines = [self.line(number) for number in range(1, 6)]
        self.check = [self.line(number) for number in (101, 102)]
        self.uap = self.script(self.lines)
        self.hotfix = self.script(self.check + self.lines)
        self.after = self.script([bytes(44) + self.goto(5) + bytes(44), *self.lines[1:],
                                  *self.check, self.lines[0][:88] + self.goto(1)])
        digest = {name: hashlib.sha256(data).hexdigest() for name, data in
                  (('uap', self.uap), ('hotfix', self.hotfix), ('after', self.after))}
        for key, pins in (('files', {**hotfixes.files, hotfixes.thorvald: digest['after']}),
                          ('thorvald_sources', dict(zip(hotfixes.thorvald_sources, (digest['uap'], digest['hotfix']))))):
            replace = patch.object(hotfixes, key, pins)
            replace.start()
            self.addCleanup(replace.stop)
        self.archive('Arcanum5.dat', self.uap)
        self.archive('modules/Arcanum.PATCH8', self.hotfix)

    def goto(self, line):
        return struct.pack('<i8B8i', 3, 3, *bytes(7), line, *bytes(7))

    def script(self, lines):
        return b'header'.ljust(52, b'.') + struct.pack('<3I', len(lines), 50, 7) + b''.join(lines)

    def archive(self, name, data):
        source = self.game / 'script'
        source.write_bytes(data)
        pack.write_dat(self.game / name, {'scr': None, self.name.replace('/', '\\'): source})

    def refuse(self, message):
        # Before anything is written, or any other fix is even looked for.
        with patch.object(hotfixes, 'corrected_texts', return_value=b''), self.assertRaisesRegex(ValueError, message):
            hotfixes.assemble(self.game, self.game / 'downloads')
        self.assertFalse((self.game / 'data').exists())
        self.assertFalse((self.game / 'modules/Arcanum').exists())

    def test_keep_every_line_number_and_check_first(self):
        self.assertEqual(hotfixes.corrected_script(self.game), self.after)

    def test_refuse_other_scripts(self):
        for name, data, known in (('Arcanum5.dat', self.hotfix, self.uap),
                                  ('modules/Arcanum.PATCH8', self.uap, self.hotfix),
                                  ('modules/Arcanum.PATCH8', self.after, self.hotfix)):
            self.archive(name, data)
            self.refuse(name)
            self.archive(name, known)

    def test_refuse_a_game_without_the_hotfixes_or_with_a_newer_copy(self):
        self.archive('modules/Arcanum.PATCH9', self.hotfix)
        self.refuse('PATCH8')
        for path in self.game.glob('modules/*'):
            path.unlink()
        self.refuse('PATCH8')


class Rules(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.card = Path(temp.name)
        # Give the selector a disposable build with a feature probe, not a
        # dependency on an installed ARM runtime or the player's game.
        (self.card / 'engine').symlink_to(KIT.parent / 'engine', target_is_directory=True)
        (self.card / 'kit').mkdir()
        self.selector = self.card / 'kit/rules.py'
        shutil.copyfile(KIT / 'rules.py', self.selector)
        (self.card / 'out').mkdir()
        self.probe = self.card / 'out/arcanum'
        registry = (self.card / 'engine/src/game/feature_list.h').read_text()
        features = re.findall(r'^FEATURE\(\w+, "([^"]+)", false\)', registry, re.M)
        report = '\n'.join(f'{key}\tdefault-off' for key in features)
        self.probe.write_text(f'''#!/bin/sh
echo '{report}'
if [ "$2" = -capabilities ]; then echo 'capability pending-cast-ownership'; fi
''')
        self.probe.chmod(0o700)
        port = self.card / 'ports/arcflip'
        self.ce = port / 'ce'
        self.ce.mkdir(parents=True)
        self.module = port / 'gamedata/modules/Arcanum'
        (self.module / 'Save').mkdir(parents=True)
        (self.module / 'Save/Slot0000.gsi').write_text('old')
        (self.card / 'PortMaster').mkdir()
        (self.card / 'PortMaster/control.txt').write_text('directory=${XDG_DATA_HOME#/}\nget_controls() { :; }\n')
        (self.ce / 'ArcanumZFlip.dat').touch()
        (self.ce / 'ArcanumXRaces.dat').touch()
        self.defaults = self.ce / 'defaults.cfg'
        engine = self.ce / 'arcanum'
        engine.write_text('''#!/bin/bash
set -e
saves=modules/Arcanum/SaveCE
[ "$saves" -ef "${ARC_FLIP_OPTIONS%/*}" ]
# settings_save needs room for .tmp and the terminating NUL.
(( ${#ARC_FLIP_OPTIONS} + 4 < 260 ))
if ! grep -q '^# rules: ' arcanum-ce.cfg || grep -qx 'uap race mod=1' arcanum-ce.cfg; then
    [ -f ArcanumXRaces.dat ]
else
    [ ! -e ArcanumXRaces.dat ]
fi
printf x >> "$saves/played"
''')
        engine.chmod(0o700)

    def select(self, *args):
        subprocess.run([sys.executable, '-I', self.selector, self.defaults, *args], check=True)
        self.bundle()
        return self.defaults.read_text().splitlines()

    def bundle(self):
        # No game content or dialogue needed to test the matching rule record.
        with patch.object(pack.hotfixes, 'files', []):
            pack.pack_mods(self.card, self.ce / 'mods.tar.gz', [])

    def play(self, ok=True):
        result = subprocess.run(['bash', KIT / 'Arcanum.sh'], env={**os.environ, 'XDG_DATA_HOME': str(self.card)})
        self.assertEqual(result.returncode == 0, ok)

    def test_existing_campaign_and_selections_stay_apart(self):
        legacy = (KIT / 'settings.cfg').read_text()
        self.defaults.write_text(legacy)
        self.bundle()
        self.play()
        self.assertEqual((self.module / 'SaveCE/Slot0000.gsi').read_text(), 'old')
        self.select('--preset', 'original')
        self.play()
        # The original Restored package used just grenade caution. Updating
        # the engine must not expand that campaign or move its checkpoint.
        self.select('--preset', 'custom', '--enable', 'grenade-caution')
        self.play()
        previous = 'grenade-caution+single-turn-start+spell-effects+thorvald-spectacles+throwing-daggers'
        previous_args = [arg for rule in previous.split('+') for arg in ('--enable', rule)]
        self.select('--preset', 'custom', *previous_args)
        self.play()
        # The next one just fits in a folder's name.
        latest = '+'.join(sorted(previous.split('+') + [
            'interrupted-casts', 'launcher-blast', 'mcpherson-reply', 'thorvald-question',
            'panarii-greeting', 'willoughsby-reward', 'loghaire-resurrection',
            'vollinger-resurrection', 'shrouded-hills-ending']))
        latest_args = [arg for rule in latest.split('+') for arg in ('--enable', rule)]
        self.select('--preset', 'custom', *latest_args)
        self.play()
        # Longer lists, like the one after it and today's, go by their hash.
        hashed = '+'.join(sorted(latest.split('+') + ['willoughsby-fee', 'quest-handovers', 'agreed-prices']))
        hashed_args = [arg for rule in hashed.split('+') for arg in ('--enable', rule)]
        self.select('--preset', 'custom', *hashed_args)
        self.play()
        restored = self.select('--preset', 'restored')
        names = '+'.join(sorted(hashed.split('+') + ['armor-class-once']))
        self.assertEqual(restored[0], '# rules: ' + names)
        hashed_folder, folder = ('@' + hashlib.sha256(s.encode()).hexdigest() for s in (hashed, names))
        for key in ('grenade caution', 'single turn start', 'spell effect owner',
                    'thorvald spectacles', 'thrown weapon target', 'interrupted casts end',
                    'grenade launcher blast', 'mcpherson reply', 'thorvald question',
                    'panarii greeting', 'willoughsby reward', 'loghaire resurrection',
                    'vollinger resurrection', 'shrouded hills ending', 'willoughsby fee',
                    'quest handovers', 'agreed prices', 'armor class once'):
            self.assertIn(f'{key}=1', restored)
            self.assertNotIn(f'{key}=1', legacy.splitlines())
        self.play()
        for args in (previous_args, latest_args, hashed_args):
            self.select('--preset', 'custom', *args)
            self.play()
        self.assertEqual((self.module / 'Rules' / previous / 'SaveCE/played').read_text(), 'xx')
        self.assertEqual((self.module / 'Rules' / latest / 'SaveCE/played').read_text(), 'xx')
        self.assertEqual((self.module / 'Rules' / hashed_folder / 'SaveCE/played').read_text(), 'xx')
        self.assertEqual((self.module / 'Rules' / folder / 'SaveCE/played').read_text(), 'x')
        self.select('--preset', 'custom', '--enable', 'grenade-caution')
        self.play()
        self.assertEqual((self.module / 'Rules/grenade-caution/SaveCE/played').read_text(), 'xx')
        self.assertEqual((self.module / 'Rules/original/SaveCE/played').read_text(), 'x')
        self.assertFalse(list((self.module / 'Rules').rglob('Slot*.gsi')))
        changes = self.select('--preset', 'enhanced', '--disable', 'grenade-caution', '--enable', 'extra-races')
        self.assertIn('uap level cap 100=1', changes)
        self.assertIn('simultaneous npc turns=1', changes)
        self.assertNotIn('grenade caution=1', changes)
        self.assertIn('thrown weapon target=1', changes)
        self.play()
        self.defaults.write_text(legacy)
        self.play(ok=False)  # Incomplete downgrade: preset bundle with old settings.
        self.bundle()
        self.play()
        self.assertEqual((self.module / 'SaveCE/played').read_text(), 'xx')

    def test_shutdown_path_fits_even_with_all_choices(self):
        defaults = self.select('--preset', 'enhanced', '--enable', 'music-shuffle',
                               '--enable', 'extra-races', '--enable', 'main-line-fixes')
        self.play()
        key = defaults[0].removeprefix('# rules: ')
        folder = '@' + hashlib.sha256(key.encode()).hexdigest()
        self.assertEqual((self.module / 'Rules' / folder / 'SaveCE/played').read_text(), 'x')

    def test_long_selections_keep_the_full_header_and_separate_saves(self):
        # Two different selections can agree through the last character FAT
        # can store. Test the boundary even if the current presets are short.
        self.select('--preset', 'original')
        body = self.defaults.read_text().split('\n', 1)[1]
        first = 'a' * 255
        for key in (first, first + '+b', first + '+c', first + '+b'):
            self.defaults.write_text(f'# rules: {key}\n' + body)
            self.bundle()
            self.play()
            self.assertEqual(self.defaults.read_text().splitlines()[0], '# rules: ' + key)
        for key, count in [(first, 1), (first + '+b', 2), (first + '+c', 1)]:
            folder = key if key == first else '@' + hashlib.sha256(key.encode()).hexdigest()
            played = self.module / 'Rules' / folder / 'SaveCE/played'
            self.assertEqual(played.read_text(), 'x' * count)

    def test_legacy_race_archive_is_always_available(self):
        for setting in ('uap race mod = 1', 'uap race mod=0'):
            self.defaults.write_text(f'uap fixes=1\n{setting}\n')
            self.bundle()
            self.play()
        self.assertEqual((self.module / 'SaveCE/played').read_text(), 'xx')

    def test_refuse_an_old_engine(self):
        self.probe.write_text(self.probe.read_text().replace('grenade caution', 'different switch'))
        result = subprocess.run([sys.executable, '-I', self.selector, self.defaults, '--preset', 'restored'],
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Run ./build', result.stderr)
        self.assertFalse(self.defaults.exists())

    def test_interrupted_casts_need_more_than_the_old_switch(self):
        self.probe.write_text(self.probe.read_text().replace('pending-cast-ownership', 'older'))
        result = subprocess.run([sys.executable, '-I', self.selector, self.defaults, '--enable', 'interrupted-casts'],
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Run ./build', result.stderr)
        self.assertFalse(self.defaults.exists())
        self.select('--preset', 'original')

    def test_refuse_incomplete_copy(self):
        self.select('--enable', 'extra-races')
        (self.ce / 'ArcanumXRaces.dat').unlink()
        self.play(ok=False)
        self.select('--preset', 'enhanced')
        (self.ce / 'arcanum').write_text('#!/bin/bash\nexit 0\n')
        self.play(ok=False)
        self.assertFalse((self.module / 'Rules').exists())

    def test_refuse_mixed_presets_before_touching_saves(self):
        self.select('--preset', 'restored')
        before = self.defaults.read_bytes()
        self.select('--preset', 'original')
        self.defaults.write_bytes(before)
        self.play(ok=False)
        self.assertFalse((self.module / 'SaveCE').exists())
        self.assertFalse((self.module / 'Rules').exists())


if __name__ == '__main__':
    unittest.main()
