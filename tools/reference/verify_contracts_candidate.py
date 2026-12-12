#!/usr/bin/env python3
"""Suites hôte S0, sans téléchargement, SDK, flash, radio ni matériel.
Depuis n'importe quel cwd : python3 tools/reference/verify_contracts_candidate.py
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
ROOT=Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser()
p.add_argument('--build-dir',default='build/native-dev02')
p.add_argument('--report',default='build/dev02-host-results.json')
a=p.parse_args()
results=[]
def run(command):
    r=subprocess.run(command,cwd=ROOT,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    results.append(dict(command=command,exit_code=r.returncode,output=r.stdout))
    print(('PASS' if r.returncode==0 else 'FAIL')+' '+' '.join(command),flush=True)
    if r.returncode: print(r.stdout,flush=True)
    return r.returncode==0
v4=ROOT/'tests/fixtures/contracts/v4.json'
assert hashlib.sha256(v4.read_bytes()).hexdigest()=='be00714027c5a8f0a60514200474b06139b7aebf6a05ef07dfda3e1937de00dd'
commands=[['node','tools/reference/'+name+'.mjs'] for name in [
    'verify_preparation','wire_v4_reference','wire_v5_reference','qcm_curves_reference',
    'v4_policy_reference','audit_consistency','system_v4_reference']]
# verify_preparation appelle réellement les builders FFB/IMU/profils/calibration/
# système/diagnostics et compare leurs résultats exacts aux fixtures historiques.
commands += [[sys.executable,'tools/reference/'+name] for name in ['contracts_tables.py','ordinary_v2_reference.py','imu_calibration_baseline_v1.py']]
# Ne jamais régénérer les attentes d'une fixture durant le test.
commands[-3].append('--check')
for command in commands: run(command)
if run(['cmake','-S','tests/native','-B',a.build_dir]):
    if run(['cmake','--build',a.build_dir]): run(['ctest','--test-dir',a.build_dir,'--output-on-failure'])
report=Path(a.report)
if not report.is_absolute(): report=ROOT/report
report.parent.mkdir(parents=True,exist_ok=True)
source_sha = subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip() if (ROOT/'.git').exists() else None
report.write_text(json.dumps(dict(provenance='synthetic_host_only',hardware=False,source_sha=source_sha,
    fixture_v4_sha256=hashlib.sha256(v4.read_bytes()).hexdigest(),results=results),indent=2)+'\n')
print('Rapport : '+str(report))
sys.exit(any(r['exit_code'] for r in results))
