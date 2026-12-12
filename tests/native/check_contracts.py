#!/usr/bin/env python3
"""Compare les tables compilées au JSON et le domaine STATUS aux attentes figées."""
import json
from pathlib import Path
import struct
import subprocess
import sys
ROOT=Path(__file__).resolve().parents[2]
cfg=json.loads((ROOT/'config/parameters.json').read_text())
rows=subprocess.check_output([sys.argv[1]],text=True).splitlines()
params=[r.split()[1:] for r in rows if r.startswith('P ')]
assert len(params)==14
for actual,p in zip(params,cfg['parameters'],strict=True):
    domain=p.get('allowed')
    lo=min(domain) if domain else p['min']
    hi=max(domain) if domain else p['max']
    expected=[p['id'],p['key'],p['type'],p['unit'],lo,hi,p.get('step',1),p['default'],p['scope'],p['access'],p['persistence']]
    assert actual==list(map(str,expected)), (actual,expected)
constants={r.split()[1]:int(r.split()[2]) for r in rows if r.startswith('S ')}
assert constants==cfg['immutable_safety']
profiles=[[int(v) for v in r.split()[1:]] for r in rows if r.startswith('D ')]
keys=['gain_pct','center_pct','damping_pct','lateral_pct','yaw_pct','road_pct']
assert profiles==[[p[k] for k in keys] for p in cfg['profiles']['entries']]
fixtures=json.loads((ROOT/'tests/fixtures/contracts/v5.json').read_text())['cases']
cases=[x for x in fixtures if x['link']=='radio' and bytes.fromhex(x['decoded_hex'])[3]==33 and
       (x['expected_codec_accept'] or x['name'].startswith('status_reject_') or x['name']=='query_error_revision')]
lines=[' '.join(map(str,struct.unpack_from('<IHBBBBBBI',bytes.fromhex(x['decoded_hex']),32))) for x in cases]
result=subprocess.check_output([sys.argv[2]],input='\n'.join(lines)+'\n',text=True).splitlines()
assert len(result)==len(cases)
for x,actual in zip(cases,result,strict=True):
    assert actual==str(int(x['expected_codec_accept'])),x['name']
print(f'PASS tables compilées 14 IDs/15 constantes/3 profils ; domaine STATUS {len(cases)} cas (sans codec/session)')
