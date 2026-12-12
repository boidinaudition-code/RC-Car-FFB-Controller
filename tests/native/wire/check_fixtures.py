"""Attentes figées DEV-02 ; aucun import d'un générateur/oracle produit."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
cases = json.loads((ROOT / 'tests/fixtures/contracts/v5.json').read_text())['cases']
v4 = ROOT / 'tests/fixtures/contracts/v4.json'
assert hashlib.sha256(v4.read_bytes()).hexdigest() == 'be00714027c5a8f0a60514200474b06139b7aebf6a05ef07dfda3e1937de00dd'
legacy = json.loads(v4.read_text())['cases']
DIRECTIONS = {'S>V': 0, 'V>S': 1, 'S>C': 2, 'C>S': 3}
inputs, expected = [], []
for case in cases:
    radio = case['link'] == 'radio'
    if case['name'] == 'cobs_missing_delimiter':
        data = case['framed_hex']  # Aucun octet retiré : ce cas teste le flux, pas decode_uart.
        witness = next(x for x in cases if x['name'] == 'snapshot_absent')
        assert data + '00' == witness['framed_hex'], 'replay must preserve every fixture byte'
        assert not case['expected_codec_accept']
        # Mode 2 : aucune livraison avant 00 ; SNAPSHOT exact ensuite, puis reprise.
        inputs.append(f'2 {DIRECTIONS[case["direction"]]} {data}')
        expected.append((case['name'] + '/after_delimiter', True, witness['framed_hex']))
        continue
    data = case['decoded_hex'] if radio else case['framed_hex'][:-2]
    directions = range(4) if case['expected_codec_accept'] else [DIRECTIONS[case['direction']]]
    for direction in directions:
        good = direction == DIRECTIONS[case['direction']] and case['expected_codec_accept']
        inputs.append(f'{0 if radio else 1} {direction} {data}')
        expected.append((case['name'], good, case['decoded_hex'] if radio else case['framed_hex']))
# Les 41 historiques, positifs compris, sont TOUS rejetés par v5 sans traduction.
for case in legacy:
    radio = case['link'] == 'radio'
    data = case['decoded_hex'] if radio else case['framed_hex'][:-2]
    for direction in range(4):
        inputs.append(f'{0 if radio else 1} {direction} {data}')
        expected.append(('v4/' + case['name'], False, ''))
result = subprocess.run([sys.argv[1]], input='\n'.join(inputs)+'\n', text=True, capture_output=True, check=True)
print(result.stderr, end='')
lines = result.stdout.splitlines()
assert len(lines) == len(expected), (len(lines), len(expected), result.stderr)
for line, (name, good, encoded) in zip(lines, expected):
    error, actual = line.split()
    assert (error == '0') == good, (name, line, good)
    assert actual == (encoded if good else '-'), (name, actual, encoded)
print(f'v5={len(cases)} ({sum(x["expected_codec_accept"] for x in cases)} positifs), v4={len(legacy)} rejetés ; quatre sens et réencodage exact : {len(lines)} verdicts')

# Chaque préfixe tronqué et chaque bit de chaque trame positive, oracle CRC
# indépendant : une erreur simple ne peut pas conserver le CRC de cette trame.
mutations = []
for case in cases:
    if not case['expected_codec_accept']:
        continue
    radio = case['link'] == 'radio'
    data = bytes.fromhex(case['decoded_hex'] if radio else case['framed_hex'][:-2])
    prefix = f'{0 if radio else 1} {DIRECTIONS[case["direction"]]} '
    # Le probe utilise un token hex ; l'entrée vide est testée en C++.
    mutations.extend(prefix + data[:n].hex() for n in range(1, len(data)))
    for pos in range(len(data)):
        for bit in range(8):
            mutant = bytearray(data)
            mutant[pos] ^= 1 << bit
            mutations.append(prefix + mutant.hex())
result = subprocess.run([sys.argv[1]], input='\n'.join(mutations)+'\n', text=True, capture_output=True, check=True)
lines = result.stdout.splitlines()
assert len(lines) == len(mutations)
for i, line in enumerate(lines):
    error, value = line.split()
    assert error != '0' and value == '-', (i, mutations[i], line)
print(f'{len(mutations)} corruptions bit-à-bit et troncatures des positifs rejetées')
