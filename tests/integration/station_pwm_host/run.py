#!/usr/bin/env python3
"""Teste la direction G29/D1 sous Linux avec quatre couples d'adaptateurs simulés."""

from concurrent.futures import ThreadPoolExecutor
from itertools import product
from pathlib import Path
import argparse
import os
import re
import resource
import shlex
import shutil
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="journaux et objets hors des sources")
    parser.add_argument("--jobs", type=int, default=1, help="compilations simultanées")
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    root = here.parents[2]
    out = args.out.resolve()
    if sys.platform != "linux" or args.jobs < 1 or out == root or root in out.parents:
        parser.error("Linux, --jobs positif et --out hors des sources requis")
    out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="direction-", dir=out))
    print("Journaux", work, flush=True)
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    env = dict(os.environ, TMPDIR=str(work), UBSAN_OPTIONS="halt_on_error=1")
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    sanitizer = ["-fsanitize=undefined", "-fno-sanitize-recover=all"]

    def run(argv, log):
        with (work / log).open("w", encoding="utf-8") as f:
            print(shlex.join(argv), file=f, flush=True)
            result = subprocess.run(argv, cwd=work, env=env, stdout=f, stderr=subprocess.STDOUT,
                                    timeout=180, check=False)
            print("rc", result.returncode, file=f)
        if result.returncode:
            print("Échec", work / log, flush=True)
        return result.returncode == 0

    # Les deux adaptateurs pilotes incluent des fichiers depuis le harnais.
    # Placer leurs copies dans un dossier vide et résoudre ces inclusions via -I.
    firmware = root / "firmware"
    car = firmware / "car"
    components = root / "components"
    generated = work / "generated"
    generated.mkdir()
    original = firmware / "d1/include/d1_link.hpp"
    copy = generated / original.name
    shutil.copyfile(original, copy)
    if original.read_bytes() != copy.read_bytes():
        raise RuntimeError("Copie d1_link.hpp différente de l'original")
    sdk = work / "sdk"
    for h in ("esp_task_wdt.h", "esp_log.h", "driver/gpio.h", "driver/uart.h", "freertos/FreeRTOS.h",
              "freertos/semphr.h", "freertos/task.h", "freertos/queue.h", "nvs_flash.h", "nvs.h"):
        path = sdk / h
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('#include "test_sdk.hpp"\n', encoding="ascii")

    include = [here, firmware / "station-s3/main", car / "main", car / "components/imu/include",
               root / "tests/integration/station", root / "tests/native/radio/sdk_mock", sdk, generated]
    include.extend(components / c / "include" for c in (
        "contracts", "settings", "radio", "wire", "safety", "g29_input", "usb_transport", "station_core", "ffb_model"))
    flags = ["-std=c++17", "-O3", "-DNDEBUG", "-DRC_PROTOTYPE=1", "-DRC_FFB_PREFLIGHT=1",
             "-Wall", "-Wextra", "-Werror", "-pedantic", "-UNDEBUG", "-ffunction-sections",
             "-fdata-sections", "-H", *sanitizer, *(f"-I{p}" for p in include)]
    common = [here / "scenario.cpp", components / "station_core/src/station_core.cpp",
              components / "radio/session.cpp", components / "wire/codec.cpp",
              components / "safety/safety.cpp", car / "components/imu/imu.cpp"]
    objects = {p.stem: p for p in common}
    # Le préfixe ../../../firmware des candidats ne peut pas remonter hors de work.
    staging = work / "staging/tests/integration/station_pwm_host"
    staging.mkdir(parents=True)
    for side, pilot in (("station", "station-pilot"), ("vehicle", "d1/pilot")):
        filename = side + "_side.cpp"
        objects[side] = here / filename
        candidate = staging / filename
        shutil.copyfile(firmware / pilot / "tests" / filename, candidate)
        objects[side + "_pilot"] = candidate

    def compile_unit(item):
        name, path = item
        return run([*compiler, *flags, "-c", str(path), "-o", name + ".o"], name + ".build.log")

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        if not all(pool.map(compile_unit, objects.items())):
            return 2

    cases = re.findall(r"COMMAND station_pwm_host (\w+)\)", (here / "CMakeLists.txt").read_text())
    if not cases or len(cases) != len(set(cases)):
        raise RuntimeError("Liste de tests CMake vide ou ambiguë")
    passed = 0
    for station, vehicle in product(("station", "station_pilot"), ("vehicle", "vehicle_pilot")):
        name = f"{station}--{vehicle}"
        inputs = [p.stem + ".o" for p in common] + [station + ".o", vehicle + ".o"]
        if not run([*compiler, *inputs, "-Wl,--gc-sections", *sanitizer, "-o", name], name + ".link.log"):
            return 2
        for case in cases:
            ok = run([str(work / name), case], name + "." + case + ".log")
            passed += int(ok)
            print(name, case, "OK" if ok else "ÉCHEC", flush=True)
    total = 4 * len(cases)
    print(f"{passed}/{total} scénarios Linux. Aucun signal physique produit.")
    return int(passed != total)


if __name__ == "__main__":
    sys.exit(main())
