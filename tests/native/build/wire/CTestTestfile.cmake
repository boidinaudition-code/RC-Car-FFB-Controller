# CMake generated Testfile for 
# Source directory: /opt/data/cache/scratch/rc-car-ffb/tests/native/wire
# Build directory: /opt/data/cache/scratch/rc-car-ffb/tests/native/build/wire
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(wire_adversarial "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/wire/wire_adversarial_test")
set_tests_properties(wire_adversarial PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/wire/CMakeLists.txt;17;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/wire/CMakeLists.txt;0;")
add_test(wire_fixtures "/opt/hermes/tools/python-3.14.9+20261021-linux-x64/bin/python3" "/opt/data/cache/scratch/rc-car-ffb/tests/native/wire/check_fixtures.py" "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/wire/wire_fixture_probe")
set_tests_properties(wire_fixtures PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/wire/CMakeLists.txt;18;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/wire/CMakeLists.txt;0;")
