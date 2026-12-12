#!/usr/bin/env python3
"""Table C++ déterministe, pas de parseur JSON runtime. --check interdit la dérive."""
import argparse
import json
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
TARGET = ROOT / 'components/contracts/include/contracts/parameters.hpp'

def render():
    cfg = json.loads((ROOT / 'config/parameters.json').read_text())
    out = ['#pragma once', '#include "contracts/types.hpp"', '#include <string_view>',
           'namespace rc::contracts {',
           '// Généré par tools/reference/contracts_tables.py ; source config/parameters.json.',
           'struct ParameterSpec { std::uint16_t id; std::string_view key, type, unit; std::int32_t minimum, maximum, step, default_value; std::string_view scope, access, persistence; };',
           'inline constexpr std::array<ParameterSpec,14> kParameters{{']
    for p in cfg['parameters']:
        lo, hi = (min(p['allowed']), max(p['allowed'])) if 'allowed' in p else (p['min'], p['max'])
        values = [p['id'], p['key'], p['type'], p['unit'], lo, hi, p.get('step', 1), p['default'], p['scope'], p['access'], p['persistence']]
        out.append('  {' + ', '.join(json.dumps(v) for v in values) + '},')
    out += ['}};', 'struct SafetyConstant { std::string_view key; std::uint32_t value; };',
            'inline constexpr std::array<SafetyConstant,15> kSafetyConstants{{']
    out += ['  {' + json.dumps(k) + ', ' + str(int(v)) + '},' for k, v in cfg['immutable_safety'].items()]
    out += ['}};', 'inline constexpr std::array<ProfileSettings,3> kProfileDefaults{{']
    keys = ['gain_pct', 'center_pct', 'damping_pct', 'lateral_pct', 'yaw_pct', 'road_pct']
    out += ['  {' + ', '.join(str(p[k]) for k in keys) + '},' for p in cfg['profiles']['entries']]
    out += ['}};', '''constexpr bool valid_parameter_value(std::uint16_t id, std::int32_t value) {
  for(const auto& p : kParameters) if(p.id==id)
    return value>=p.minimum && value<=p.maximum && (value-p.minimum)%p.step==0;
  return false;
}''', '} // namespace rc::contracts', '']
    return '\n'.join(out)

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    text = render()
    if args.check:
        assert TARGET.read_text() == text, 'table C++ obsolète'
        print('PASS 14 paramètres, 15 constantes, 3 profils : table exacte')
    else:
        TARGET.write_text(text)
