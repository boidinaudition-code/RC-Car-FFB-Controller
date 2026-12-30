#!/usr/bin/env python3
"""Régressions Linux des bancs D1 et de la direction, sans carte ni appairage."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    root = Path(__file__).resolve().parents[3]
    fw = root / 'firmware'
    d1 = fw / 'd1'
    with tempfile.TemporaryDirectory(prefix='rustler-d1-') as base:
        out = Path(base)
        for script, args in (
            (d1 / 'pwm/tests/run.py', []),
            (d1 / 'stop/tests/run.py', [out / 'stop']),
            (d1 / 'uartdiag/tests/run.py', [out]),
            (d1 / 'servo/tests/run.py', [out]),
            (d1 / 'capture/tests/run.py', [out / 'capture']),
            (d1 / 'pilot/tests/run.py', ['--out', out / 'pilot']),
            (fw / 'station-pilot/tests/run.py', ['--out', out / 'station']),
            (Path(__file__).with_name('run.py').resolve(), ['--out', out / 'combined', '--jobs', '2']),
        ):
            print('===', script.relative_to(root), flush=True)
            result = subprocess.run([sys.executable, '-B', script, *args], cwd=root)
            if result.returncode:
                for log in sorted(out.rglob('*.log')):
                    if any(line.startswith(('rc=', 'rc ')) and not line.endswith(('=0', ' 0'))
                           for line in log.read_text(errors='replace').splitlines()):
                        print(log.name, log.read_text(errors='replace')[-2500:])
                return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
