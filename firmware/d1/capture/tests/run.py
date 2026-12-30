#!/usr/bin/env python3
"""Compile and execute native assertions, storing logs/artifacts only in evidence."""
import argparse
import json
import os
from pathlib import Path
import resource
import shlex
import subprocess
import sys


def run(cmd, log, env):
    with log.open('a') as out:
        print('+', shlex.join(map(str, cmd)), file=out, flush=True)
        rc = subprocess.run(cmd, stdout=out, stderr=subprocess.STDOUT, env=env).returncode
        print(f'rc={rc}', file=out)
    return rc


def verify_jsonl(log):
    lines = log.read_text().splitlines()
    start = lines.index('rc=0') + 2
    frames = [json.loads(line) for line in lines[start:-1]]
    assert frames[0] == {'kind': 'log', 'code': 'BOOT',
                         'data': {'identity': 'D1 SERVO_CAPTURE PASSIVE V1'}}
    ids, observed = set(), set()
    for frame in frames:
        assert isinstance(frame['data'], (dict, type(None)))
        if frame['kind'] == 'log':
            assert set(frame) == {'kind', 'code', 'data'}
            assert frame['code'] in ('BOOT', 'NC_EVENT')
            continue
        assert frame['kind'] == 'response'
        assert set(frame) == {'kind', 'req_id', 'status', 'code', 'data'}
        assert frame['status'] in ('OK', 'ERR', 'BUSY')
        req_id, data = frame['req_id'], frame['data']
        if req_id is not None:
            assert 0 < req_id <= 4294967295 and req_id not in ids
            ids.add(req_id)
        if data and 'quality' in data:
            if frame['status'] == 'OK':
                assert data['quality'] == 'OBSERVED' and data['rejected'] == 0
                assert data['samples'] >= 2 and data['stats']
                observed.add(req_id)
            else:
                assert data['stats'] is None and data['rejected'] > 0
    assert observed == {8, 11, 12}
    with log.open('a') as out:
        print(f'JSONL: {len(frames)} trames valides; captures observées {sorted(observed)}', file=out)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('evidence', type=Path)
    args = p.parse_args()
    root = Path(__file__).resolve().parents[1]
    dest = args.evidence.resolve()
    dest.mkdir(parents=True, exist_ok=True)
    tmp = dest / 'tmp'
    tmp.mkdir(exist_ok=True)
    env = dict(os.environ, TMPDIR=str(tmp), UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    flags = ['-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-UNDEBUG',
             '-fsanitize=undefined', '-fno-sanitize-recover=all', '-I', root / 'include']
    jobs = [
        ('window', [root / 'src/window.cpp', root / 'tests/window_test.cpp']),
        ('console', [root / 'src/console.cpp', root / 'tests/console_test.cpp']),
        ('adapter', ['-DRC_D1_SERVO_CAPTURE=1', '-I', root / 'tests/host',
                     root / 'src/main.cpp', root / 'src/window.cpp', root / 'src/console.cpp',
                     root / 'tests/adapter_test.cpp']),
    ]
    failed = False
    for name, sources in jobs:
        log = dest / f'{name}.log'
        log.write_text('')
        exe = dest / name
        build = run([os.environ.get('CXX', 'c++'), *flags, *sources, '-o', exe], log, env)
        status = run([exe], log, env) if build == 0 else None
        if name == 'adapter' and status == 0:
            verify_jsonl(log)
        print(f'{name}: compilation={build}, exécution={status} ({log})')
        failed |= build != 0 or status != 0
    return int(failed)


if __name__ == '__main__':
    sys.exit(main())
