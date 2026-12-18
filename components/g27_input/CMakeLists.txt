# g27_input — header-only G27 HID input decoder
# No runtime sources: everything is inline in include/g27_input.hpp.
# Depends on g27_raw (also header-only) for Layout / bits() / decode().
#
# Tests live in tests/native/g27_input/.
cmake_minimum_required(VERSION 3.16)

# Interface library via idf_component_register for ESP-IDF compatibility.
idf_component_register(
    INCLUDE_DIRS "include"
    REQUIRES g27_raw)
