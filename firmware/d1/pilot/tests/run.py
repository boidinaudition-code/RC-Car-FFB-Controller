#!/usr/bin/env python3
"""Compile puis exécute l'oracle direction Linux, avec assertions et UBSan fatal."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import sys


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out', required=True, type=Path, help='répertoire artefacts hors sources')
    p.add_argument('--header', type=Path, help='archive RED (défaut : en-tête courant)')
    p.add_argument('--oracle', type=Path, help='source archivée de l’oracle (défaut : test courant)')
    opts = p.parse_args()
    root = Path(__file__).resolve().parents[4]
    out = opts.out.resolve()
    if out == root or root in out.parents:
        p.error('--out doit être hors de l’export source')
    out.mkdir(parents=True, exist_ok=True)
    tests = Path(__file__).resolve().parent
    base = root / 'components'
    command = [os.environ.get('CXX', 'c++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
               '-UNDEBUG', '-g', '-O2', '-fsanitize=undefined', '-fno-sanitize-recover=all']
    for directory in (opts.header or tests.parent / 'include', root / 'firmware/car/main',
                      *(base / part / 'include' for part in ('contracts', 'settings', 'radio', 'wire', 'safety'))):
        command.extend(('-I', str(directory.resolve())))
    exe = out / 'steering_test'
    command.extend(str(path) for path in ((opts.oracle or tests / 'steering_test.cpp').resolve(), base / 'radio/session.cpp',
                                          base / 'wire/codec.cpp', base / 'safety/safety.cpp'))
    command.extend(('-o', str(exe)))
    env = dict(os.environ, TMPDIR=str(out))
    for argv in (command, [str(exe)]):
        print(shlex.join(argv), flush=True)
        status = subprocess.run(argv, cwd=out, env=env, check=False).returncode
        print(f'rc={status}', flush=True)
        if status:
            return 128 - status if status < 0 else status
    return 0


if __name__ == '__main__':
    sys.exit(main())
