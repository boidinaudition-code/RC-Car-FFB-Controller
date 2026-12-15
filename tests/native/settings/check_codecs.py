import json
from pathlib import Path
import subprocess
import sys
root = Path(__file__).resolve().parents[2]
cases = json.loads((root / 'fixtures/calibration/v1.json').read_text())['records']
for case in cases:
    result = subprocess.check_output([sys.argv[1], str(case['kind']), case['hex']], text=True).strip()
    assert (result == 'accept') == case['expected_structural_accept'], case
print(f'{len(cases)} calibration fixtures: decode + exact re-encode PASS')
ordinary = json.loads((root / 'fixtures/contracts/ordinary-v2.json').read_text())
assert subprocess.check_output([sys.argv[1], '0', ordinary['record_hex']], text=True).strip() == 'accept'
print('ordinary V2 independent golden fixture: exact decode/encode PASS')
if len(sys.argv) > 2:
    for case in cases:
        if case['expected_structural_accept']:
            subprocess.run([sys.argv[2], str(case['kind']), case['hex']], check=True)
