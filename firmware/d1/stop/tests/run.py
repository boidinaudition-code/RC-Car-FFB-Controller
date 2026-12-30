#!/usr/bin/env python3
"""Compile le profil réel avec des doublures de périphériques, sous Linux."""
import argparse
import os
from pathlib import Path
import resource
import shlex
import subprocess
import sys
import tempfile

CASES = """
between high full boot-rx boot-fifo boot-nc transient no-echo early-stop late-stop
no-release bounce coalesced post-edge post-close stuck-stop uart-extra uart-raw uart-sw
uart-fifo syntax readfail old partial stale reserve just-fresh pause-clock pause-write
concurrent concurrent-late pending-rise late-rise bad-width bad-echo-time timer-lost
timer-late timer-concurrent timer-pending mode irq-mode saturated-tx saturated-rx
saturated-echo final-pending final-race final-d7-glitch observation-gap wrap wrap-micros
radio tx-fail idle-limit ready-fence lf-extra final-uart first-stop-race first-uart-race
rise-late-fifo rise-echo-pending reopen timer-mode
echo-immediate echo-before-cut echo-pending-high
boot-linked-pullup boot-unlinked-pullup boot-open-pullup boot-nc-during-output boot-d7-after-arm
deadline-before deadline-after deadline-before-wrap deadline-after-wrap deadline-arming deadline-last-valid
deadline-arming-wrap deadline-ready
release-limit observation-limit last-valid-release
sticky-error sticky-overrun raw-control raw-snapshot-stop prior-error prior-overrun frame-during-rise
fifo-during-rise nc-only boot-stop-uart
boot-uart-v2 boot-uart-v3 boot-uart-fifo-only boot-uart-break-only
passive-O0 passive-O2 passive-O4 passive-O6 passive-C0 passive-C2 passive-C4 passive-C6
""".split()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("work", type=Path, help="répertoire de preuves/build hors sources")
    args = p.parse_args()
    root = Path(__file__).resolve().parents[1]
    work = args.work.resolve()
    source = root.parents[2] if root.parent.name == "d1" and root.parent.parent.name == "firmware" else root
    if sys.platform != "linux" or source in (work, *work.parents):
        p.error("Linux et répertoire hors du profil requis")
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    work.mkdir(parents=True, exist_ok=True)
    failed = []
    with tempfile.TemporaryDirectory(prefix="native-", dir=work) as tmp:
        exe = Path(tmp) / "stop-test"
        env = dict(os.environ, TMPDIR=tmp, UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
        build = ["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-UNDEBUG",
                 "-fsanitize=undefined", "-fno-sanitize-recover=all", "-DRC_D1_PWM_STOP=1",
                 "-DARDUINO_ESP8266_WEMOS_D1MINIPRO=1", "-DESP8266=1", "-I", str(root / "tests/host"),
                 str(root / "src/main.cpp"), str(root / "tests/test.cpp"), "-o", str(exe)]
        print("RLIMIT_CORE=0 TMPDIR=" + tmp, flush=True)
        print(shlex.join(build), flush=True)
        code = subprocess.run(build, cwd=tmp, env=env, check=False).returncode
        print(f"compile status={code}", flush=True)
        if code:
            return 2
        for case in CASES:
            cmd = [str(exe), case]
            print(shlex.join(cmd), flush=True)
            code = subprocess.run(cmd, cwd=tmp, env=env, check=False, timeout=10).returncode
            print(f"{case}: status={code}", flush=True)
            if code:
                failed.append(case)
    print(f"{len(CASES) - len(failed)}/{len(CASES)} assertions de scénarios OK; échecs: {', '.join(failed) or 'aucun'}")
    return int(bool(failed))


if __name__ == "__main__":
    sys.exit(main())
