"""Post-link check for the pinned Xtensa toolchain, not a hardware test."""
import re
import subprocess
import sys

profile, elf = sys.argv[1:]
prefix = 'xtensa-esp32s3-elf-'

def tool(name, *args):
    return subprocess.check_output([prefix + name, *args, elf], text=True)

symbols = tool('nm', '-C', '--defined-only')
entry = tool('objdump', '-d', '-C', '--disassemble=app_main')
print(entry)
assert 'elf32-xtensa-le' in entry
if profile == 'car':
    instructions = re.findall(r'^\s*[0-9a-f]+:\s+[0-9a-f]+\s+([^\s]+)', entry, re.M)
    assert instructions == ['entry', 'retw.n'], instructions
    assert 'run_imu_bench(' not in symbols
elif profile == 'car-imu-bench':
    for key in ('run_imu_bench(', 'IdfI2c::open(', 'IdfI2c::close('):
        assert key in entry, key
    for key in ('Lsm6dsox::configure()', 'i2c_master_transmit_receive', 'i2c_new_master_bus'):
        assert key in symbols, key
    for key in ('esp_wifi_init', 'esp_now_init', 'ledc_channel_config', 'mcpwm_new_timer',
                'nvs_flash_init', 'nvs_commit', 'nvs_set_blob', 'rc::imu::Pipeline::'):
        assert key not in symbols, key
else:
    raise ValueError(profile)
print(profile, 'ELF OK')
