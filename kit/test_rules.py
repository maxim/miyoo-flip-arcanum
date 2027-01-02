"""Run on Linux after ./prepare. Exercise the actual launcher with a stand-in for the game."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pack

KIT = Path(__file__).resolve().parent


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
        restored = self.select('--preset', 'restored')
        added = ['interrupted-casts', 'launcher-blast', 'mcpherson-reply', 'thorvald-question',
                 'panarii-greeting', 'willoughsby-reward', 'loghaire-resurrection',
                 'vollinger-resurrection', 'shrouded-hills-ending']
        names = '+'.join(sorted(previous.split('+') + added))
        self.assertEqual(restored[0], '# rules: ' + names)
        for key in ('grenade caution', 'single turn start', 'spell effect owner',
                    'thorvald spectacles', 'thrown weapon target', 'interrupted casts end',
                    'grenade launcher blast', 'mcpherson reply', 'thorvald question',
                    'panarii greeting', 'willoughsby reward', 'loghaire resurrection',
                    'vollinger resurrection', 'shrouded hills ending'):
            self.assertIn(f'{key}=1', restored)
            self.assertNotIn(f'{key}=1', legacy.splitlines())
        self.play()
        self.select('--preset', 'custom', *previous_args)
        self.play()
        self.assertEqual((self.module / 'Rules' / previous / 'SaveCE/played').read_text(), 'xx')
        self.assertEqual((self.module / 'Rules' / names / 'SaveCE/played').read_text(), 'x')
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
