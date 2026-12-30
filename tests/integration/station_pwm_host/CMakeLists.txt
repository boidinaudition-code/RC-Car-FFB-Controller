cmake_minimum_required(VERSION 3.16)
if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR OR
   CMAKE_SYSTEM_NAME OR CMAKE_TOOLCHAIN_FILE OR DEFINED IDF_TARGET OR
   NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "station_pwm_host requires a standalone native Linux configuration")
endif()
project(station_pwm_host LANGUAGES CXX)
if(CMAKE_CROSSCOMPILING OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR
   NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
  message(FATAL_ERROR "station_pwm_host requires a native Linux GCC/Clang compiler")
endif()
include(CheckCXXSourceRuns)
check_cxx_source_runs("#if !defined(__linux__) || defined(ESP_PLATFORM) || defined(ARDUINO)
#error Not a native Linux translation unit
#endif
int main() { return 0; }" STATION_PWM_CAN_RUN)
if(NOT STATION_PWM_CAN_RUN)
  message(FATAL_ERROR "station_pwm_host cannot execute native Linux C++")
endif()
enable_testing()
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(station "${root}/firmware/station-s3/main")
set(car "${root}/firmware/car")
set(components "${root}/components")
set(pin "${root}/firmware/d1/include/d1_link.hpp")
set(copy "${CMAKE_CURRENT_BINARY_DIR}/generated/d1_link.hpp")
configure_file("${pin}" "${copy}" COPYONLY)
execute_process(COMMAND cmp "${pin}" "${copy}" RESULT_VARIABLE cmp_result)
if(NOT cmp_result EQUAL 0)
  message(FATAL_ERROR "d1_link.hpp copy differs from the canonical header")
endif()
foreach(header esp_task_wdt.h esp_log.h driver/gpio.h driver/uart.h
               freertos/FreeRTOS.h freertos/semphr.h freertos/task.h freertos/queue.h nvs_flash.h nvs.h)
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/sdk/${header}" CONTENT "#include \"test_sdk.hpp\"\n")
endforeach()
add_executable(station_pwm_host scenario.cpp station_side.cpp vehicle_side.cpp
  "${components}/station_core/src/station_core.cpp"
  "${components}/radio/session.cpp" "${components}/wire/codec.cpp"
  "${components}/safety/safety.cpp" "${car}/components/imu/imu.cpp")
set_target_properties(station_pwm_host PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_compile_definitions(station_pwm_host PRIVATE RC_PROTOTYPE=1 RC_FFB_PREFLIGHT=1)
target_compile_options(station_pwm_host PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG
  -ffunction-sections -fdata-sections -fsanitize=undefined -fno-sanitize-recover=all -H)
# The embedded scheduler and hardware-facing entry points are unreachable.
target_link_options(station_pwm_host PRIVATE -Wl,--gc-sections -fsanitize=undefined -fno-sanitize-recover=all)
target_include_directories(station_pwm_host PRIVATE "${station}" "${car}/main" "${car}/components/imu/include"
  "${root}/tests/integration/station" "${root}/tests/native/radio/sdk_mock"
  "${CMAKE_CURRENT_BINARY_DIR}/sdk" "${CMAKE_CURRENT_BINARY_DIR}/generated")
foreach(component contracts settings radio wire safety g29_input usb_transport station_core ffb_model)
  target_include_directories(station_pwm_host PRIVATE "${components}/${component}/include")
endforeach()
add_test(NAME station_pwm_host_p0_boot_smoke COMMAND station_pwm_host p0)
add_test(NAME station_pwm_host_p1_nominal COMMAND station_pwm_host p1)
add_test(NAME station_pwm_host_r1_overflow_veto COMMAND station_pwm_host overflow_veto)
add_test(NAME station_pwm_host_r1_diagnostic_fault COMMAND station_pwm_host diagnostic_fault)
add_test(NAME station_pwm_host_r1_sink_result COMMAND station_pwm_host sink_result)
add_test(NAME station_pwm_host_r2_confirm_stop COMMAND station_pwm_host confirm_stop)
