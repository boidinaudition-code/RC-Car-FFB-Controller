# CMake generated Testfile for 
# Source directory: /opt/data/cache/scratch/rc-car-ffb/tests/native/imu
# Build directory: /opt/data/cache/scratch/rc-car-ffb/tests/native/build/imu
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(imu_installed "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/imu/installed_test")
set_tests_properties(imu_installed PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;14;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;0;")
add_test(imu_installed_exhaustion "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/imu/installed_last_test")
set_tests_properties(imu_installed_exhaustion PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;20;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;0;")
add_test(imu "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/imu/imu_test")
set_tests_properties(imu PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;33;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;0;")
add_test(imu_calibration_cyd "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/imu/imu_calibration_cyd_test")
set_tests_properties(imu_calibration_cyd PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;38;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;0;")
add_test(imu_pipeline "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/imu/imu_pipeline_test")
set_tests_properties(imu_pipeline PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;42;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;0;")
add_test(imu_bench_console "/opt/hermes/tools/python-3.14.9+20261021-linux-x64/bin/python3" "/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/bench_console_test.py" "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/imu/bench_probe")
set_tests_properties(imu_bench_console PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;49;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;0;")
add_test(imu_radio_bench "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/imu/bench_radio_test")
set_tests_properties(imu_radio_bench PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;53;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/imu/CMakeLists.txt;0;")
