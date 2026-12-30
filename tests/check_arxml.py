"""Optional independent R25-11 reader. Requires autosar-data 0.18.1."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

import autosar_data as autosar

ROOT = Path(__file__).resolve().parents[1]


def check(file):
    model = autosar.AutosarModel()
    parsed, warnings = model.load_file(str(file), True)
    if parsed.version != autosar.AutosarVersion.AUTOSAR_00054 or warnings or model.check_references():
        raise ValueError(f'{file}: wrong release, parser warnings or dangling references')
    with tempfile.TemporaryDirectory() as temp:
        saved = Path(temp)/'resaved.arxml'
        saved.write_text(parsed.serialize(), encoding='utf-8')

        def load(path, name):
            output = Path(temp)/(name+'.amw.json')
            subprocess.run([ROOT/'amw', 'import-arxml', '--input', path, '--output', output],
                           cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
            return json.loads(output.read_text(encoding='utf-8'))

        if load(file.resolve(), 'original') != load(saved, 'independent'):
            raise ValueError(f'{file}: independent roundtrip changed the project')
    print(file, parsed.version, 'OK')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('files', nargs='+', type=Path)
    for path in parser.parse_args().files:
        check(path)
