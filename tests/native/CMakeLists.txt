cmake_minimum_required(VERSION 3.16)
project(board_profile_test LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(board_profile_test board_profile_test.cpp)
target_include_directories(board_profile_test PRIVATE ../../components/board_profile/include)
add_test(NAME board_profile COMMAND board_profile_test)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
foreach(target contracts_test contracts_domain_probe)
  add_executable(${target} ${target}.cpp)
  target_include_directories(${target} PRIVATE ../../components/contracts/include)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -pedantic)
endforeach()
add_test(NAME contracts COMMAND contracts_test)
add_test(NAME contracts_tables_and_status
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_contracts.py
          $<TARGET_FILE:contracts_test> $<TARGET_FILE:contracts_domain_probe>)
add_test(NAME contracts_generated_table
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/reference/contracts_tables.py --check)
add_subdirectory(wire)
add_subdirectory(ffb_model)
add_subdirectory(imu)
