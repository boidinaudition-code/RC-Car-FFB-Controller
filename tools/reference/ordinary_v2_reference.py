#!/usr/bin/env python3
"""Oracle de représentation ordinaire V2 ; aucun stockage ni codec produit."""
import json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
f=json.loads((ROOT/'tests/fixtures/contracts/ordinary-v2.json').read_text())
b=bytes.fromhex(f['record_hex'])
assert len(b)==f['length']==34
u=lambda i,n:int.from_bytes(b[i:i+n],'little')
assert u(0,2)==2 and u(2,2)==f['payload_len']==24 and u(4,4)==f['revision']
c=0xffff
for x in b[:-2]:
    c^=x<<8
    for _ in range(8): c=((c<<1)^(0x1021 if c&0x8000 else 0))&0xffff
assert u(32,2)==c
expected=f['expected']
assert b[8]==expected['profile_id']
assert [list(b[i:i+6]) for i in [9,15,21]]==expected['profiles']
assert list(b[27:32])==[expected[k] for k in ['accel_limit_pct','brightness_pct','ffb_preference','steering_expo_pct','accel_progress_pct']]
cfg=json.loads((ROOT/'config/parameters.json').read_text())
params={p['id']:p for p in cfg['parameters']}
def valid(id,value):
    p=params[id]
    return value in p['allowed'] if 'allowed' in p else p['min']<=value<=p['max'] and (value-p['min'])%p['step']==0
for profile in expected['profiles']:
    for id,value in zip([1,5,6,7,8,9],profile,strict=True): assert valid(id,value)
for id,offset in [(2,8),(3,27),(4,28),(11,29),(13,30),(14,31)]: assert valid(id,b[offset])
print('PASS record ordinaire V2 complet 34 octets, CRC indépendant, domaines ; stockage non testé')
