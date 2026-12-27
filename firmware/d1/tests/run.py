"""Run the bench tests using a native C++17 compiler. No serial / RF / GPIO."""
import argparse
import os
from pathlib import Path
import secrets
import subprocess as sp
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--sanitize', action='store_true', help='Enable UBSan')
args = parser.parse_args()
flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-fno-exceptions', '-Iinclude', '-O2']
if args.sanitize:
    flags += ['-fsanitize=undefined', '-fno-sanitize-recover=all']
implementation = ['src/codec.cpp', 'src/session.cpp', 'src/safety.cpp']


def synthetic_header(tmp):
    # Native only: no board identifiers, private/ directory or SDK includes.
    def array(data):
        return '{' + ','.join(map(str, data)) + '}'
    parts = [array(bytes([2, i]) + secrets.token_bytes(4)) for i in (1, 2)]
    parts += ['6', array(secrets.token_bytes(16)), array(secrets.token_bytes(16)), 'true']
    (Path(tmp) / 'rc_pairing_local.hpp').write_text('{' + ','.join(parts) + '}\n', encoding='ascii')


with tempfile.TemporaryDirectory() as tmp:
    tests = {p.stem: p for p in sorted((root / 'tests').glob('test_*.cpp'))}
    required = {'test_controller', 'test_imu', 'test_link', 'test_radio', 'test_radio_loop', 'test_serial'}
    if not required <= tests.keys():
        raise SystemExit('Missing native suite')
    synthetic_header(tmp)
    tests['test_serial_radio'] = tests['test_serial']  # Same timing/FIFO matrix in both sketches.
    for name, test in tests.items():
        exe = Path(tmp) / (name + ('.exe' if os.name == 'nt' else ''))
        host = ['-Itests/host'] if test.stem in ('test_serial', 'test_radio_loop') else []
        if name in ('test_radio_loop', 'test_serial_radio'):
            host += ['-DRC_D1_RADIO=1', '-Itests/host/nonos', '-I' + tmp]
        sp.run([os.environ.get('CXX', 'g++'), *flags, *host,
                test, *implementation, '-o', exe],
               cwd=root, check=True, timeout=90)
        sp.run([exe], cwd=root, check=True, timeout=10)
        if name == 'test_radio_loop':
            sp.run([exe, '--no-imu'], cwd=root, check=True, timeout=10)
    sp.run([sys.executable, '-B', 'tests/test_image.py'], cwd=root, check=True, timeout=30)
    print(f'{len(tests)} native suites OK (synthetic transport and sensor) + image checks')
