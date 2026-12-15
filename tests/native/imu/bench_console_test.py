"""Observe actual bench console lines; mock registers, not the output."""
import subprocess
import sys

probe = 'bench probe addr=0x6a who_am_i='
ok = probe + '0x6c result=ok sample=none'
sample = 'bench accel_m_s2=4.78565,-4.78565,0.00957 gyro_rad_s=1.22173,-1.22173,0.00122'
stale = 'bench error=stale sample=none'
saturated = 'bench error=saturation sample=none'
for case, expected in {
    'absent': [probe + 'unknown result=io sample=none'],
    'wrong': [probe + '0x69 result=identity sample=none'],
    'present': [ok, sample, sample],
    'loss': [ok, sample, 'bench stopped error=timeout sample=none'],
    'stalled': [ok, stale, stale],
    'late': [ok, stale, stale],
    'gyro_pos': [ok, sample.replace('gyro_rad_s=1.22173', 'gyro_rad_s=34.20723'), saturated],
    'gyro_neg': [ok, sample.replace('gyro_rad_s=1.22173', 'gyro_rad_s=-34.20723'), saturated],
    'gyro_2100': [ok, sample, saturated],
    'accel_rail': [ok, sample, saturated],
}.items():
    lines = subprocess.check_output([sys.argv[1], case], text=True, timeout=3).splitlines()
    print(case, *lines, sep='\n  ')
    assert lines == expected, (case, expected, lines)
