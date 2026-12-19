# CMake generated Testfile for 
# Source directory: /opt/data/cache/scratch/rc-car-ffb/tests/native/ffb_model
# Build directory: /opt/data/cache/scratch/rc-car-ffb/tests/native/build/ffb_model
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(ffb_model_edges_and_v4 "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/ffb_model/ffb_model_test")
set_tests_properties(ffb_model_edges_and_v4 PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/ffb_model/CMakeLists.txt;13;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/ffb_model/CMakeLists.txt;0;")
add_test(ffb_fixture_replay "/opt/hermes/tools/python-3.14.9+20261021-linux-x64/bin/python3" "/opt/data/cache/scratch/rc-car-ffb/tests/native/ffb_model/check_replay.py" "/opt/data/cache/scratch/rc-car-ffb/tests/native/build/ffb_model/ffb_probe")
set_tests_properties(ffb_fixture_replay PROPERTIES  _BACKTRACE_TRIPLES "/opt/data/cache/scratch/rc-car-ffb/tests/native/ffb_model/CMakeLists.txt;14;add_test;/opt/data/cache/scratch/rc-car-ffb/tests/native/ffb_model/CMakeLists.txt;0;")
