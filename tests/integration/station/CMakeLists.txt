cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(station_d1_test LANGUAGES CXX)
  enable_testing()
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
endif()
set(root "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(station "${root}/firmware/station-s3")
set(components "${root}/components")
function(station_test name)
  add_executable(${name} ${ARGN})
  target_compile_features(${name} PRIVATE cxx_std_17)
  target_compile_definitions(${name} PRIVATE RC_PROTOTYPE=1 RC_FFB_PREFLIGHT=1)
  target_compile_options(${name} PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
  target_include_directories(${name} PRIVATE "${station}/main")
  foreach(component IN ITEMS contracts radio wire safety g29_input usb_transport station_core ffb_model)
    target_include_directories(${name} PRIVATE "${components}/${component}/include")
  endforeach()
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 10)
endfunction()

station_test(station_d1_boundary boundary_test.cpp "${components}/wire/codec.cpp")
target_compile_definitions(station_d1_boundary PRIVATE RC_D1_RADIO_BENCH=1)

station_test(station_d1_nc nc_test.cpp "${components}/safety/safety.cpp")
target_compile_definitions(station_d1_nc PRIVATE RC_D1_RADIO_BENCH=1)
add_test(NAME station_d1_nc_reopen COMMAND station_d1_nc reopen)
add_test(NAME station_d1_nc_open_boot COMMAND station_d1_nc open_boot)

# Repeat the existing unqualified host/USB attack cases with the bench flags.
station_test(station_d1_usb "${root}/tests/native/usb_transport/ffb_bench_test.cpp"
  "${components}/usb_transport/usb_transport.cpp" "${components}/usb_transport/usb_idf_host.cpp"
  "${components}/safety/safety.cpp" "${components}/ffb_model/model.cpp")
target_include_directories(station_d1_usb PRIVATE "${root}/tests/native/usb_transport/fakes")
target_compile_definitions(station_d1_usb PRIVATE RC_D1_RADIO_BENCH=1)

# The SDK headers exist only for the host composition test. Use the real
# proto_station.cpp, setup probe, station core, sessions, codec and safety.
foreach(header esp_task_wdt.h esp_log.h sdkconfig.h driver/gpio.h driver/uart.h
               freertos/FreeRTOS.h freertos/semphr.h freertos/task.h freertos/queue.h nvs_flash.h nvs.h)
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/sdk/${header}" CONTENT "#include \"test_sdk.hpp\"\n")
endforeach()
function(runtime_test name)
  station_test(${name} runtime_test.cpp "${station}/main/proto_station.cpp"
    "${components}/station_core/src/station_core.cpp" "${components}/radio/session.cpp"
    "${components}/wire/codec.cpp"
    "${components}/safety/safety.cpp" "${components}/ffb_model/model.cpp")
  target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/sdk" "${root}/tests/native/radio/sdk_mock")
endfunction()
runtime_test(station_d1_runtime)
target_compile_definitions(station_d1_runtime PRIVATE RC_D1_RADIO_BENCH=1)
runtime_test(station_prototype_runtime)
add_test(NAME station_d1_flow COMMAND station_d1_runtime flow)
foreach(kind IN ITEMS arm run axes service)
  add_test(NAME station_d1_reject_${kind} COMMAND station_d1_runtime ${kind})
endforeach()
add_test(NAME station_d1_profiles COMMAND "${Python3_EXECUTABLE}" -B
  "${CMAKE_CURRENT_SOURCE_DIR}/profiles.py" "${CMAKE_COMMAND}" "${station}"
  "${CMAKE_CXX_COMPILER}" "$<TARGET_PROPERTY:station_d1_runtime,INCLUDE_DIRECTORIES>")
