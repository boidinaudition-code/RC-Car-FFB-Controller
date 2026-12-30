#!/usr/bin/env python3
"""Compile le vrai main.cpp contre les doubles, jamais dans l'arbre source."""
import os
from pathlib import Path
import resource
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
SOURCE = HERE.parent / 'src' / 'main.cpp'
PROFILE = 'RC_D1_UART_DIAG=3'
ARCH = 'ESP8266'
BOARD = 'ARDUINO_ESP8266_WEMOS_D1MINIPRO'
CPU = 'F_CPU=80000000L'
REQUIRED = (PROFILE, ARCH, BOARD, CPU)
INCOMPATIBLE = (
    'RC_D1_PWM_STOP', 'RC_D1_BENCH', 'RC_D1_RADIO', 'RC_D1_PWM_SCOPE',
    'RC_D1_LOOPBACK', 'RC_SCOPE_PIN', 'RC_D1_SERVO_BENCH', 'RC_D1_SERVO_CAPTURE',
    'RC_D1_PILOT_PREVIEW', 'DEBUG_ESP_PORT', 'DEBUG_ESP_CORE',
    'DEBUG_ESP_WIFI', 'GDBSTUB_ENABLED', 'GDBSTUB_BREAK_ON_INIT',
)
SDK_DIAGNOSTICS = (
    'DEBUG_ESP_HWDT', 'DEBUG_ESP_HWDT_NOEXTRA4K',
    'DEBUG_ESP_MMU', 'DEV_DEBUG_PRINT', 'DEBUG_ESP_OOM',
    'UMM_POISON', 'UMM_POISON_CHECK', 'UMM_POISON_CHECK_LITE', 'UMM_INTEGRITY_CHECK',
    'DEBUG_WPA2_EAP_PATCH',
)
PROFILE_ERROR = 'error: #error UARTDIAG: use only the isolated uart_diag_v3_d1 profile'
CPU_ERROR = 'error: #error UARTDIAG: requires an 80 MHz CPU'
CORE_ERROR = 'error: #error UARTDIAG: requires Arduino ESP8266 3.1.2'
PINS_ERROR = 'error: static assertion failed: UARTDIAG: D1 Mini Pro pin mapping required'


def main():
    if len(sys.argv) != 2:
        sys.exit('Usage : python3 -B uartdiag/tests/run.py <travail-absolu-existant-hors-sources>')
    work = Path(sys.argv[1])
    if not work.is_absolute() or not work.is_dir():
        sys.exit('Le répertoire de travail doit être absolu et exister.')
    work = work.resolve()
    root = next((p for p in HERE.parents if (p / 'AGENTS.md').is_file()), HERE.parent)
    if work.is_relative_to(root):
        sys.exit('Le répertoire de travail doit être hors des sources.')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    build = Path(tempfile.mkdtemp(prefix='uartdiag-', dir=work))
    env = dict(os.environ, TMPDIR=str(build), LC_ALL='C')
    print(f'Travail : {build} ; RLIMIT_CORE=0', flush=True)
    base = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
            '-UNDEBUG', '-fsanitize=undefined', '-fno-sanitize-recover=all',
            '-I', str(HERE / 'sdk')]

    def compile_with(defines, *args, **kwargs):
        return subprocess.run(base + ['-D' + d for d in defines] + list(args),
                              cwd=build, env=env, **kwargs)

    executable = str(build / 'uartdiag-tests')
    compiled = compile_with(REQUIRED, str(SOURCE), str(HERE / 'test.cpp'),
                            '-Wl,--wrap=snprintf', '-o', executable)
    if compiled.returncode:
        print('Compilation fonctionnelle : ÉCHEC', flush=True)
        return 2
    print('Compilation fonctionnelle : OK', flush=True)
    functional = subprocess.run([executable], cwd=build, env=env, timeout=15).returncode

    rejects = [(flag, tuple(d for d in REQUIRED if d != flag),
                CPU_ERROR if flag == CPU else PROFILE_ERROR) for flag in REQUIRED]
    rejects += [(flag, REQUIRED + (flag,), PROFILE_ERROR) for flag in INCOMPATIBLE]
    rejects += [('SIM_WRONG_CORE', REQUIRED + ('SIM_WRONG_CORE',), CORE_ERROR),
                ('SIM_WRONG_PINS', REQUIRED + ('SIM_WRONG_PINS',), PINS_ERROR),
                ('SIM_WRONG_RX', REQUIRED + ('SIM_WRONG_RX',), PINS_ERROR),
                ('SIM_WRONG_NUM_PINS', REQUIRED + ('SIM_WRONG_NUM_PINS',), PINS_ERROR)]
    rejects += [(bad, tuple(d for d in REQUIRED if d != nominal) + (bad,), expected)
                for bad, nominal, expected in (('RC_D1_UART_DIAG=0', PROFILE, PROFILE_ERROR),
                                               ('RC_D1_UART_DIAG=1', PROFILE, PROFILE_ERROR),
                                               ('RC_D1_UART_DIAG=2', PROFILE, PROFILE_ERROR),
                                               ('F_CPU=160000000L', CPU, CPU_ERROR))]
    rejects += [(flag, REQUIRED + (flag,), PROFILE_ERROR) for flag in
                ('DEBUG_SERIAL=Serial', *(f'{name}={value}' for name in SDK_DIAGNOSTICS for value in (1, 0)))]
    passed = 0
    for label, defines, expected in rejects:
        result = compile_with(defines, '-fsyntax-only', str(SOURCE), capture_output=True, text=True)
        if result.returncode == 1 and any(line.endswith(': ' + expected) for line in result.stderr.splitlines()):
            passed += 1
        else:
            print(f'REFUS MANQUANT ({label}): rc={result.returncode} ; attendu : {expected}\n{result.stderr}')
    print(f'Configurations interdites : {passed}/{len(rejects)} refusées ; '
          f'{len(rejects) - passed} échecs.')
    return int(functional != 0 or passed != len(rejects))


if __name__ == '__main__':
    sys.exit(main())
