"""Rejeu direct des oracles figés, sans régénérer les valeurs attendues."""
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
BASE = json.loads((ROOT / 'tests/fixtures/ffb/model-v1.json').read_text())
REG = json.loads((ROOT / 'tests/fixtures/ffb/reference-config-v1.json').read_text())
FIELDS = ['center_pct', 'damping_pct', 'lateral_pct', 'yaw_pct', 'road_pct']


def run(cases, settings, gain_override=None):
    lines = []
    for case in cases:
        lines.append('reset')
        for row in case['rows']:
            inputs = row[:13]
            if gain_override is not None:
                inputs[8] = 10 if case['name'] == 'gain_reduction' and row[0] >= 800 else gain_override
            lines.append(' '.join(map(str, inputs + [settings[k] for k in FIELDS])))
    result = subprocess.run([sys.argv[1]], input='\n'.join(lines)+'\n', text=True,
                            capture_output=True, check=True)
    actual = iter([list(map(float, s.split())) for s in result.stdout.splitlines()])
    outputs = {}
    for case in cases:
        rows = []
        for row in case['rows']:
            got = next(actual)
            assert len(got) == 15
            assert abs(got[10]) <= row[9]*((row[8] if gain_override is None else
                (10 if case['name']=='gain_reduction' and row[0]>=800 else gain_override)))//100
            if not row[10] or not got[11]:
                assert got[10] == 0
            rows.append(got)
        outputs[case['name']] = rows
    assert next(actual, None) is None
    return outputs


def command_matches(got, expected):
    if got[10] != expected:
        assert abs(got[10]-expected)==1 and abs(got[14]*1000-round(got[14]*1000))<1e-5, (got, expected)
    if expected==0 and (not got[11] or got[12]):
        assert got[10]==0


out = run(BASE['cases'], REG['profiles']['entries'][0])
for case in BASE['cases']:
    for row, got in zip(case['rows'], out[case['name']], strict=True):
        for col in range(9):
            assert abs(got[col]-row[col+13])<=1e-6, (case['name'],row[0],col)
        assert got[9]==row[22] and got[11:14]==row[24:27]
        command_matches(got,row[23])
assert len(out) == 14
print(f"FFB: {len(out)} traces / {sum(map(len, out.values()))} ticks, contributions et sorties vérifiées")

comparison=json.loads((ROOT/'tests/fixtures/profiles/comparison-v1.json').read_text())
profile_reg=json.loads((ROOT/'tests/fixtures/profiles/reference-config-v1.json').read_text())
current=json.loads((ROOT/'config/parameters.json').read_text())
assert current['profiles']['entries']==profile_reg['profiles']['entries']
for registry in [REG,profile_reg,current]:
    assert [p['coefficient_full_scale_millionths'] for p in registry['parameters'] if 'coefficient' in p]==[80000,40000,60000,30000,15000]
    assert registry['ffb_model']['station']==REG['ffb_model']['station']
actual_profiles=[]
for profile in comparison['profiles']:
    values=run(BASE['cases'],profile['settings'],profile['settings']['gain_pct'])
    for case in profile['cases']:
        for expected,got in zip(case['rows'],values[case['name']],strict=True):
            command_matches(got,expected[1])
            assert [got[13],got[9],got[11],got[12]]==expected[2:]
        assert sum(r[13] for r in values[case['name']])==case['saturation_ticks']
        assert max(abs(r[10]) for r in values[case['name']])==case['peak_permille']
    actual_profiles.append(values)
print(f"Profils: {sum(len(p['cases']) for p in comparison['profiles'])} replays / {sum(len(c['rows']) for p in comparison['profiles'] for c in p['cases'])} ticks")

# Assertions ciblées du point 6 sur SORTIES NATIVES (les 2 anti-alias sont
# contrôles mathématiques de la référence, pas une implémentation IMU DEV-10).
def commands(values,name): return [r[10] for r in values[name]]
def at(values,name,time):
    idx=next(n for n,r in enumerate(next(c for c in BASE['cases'] if c['name']==name)['rows']) if r[0]==time)
    return values[name][idx]
checks=[]
def check(name,value):
    assert value,name
    checks.append(name)
check('idle zero',all(v==0 for v in commands(out,'idle')))
check('left right mirror',commands(out,'left_turn')==[-v for v in commands(out,'right_turn')])
check('wheel mirror',commands(out,'wheel_step_left')==[-v for v in commands(out,'wheel_step_right')])
check('static knock no dynamics',all(r[7]==0 for r in out['static_knock']))
check('road motion produces signal',any(commands(out,'road_moving')))
check('braking gate but no lateral force',not any(commands(out,'braking')))
check('stop zero same tick',at(out,'stop',800)[10]==0)
check('gain reduction immediate',abs(at(out,'gain_reduction',800)[10])<=5)
check('aging hard stop',at(out,'telemetry_aging',1150)[11]==0)
check('aging dynamic zero by 100',at(out,'telemetry_aging',1100)[7]==0)
check('invalid IMU zero',at(out,'imu_invalid',800)[10]==0 and at(out,'imu_invalid',800)[11]==0)
check('gap invalid',at(out,'clock_gap',850)[11]==0)
# Quatre checks isolés NaN/dt/âge/wrap exécutés directement dans model_test.cpp.
# Deux assertions anti-alias du modèle v1 : réponse mathématique du filtre
# véhicule spécifié, pas une preuve d'implémentation ni d'acquisition DEV-10.
import cmath
import math

def attenuation(hz):
    cfg=REG['ffb_model']['imu'];fs=cfg['nominal_odr_hz']
    w=2*math.pi*cfg['anti_alias_cutoff_hz']/fs
    z=cmath.exp(-2j*math.pi*hz/fs);h=1
    for q in cfg['anti_alias_q']:
        co=math.cos(w);al=math.sin(w)/(2*q);a0=1+al
        b0=(1-co)/(2*a0);b1=(1-co)/a0;a1=-2*co/a0;a2=(1-al)/a0
        h*=(b0+b1*z+b0*z*z)/(1+a1*z+a2*z*z)
    return 20*math.log10(abs(h))
for row in BASE['frequency_response']:
    assert abs(attenuation(row['hz'])-row['db'])<1e-6
check('anti alias at 25Hz <= -25dB',attenuation(25)<=-25)
check('cutoff around -3dB',abs(attenuation(12)+3.01)<.03)
assert len(checks)==14  # +4 checks C++ isolés NaN/dt/âge/wrap =18.
print('Modèle v1 : 18 assertions réparties (16 modèle natif, 2 math filtre véhicule)')

pchecks=[]
def pc(name,value):
    assert value,name
    pchecks.append(name)
for profile,values in zip(comparison['profiles'],actual_profiles,strict=True):
    pc('idle',not any(commands(values,'idle')))
    pc('knock',not any(commands(values,'static_knock')))
    pc('brake',not any(commands(values,'braking')))
    pc('mirror',commands(values,'left_turn')==[-v for v in commands(values,'right_turn')])
    pc('moderate no saturation',not any(r[13] for r in values['left_turn']))
    pc('stop',all(r[10]==0 for r in values['stop'][80:]))
    pc('imu',all(r[10]==0 for r in values['imu_invalid'][80:]))
    pc('gain',all(abs(r[10])<=5 for r in values['gain_reduction'][80:]))
    pc('stale',all(r[10]==0 for r in values['telemetry_aging'][115:]))
pc('moderate improved',sum(r[13] for r in actual_profiles[0]['left_turn'])<sum(r[13] for r in out['left_turn']))
pc('rapid improved',sum(r[13] for r in actual_profiles[0]['rapid_steering'])<sum(r[13] for r in out['rapid_steering']))
pc('route firmer',max(map(abs,commands(actual_profiles[1],'wheel_step_left')))>max(map(abs,commands(actual_profiles[0],'wheel_step_left'))))
pc('terre road',max(map(abs,commands(actual_profiles[2],'road_moving')))>max(map(abs,commands(actual_profiles[0],'road_moving')))>max(map(abs,commands(actual_profiles[1],'road_moving'))))
for pr,expected in zip(comparison['profiles'],comparison['equal_gain'],strict=True):
    selected=[c for c in BASE['cases'] if c['name'] in {v['name'] for v in expected['cases']}]
    equal=run(selected,pr['settings'],30)
    for case in expected['cases']:
        values=equal[case['name']]
        assert max(abs(r[10]) for r in values)==case['peak_permille']
        assert sum(r[13] for r in values)==case['saturation_ticks']
print('Gain identique 30 % : pics et saturation natifs vérifiés')

# Stress déterministe historique ; les caps >50 ne sont PAS qualifiés.
seed=0x5a17c9e3
def rand():
    global seed
    seed=(seed*1664525+1013904223)&0xffffffff
    return seed/4294967296
stress=[]
for pr in comparison['profiles']:
    for cap in [0,50,150]:
        rows=[]
        for t in range(0,10000,10):
            gain=int(rand()*21)*5; allowed=int(rand()>.03)
            rows.append([t,2*rand()-1,8*rand()-4,12*rand()-6,20*rand()-10,8*rand()-4,
                         int(rand()*151),int(rand()*31),gain,cap,allowed,int(rand()>.02),int(rand()>.02)])
        values=run([{'name':'stress','rows':rows}],pr['settings'])['stress']
        stress.append({'profile':pr['key'],'cap_permille':cap,'ticks':1000,
                       'peak_permille':max(abs(r[10]) for r in values)})
assert stress==comparison['stress'],(stress,comparison['stress'])
pc('deterministic stress bounds',len(stress)==9)
# Deux assertions de courbes HISTORIQUES offline uniquement : le FFB ne possède
# ni courbe direction ni accélérateur. Leurs implémentations production sont DEV-18.
s=comparison['curves']['steering'];a=comparison['curves']['accelerator']
pc('historical steering fixture invariant',all(q['experimental_permille']==-s[-1-n]['experimental_permille'] and abs(q['experimental_permille'])<=1000 and (not n or q['experimental_permille']>=s[n-1]['experimental_permille']) for n,q in enumerate(s)))
pc('historical accelerator fixture invariant',all(0<=q['experimental_command_permille']<=q['linear_command_permille'] and (not n or q['experimental_command_permille']>=a[n-1]['experimental_command_permille']) for n,q in enumerate(a)) and a[-1]['experimental_command_permille']==200)
assert len(pchecks)==len(comparison['checks'])==34
print('Profils: 34 assertions (32 natives, 2 invariants fixtures courbes offline), stress 9000 ticks exact')
