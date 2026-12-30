#!/usr/bin/env python3
"""Compile avec UBSan bloquant et assertions; n'écrit que dans E."""
import argparse
import os
from pathlib import Path
import resource
import shlex
import subprocess
import sys

p = argparse.ArgumentParser()
p.add_argument('evidence', type=Path)
p.add_argument('--snapshot', type=Path, default=Path(__file__).resolve().parents[1])
p.add_argument('--name', default='green')
a = p.parse_args()
if not a.name.isascii() or not a.name.isalnum():
    p.error('le nom doit être ASCII alphanumérique')
source = a.snapshot.resolve()
e = a.evidence.resolve(strict=True)
if e == source or source in e.parents:
    p.error('le répertoire de résultats doit être hors des sources')
resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
exe = e / ('servo-' + a.name)
cmd = [os.environ.get('CXX', 'g++'), '-std=c++17', '-DSERVO_BENCH_HOST_SIMULATION=1',
       '-Wall', '-Wextra', '-Werror', '-pedantic', '-UNDEBUG', '-g', '-O1',
       '-fsanitize=undefined', '-fno-sanitize-recover=all',
       '-I', str(source / 'include'), str(source / 'tests/test.cpp'), '-o', str(exe)]
with (e / (a.name + '.log')).open('w') as log:
    def run(argv):
        print(shlex.join(argv), file=log, flush=True)
        n = subprocess.run(argv, stdout=log, stderr=subprocess.STDOUT).returncode
        print(f'rc={n}', file=log, flush=True)
        return n
    rc = run(cmd)
    if rc == 0:
        rc = run([str(exe)])
print((e / (a.name + '.log')).read_text(), end='')
sys.exit(rc if rc >= 0 else 128 - rc)
