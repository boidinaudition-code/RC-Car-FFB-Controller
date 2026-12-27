"""DEV-18 : dialogue natif S3 ↔ D1. Aucune découverte de dépôt ni de SDK."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import resource
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
SAN = ['-fsanitize=undefined', '-fno-sanitize-recover=all']


def stage(roots, tmp, env):
    header, *files = (HERE / 'manifest.sha256').read_text('ascii').splitlines()
    if not re.fullmatch(r'# base-station [a-f0-9]{40}', header):
        raise SystemExit('Base station absente du manifeste')
    base = header.split()[-1]
    for side, path in roots.items():
        if not path or not Path(path).is_dir():
            raise SystemExit(f'Erreur de chemin {side}: {path!r}')
        roots[side] = Path(path).resolve(strict=True)
    git = roots['station'] / '.git'
    if git.exists() or git.is_symlink():
        head = sp.check_output(['git', '--no-optional-locks', f'--git-dir={git}',
                                'rev-parse', '--verify', 'HEAD'], env=env, text=True, timeout=5)
        if head.strip() != base:
            raise SystemExit(f'HEAD station différent de la base {base}')

    # Compiler ces octets seuls : pas de relecture, d’en-tête voisin ni de private/.
    counts = dict.fromkeys(roots, 0)
    for row in files:
        digest, name = row.split('  ')
        side, rel = name.split('/', 1)
        if side not in roots or Path(rel).is_absolute() or '..' in Path(rel).parts:
            raise SystemExit(f'Chemin hors manifeste: {name}')
        src, dst = roots[side] / rel, tmp / name
        if not src.is_file() or src.resolve() != src or dst.exists():
            raise SystemExit(f'Fichier absent, lié ou répété: {name}')
        data = src.read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise SystemExit(f'Écart SHA-256: {name}')
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        counts[side] += 1
    if not all(counts.values()):
        raise SystemExit('Lot vide')
    print(f"Base S3 {base} ({'HEAD' if git.exists() else 'export'}), SHA-256 OK: {counts}", flush=True)


def build(tmp, env):
    # Même façade que tests/integration/station/CMakeLists.txt, sans NVS.
    for name in ('esp_task_wdt.h esp_log.h sdkconfig.h driver/gpio.h driver/uart.h '
                 'freertos/FreeRTOS.h freertos/semphr.h freertos/task.h freertos/queue.h').split():
        stub = tmp / 'sdk' / name
        stub.parent.mkdir(parents=True, exist_ok=True)
        stub.write_text('#include "test_sdk.hpp"\n', encoding='ascii')
    # Vecteur public et factice de d1/tests/test_link.cpp, réservé à l’hôte.
    (tmp / 'sdk/rc_pairing_local.hpp').write_text('{{2,0,0,0,0,1},{2,0,0,0,0,2},1,{1},{2},true}\n')
    flags = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic', '-UNDEBUG', *SAN]
    options = {
        'station': ['-DRC_PROTOTYPE=1', '-DRC_FFB_PREFLIGHT=1', '-DRC_D1_RADIO_BENCH=1',
                    '-Ifirmware/station-s3/main', '-Itests/integration/station', '-Itests/native/radio/sdk_mock',
                    *[f'-I{d}' for d in sorted((tmp / 'station/components').glob('*/include'))]],
        'd1': ['-DRC_D1_BENCH=1', '-DRC_D1_RADIO=1', '-DARDUINO_ESP8266_WEMOS_D1MINIPRO=1',
               '-I.', '-Iinclude', '-Itests/host', '-Itests/host/nonos'],
    }
    objects = []
    for side, extra in options.items():  # G++ séquentiel ; deux espaces de noms et deux jeux d'objets.
        cwd = tmp / side
        # Le sketch est inclus dans d1.cpp pour observer ses sorties après loop().
        sources = sorted(p for p in cwd.rglob('*.cpp') if p != tmp / 'd1/src/main.cpp')
        sp.run([*flags, '-I../sdk', f'-Drc={side}_rc', *extra, '-c', HERE / f'{side}.cpp', *sources],
               cwd=cwd, env=env, timeout=75, check=True)
        objects.extend(sorted(cwd.glob('*.o')))
    sp.run(['g++', *SAN, *objects, '-o', 'bench'], cwd=tmp, env=env, timeout=15, check=True)
    # Un démarrage à froid par scénario : les deux firmwares ont des statiques.
    for args in ([], ['--cyd-ok'], ['--no-cyd'], ['--cyd-fault'], ['--ack-stall'], ['--tx-error']):
        sp.run(['./bench', *args], cwd=tmp, env=env, timeout=10, check=True)
    print('PASS S3 ↔ D1 : dialogue natif et indépendance de RCCHK1')


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument('--station', required=True)
    parser.add_argument('--d1', required=True)
    args = parser.parse_args()
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR') or HERE, prefix='.native-') as name:
        env = {'PATH': os.environ['PATH'], 'TMPDIR': name, 'LC_ALL': 'C'}
        stage(vars(args), Path(name), env)
        print('C++17 / UBSan, compilation série', flush=True)
        build(Path(name), env)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, sp.SubprocessError) as error:
        raise SystemExit(f'Échec interop: {error}')
