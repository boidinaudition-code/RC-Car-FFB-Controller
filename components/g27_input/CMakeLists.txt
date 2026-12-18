# g27_input — header-only G27 HID input decoder
# No runtime sources: everything is inline in include/g27_input.hpp.
# Depends on g27_raw (also header-only) for Layout / bits() / decode().
#
# Tests live in tests/native/g27_input/.
cmake_minimum_required(VERSION 3.16)
project(g27_input LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Interface library: consuming targets get the include paths, nothing to compile.
add_library(g27_input INTERFACE)
target_include_directories(g27_input INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../g27_raw/include)
