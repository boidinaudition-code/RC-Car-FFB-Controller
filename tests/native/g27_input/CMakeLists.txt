# Tests for g27_input (header-only decoder component)
cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(g27_input_tests LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  enable_testing()
endif()

add_executable(g27_input_test g27_input_test.cpp)
target_include_directories(g27_input_test PRIVATE
    ../../../components/g27_input/include
    ../../../components/g27_raw/include)
target_compile_options(g27_input_test PRIVATE
    -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g27_input COMMAND g27_input_test)
