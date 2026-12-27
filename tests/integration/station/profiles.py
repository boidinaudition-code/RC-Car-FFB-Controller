"""Exercise the station's CMake branches with an IDF registration spy, no target SDK."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

cmake, station, cxx, includes = sys.argv[1:]
bench = 'RC_D1_RADIO_BENCH=ON'
prototype = 'RC_PROTOTYPE=ON'
disabled = ('CONFIG_ESP_WIFI_NVS_ENABLED', 'CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE',
            'CONFIG_ESP_PHY_INIT_DATA_IN_PARTITION')
enabled = ('CONFIG_ESP_PHY_ENABLE_USB', 'CONFIG_ESP_TASK_WDT_INIT', 'CONFIG_ESP_TASK_WDT_EN',
           'CONFIG_ESP_INT_WDT', 'CONFIG_ESP_BROWNOUT_DET')
spy = r'''
function(idf_build_get_config out key)
  set(${out} "${${key}}" PARENT_SCOPE)
endfunction()
function(idf_build_set_property key value)
  if(key STREQUAL "COMPILE_DEFINITIONS")
    file(APPEND "${CMAKE_BINARY_DIR}/profile" "${value}\n")
  endif()
endfunction()
function(idf_component_register)
  file(APPEND "${CMAKE_BINARY_DIR}/profile" "${ARGV}\n")
endfunction()
macro(project name)
  _project(${name} LANGUAGES NONE)
  file(WRITE "${CMAKE_BINARY_DIR}/profile" "${SDKCONFIG_DEFAULTS}\n")
  include("${CMAKE_SOURCE_DIR}/main/CMakeLists.txt")
endmacro()
'''


class Profiles(unittest.TestCase):
    def configure(self, *options, reject=None, target='esp32s3'):
        with tempfile.TemporaryDirectory() as tmp:
            register = Path(tmp, 'tools/cmake/project.cmake')
            register.parent.mkdir(parents=True)
            register.write_text(spy, encoding='utf-8')
            build = Path(tmp, 'build')
            result = subprocess.run([cmake, '-S', station, '-B', str(build),
                                     '-DIDF_TARGET=' + target, *('-D' + x + '=ON' for x in enabled),
                                     *('-D' + x for x in options)],
                                    env=dict(os.environ, IDF_PATH=tmp), text=True, timeout=15,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            if reject:
                self.assertNotEqual(result.returncode, 0, f'accepted {options}')
                self.assertIn(reject, result.stdout)
                return
            self.assertEqual(result.returncode, 0, result.stdout)
            return (build / 'profile').read_text(encoding='utf-8').splitlines()

    def test_isolated_profile(self):
        self.configure(bench, reject='RC_D1_RADIO_BENCH')
        for conflict in ('RC_CONTROLS_QUALIFIED', 'RC_FFB_QUALIFIED', 'RC_ISOLATED_IMU_BENCH'):
            with self.subTest(conflict=conflict):
                self.configure(prototype, bench, conflict + '=ON', reject='RC_D1_RADIO_BENCH')
        for conflict in ('RC_FFB_PREFLIGHT', 'RC_FFB_FAKE_MOTOR', 'RC_G29_WATCHDOG', 'RC_G29_WD24',
                         'RC_G29_LED_SILENCE', 'G29_RAMP_QUAL', 'G29_RAMP24_V2',
                         'G29_FFB_SUPERVISED_V1', 'G29_FFB_DRIVE_V5_3'):
            with self.subTest(conflict=conflict):
                self.configure(prototype, bench, conflict + '=ON', reject='isolated ESP32-S3')
        self.configure(prototype, bench, target='esp32', reject='isolated ESP32-S3')

    def test_bench(self):
        defaults, sources, *flags = self.configure(prototype, bench)
        self.assertIn('proto_station.cpp', sources)
        self.assertIn('supervision_rtc.c', sources)
        self.assertEqual(set(flags), {'RC_PROTOTYPE=1', 'RC_FFB_PREFLIGHT=1', 'RC_D1_RADIO_BENCH=1'})
        self.assertNotIn('nvs_flash', sources)
        config = '\n'.join(Path(station, p).read_text(encoding='utf-8') for p in defaults.split(';'))
        for key in disabled:
            self.assertIn(f'# {key} is not set', config.splitlines())
        for key in enabled:
            self.assertIn(f'{key}=y', config.splitlines())

    def test_stale_sdkconfig(self):
        for key in disabled + enabled:
            with self.subTest(key=key):
                self.configure(prototype, bench, key + ('=ON' if key in disabled else '=OFF'), reject=key)

    def test_existing_profiles(self):
        _, sources, *flags = self.configure()
        self.assertIn('main.cpp', sources)
        self.assertFalse(flags)
        for controls, ffb in ((False, False), (True, False), (False, True), (True, True)):
            opts = [flag for flag, enabled in [('RC_CONTROLS_QUALIFIED', controls),
                                               ('RC_FFB_QUALIFIED', ffb)] if enabled]
            defaults, sources, *flags = self.configure(prototype, *(x + '=ON' for x in opts))
            self.assertEqual(defaults, 'sdkconfig.defaults;sdkconfig.prototype')
            self.assertIn('proto_station.cpp', sources)
            self.assertIn('nvs_flash', sources)
            self.assertEqual(set(flags), {'RC_PROTOTYPE=1', 'RC_FFB_PREFLIGHT=1',
                                          *(x + '=1' for x in opts)})
            subprocess.run([cxx, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
                            '-fsyntax-only', *('-D' + x for x in flags),
                            *('-I' + p for p in includes.split(';')),
                            str(Path(station, 'main/proto_station.cpp'))], check=True, timeout=15)

    def test_injected_flags(self):
        # Also refuse an unsafe sdkconfig.h or CXXFLAGS outside CMake's options.
        cmd = [cxx, '-std=c++17', '-E', '-DRC_D1_RADIO_BENCH=1', '-DRC_PROTOTYPE=1',
               '-DRC_FFB_PREFLIGHT=1', *('-I' + p for p in includes.split(';')),
               str(Path(station, 'main/proto_station.cpp'))]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, timeout=15)
        for key in disabled + ('RC_FFB_QUALIFIED', 'RC_CONTROLS_QUALIFIED'):
            with self.subTest(key=key):
                result = subprocess.run(cmd + ['-D' + key + '=1'], text=True, timeout=15,
                                        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
                self.assertNotEqual(result.returncode, 0, f'compiled with {key}')
                self.assertIn('RC_D1_RADIO_BENCH', result.stderr)


if __name__ == '__main__':
    unittest.main(argv=[sys.argv[0]])
