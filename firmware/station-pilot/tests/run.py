#!/usr/bin/env python3
"""Compile and execute the isolated Linux intent oracles; all outputs go to --out."""

import argparse
import os
from pathlib import Path
import resource
import shlex
import subprocess
import sys


CASES = ("cap", "hid_loss", "veto", "lot", "hold_and_credit", "recovery", "hold_cache",
         "hold_health_witness", "hold_health_stagger", "hold_health_cache", "hold_health_loss", "hold_health_ack")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("cases", nargs="*")
    args = parser.parse_args()
    if sys.platform != "linux" or any(case not in CASES for case in args.cases):
        parser.error("Linux required; cases: " + ", ".join(CASES))
    source = Path(__file__).resolve().parents[3]
    pilot = source / "firmware" / "station-pilot"
    out = args.out.resolve()
    if out == source or source in out.parents:
        parser.error("--out doit être hors de l'arbre source")
    out.mkdir(parents=True, exist_ok=True)
    temp = out / "tmp"
    temp.mkdir(exist_ok=True)
    env = {**os.environ, "TMPDIR": str(temp)}
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    exe = out / "intent_gate_test"
    includes = [pilot / "include", source / "firmware" / "station-s3" / "main"]
    includes += [source / "components" / name / "include" for name in (
        "contracts", "g29_input", "radio", "safety", "usb_transport", "wire")]
    compile_cmd = [*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17", "-O2", "-g",
                   "-Wall", "-Wextra", "-Werror", "-pedantic", "-UNDEBUG", "-fsanitize=undefined",
                   "-fno-sanitize-recover=all", *(f"-I{p}" for p in includes),
                   str(pilot / "tests" / "intent_gate_test.cpp"),
                   str(source / "components" / "safety" / "safety.cpp"), "-o", str(exe)]
    with (out / "results.log").open("w", encoding="utf-8") as log:
        def run(cmd):
            header = "+ " + shlex.join(cmd)
            print(header, flush=True)
            print(header, file=log, flush=True)
            r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env, cwd=out)
            print(r.stdout, end="")
            print(r.stdout, end="", file=log)
            print(f"rc={r.returncode}", file=log, flush=True)
            return r.returncode

        if run(compile_cmd) != 0:
            return 2
        results = [run([str(exe), case]) for case in (args.cases or CASES)]
        return int(any(results))


if __name__ == "__main__":
    sys.exit(main())
