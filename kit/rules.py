"""Resolve a new Flip selection with the pinned desktop campaign launcher."""
import argparse
import hashlib
from pathlib import Path
import runpy
import subprocess


ROOT = Path(__file__).resolve().parents[1]
FAT_NAME_LIMIT = 255


def main():
    launcher = ROOT / 'engine/tools/campaign'
    if not launcher.is_file():
        raise SystemExit('Rule presets need the pinned engine source. Run ./build first.')
    desktop = runpy.run_path(str(launcher))
    if 'supports_rules' not in desktop:
        raise SystemExit('The engine source predates these rules. Run ./build again.')
    parser = argparse.ArgumentParser(allow_abbrev=False)
    parser.add_argument('output', type=Path)
    desktop['add_rule_arguments'](parser)
    args = parser.parse_args()
    campaign = desktop['Campaign'].new('uap', args.preset, args.enable, args.disable)

    # A freshly prepared source tree can still have an older executable.
    report = subprocess.check_output([ROOT / 'out/arcanum', '-features', '-capabilities'], text=True, timeout=10)
    features = {line.split('\t')[0] for line in report.splitlines() if line.endswith('\tdefault-off')}
    required = {key for key in campaign.rules if not key.startswith('mod ')}
    if not required <= features or not desktop['supports_rules'](campaign.rules, report):
        raise SystemExit('Engine lacks the selected rules. Run ./build again.')

    # The launcher keeps saves apart by exact selection, even if the presets
    # change. Never derive a directory name from an unvalidated command line.
    names = sorted(campaign.choices['enable'])
    key = '+'.join(names) or 'original'
    options = {**campaign.rules, 'ce save folder': 1}
    lines = [f'# rules: {key}'] + [f'{name}={value}' for name, value in options.items()]
    args.output.write_text('\n'.join(lines) + '\n')
    # Match Arcanum.sh. The full selection stays in the header for updates.
    folder = key if len(key) <= FAT_NAME_LIMIT else '@' + hashlib.sha256(key.encode('ascii')).hexdigest()
    print(f'UAP + {key}; saves: gamedata/modules/Arcanum/Rules/{folder}/SaveCE')


if __name__ == '__main__':
    main()
