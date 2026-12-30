"""Exercise the PWM profiles against a deterministic GPIO/timer/UART model."""
import os
from pathlib import Path
import subprocess as sp
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CXX = [os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror',
       '-pedantic', '-fno-exceptions', '-O2', '-fsanitize=undefined',
       '-fno-sanitize-recover=all', '-Itests/host', '-Iinclude']
CASES = ('ref low top wrap idle open early queued txfull overrun error bounce pending '
         'rx-backlog rx-deadline rx-wrap rx-fresh '
         'extra stale double raw stop level rx-active rx-error-active no-irq stall '
         'late-irq early-irq late-loop').split()
LOOP_CASES = ('rx-empty-race rx-race-crlf rx-race-first rx-race-middle rx-race-fresh rx-race-first-stale '
              'rx-race-lf-stale rx-race-invalid rx-race-extra rx-race-extra-limit '
              'rx-race-error rx-race-overrun rx-race-stop '
              'rx-boundary-extra rx-boundary-error rx-boundary-overrun rx-boundary-stop rx-boundary-stale '
              'rx-first-fifo rx-first-fifo-final rx-first-buffer rx-first-sw-overrun rx-first-sw-error '
              'rx-first-raw-frame rx-first-raw-overrun rx-first-stale '
              'rx-age-accept rx-age-reserve rx-age-cross rx-age-after-ccount rx-age-before-gpos '
              'ref fall-lag low top wrap cycle-wrap idle idle-high high pending d7-output '
              'd6-input esc esc-only stop stop-level rx-stale rx-overrun rx-error double raw '
              'missing-rise missing-fall order extra min-width max-width short long '
              'period period-short first-cause timer-early timer-late '
              'pulse-overdue rise-late burst-timeout').split() + [
    f'rise-guard-{fault}-{front}' for front in range(2, 6)
    for fault in ('raw-frame', 'raw-parity', 'raw-break', 'raw-timeout', 'raw-overrun',
                  'sw-error', 'sw-overrun', 'buffer', 'fifo', 'fifo-final', 'stop', 'd7-edge', 'd7-mode')
]
SCOPE = '-DRC_D1_PWM_SCOPE=1'
D6 = '-DRC_SCOPE_PIN=12'
LOOP = '-DRC_D1_LOOPBACK=1'


def run(*args):
    sp.run(args, cwd=ROOT, check=True)


def rejects(flags):
    result = sp.run([*CXX, *flags, '-fsyntax-only', 'src/main.cpp'],
                    cwd=ROOT, capture_output=True, text=True)
    return result.returncode != 0 and 'PWM requires' in result.stderr


with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / ('check.exe' if os.name == 'nt' else 'check')
    run(*CXX, 'tests/test_permit.cpp', '-o', exe)
    run(exe)
    run(*CXX, 'tests/test_pulses.cpp', 'src/pulses.cpp', '-o', exe)
    run(exe)
    print('Dual-lane timer model OK', flush=True)
    for pin in (12, 13):
        run(*CXX, SCOPE, f'-DRC_SCOPE_PIN={pin}', 'tests/test_scope.cpp',
            'src/pulses.cpp', 'src/main.cpp', '-o', exe)
        for case in CASES:
            run(exe, case)
        print(f'GPIO{pin}: {len(CASES)} scope scenarios OK', flush=True)
    invalid = [(D6,), (SCOPE,), (SCOPE, '-DRC_SCOPE_PIN=14'),
               (SCOPE, D6, '-DRC_D1_BENCH=1'), (SCOPE, D6, '-DRC_D1_RADIO=1')]
    for flags in invalid:
        if not rejects(flags):
            raise SystemExit(f'Bad profile guard: {flags}')
    print(f'{len(invalid)} forbidden configurations rejected', flush=True)

    invalid_loop = [(SCOPE, '-DRC_SCOPE_PIN=13', LOOP), (SCOPE, D6, '-DRC_D1_LOOPBACK=0')]
    bad_guards = [flags for flags in invalid_loop if not rejects(flags)]
    for flags in bad_guards:
        print(f'Bad loopback profile guard: {flags}', flush=True)
    run(*CXX, SCOPE, D6, LOOP, 'tests/test_loop.cpp', 'src/pulses.cpp', 'src/main.cpp', '-o', exe)
    for case in LOOP_CASES:
        run(exe, case)
    print(f'GPIO12/13: {len(LOOP_CASES)} loopback scenarios OK', flush=True)
    if bad_guards:
        raise SystemExit(1)
    print(f'{len(invalid_loop)} forbidden loopback configurations rejected')
