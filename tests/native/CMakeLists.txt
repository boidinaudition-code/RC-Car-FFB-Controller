cmake_minimum_required(VERSION 3.16)
project(board_profile_test LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
# Les oracles natifs utilisent assert, y compris dans le build optimisé.
add_compile_options(-UNDEBUG)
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
add_subdirectory(radio)

# Codec pur uniquement : aucun stockage, adaptateur NVS ou consommateur runtime.
foreach(target codec_validation_test codec_probe codec_context_test)
  add_executable(${target} settings/${target}.cpp)
  target_include_directories(${target} PRIVATE ../../components/contracts/include ../../components/settings/include)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
endforeach()
add_test(NAME settings_codec_validation COMMAND codec_validation_test)
add_test(NAME settings_codec_context COMMAND codec_context_test)
add_test(NAME settings_codec_fixtures
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/settings/check_codecs.py $<TARGET_FILE:codec_probe>)

# Journal pur et BlobIo synthétique hôte seulement, sans stockage actif.
find_package(Threads REQUIRED)
foreach(target storage_test invalidation_test calibration_storage_probe blocked_worker_test journal_proof_test)
  add_executable(${target} settings/${target}.cpp)
  target_include_directories(${target} PRIVATE ../../components/contracts/include ../../components/settings/include)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
  target_link_libraries(${target} PRIVATE Threads::Threads)
endforeach()
add_test(NAME settings_storage COMMAND storage_test)
add_test(NAME settings_invalidation COMMAND invalidation_test)
add_test(NAME settings_blocked_worker COMMAND blocked_worker_test)
add_test(NAME settings_journal_proof COMMAND journal_proof_test)
add_test(NAME settings_journal_fixtures
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/settings/check_codecs.py
          $<TARGET_FILE:codec_probe> $<TARGET_FILE:calibration_storage_probe>)
set_tests_properties(settings_blocked_worker PROPERTIES TIMEOUT 10)

# Store voiture disponible pour tests seulement, hors du CMake firmware.
add_subdirectory(car_calibration)

set(USB_TRANSPORT ../../components/usb_transport)
add_executable(usb_transport_test usb_transport_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_diagnostic.cpp)
target_include_directories(usb_transport_test PRIVATE ${USB_TRANSPORT}/include ../../components/contracts/include)
target_compile_options(usb_transport_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME usb_transport COMMAND usb_transport_test)
add_executable(usb_idf_host_test usb_transport/idf_host_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(usb_idf_host_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_options(usb_idf_host_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME usb_idf_host COMMAND usb_idf_host_test)
add_executable(usb_mode_switch_test usb_transport/mode_switch_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(usb_mode_switch_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_options(usb_mode_switch_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME usb_mode_switch COMMAND usb_mode_switch_test)
add_executable(ffb_bench_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(ffb_bench_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(ffb_bench_test PRIVATE RC_FFB_PREFLIGHT=1)
target_compile_options(ffb_bench_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME ffb_bench COMMAND ffb_bench_test)
add_executable(ffb_sim_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(ffb_sim_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(ffb_sim_test PRIVATE RC_FFB_PREFLIGHT=1 RC_FFB_FAKE_MOTOR=1)
target_compile_options(ffb_sim_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME ffb_sim COMMAND ffb_sim_test)

add_executable(g29_watchdog_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_watchdog_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_watchdog_test PRIVATE RC_FFB_PREFLIGHT=1 RC_G29_WATCHDOG=1)
target_compile_options(g29_watchdog_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_watchdog COMMAND g29_watchdog_test)
add_executable(g29_led_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_led_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_led_test PRIVATE RC_FFB_PREFLIGHT=1 RC_G29_WATCHDOG=1 RC_G29_LED_SILENCE=1)
target_compile_options(g29_led_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_led COMMAND g29_led_test)

add_executable(g29_wd24_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_wd24_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_wd24_test PRIVATE RC_FFB_PREFLIGHT=1 RC_G29_WATCHDOG=1 RC_G29_WD24=1)
target_compile_options(g29_wd24_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_wd24 COMMAND g29_wd24_test)

add_test(NAME usb_diagnostic_json
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/usb_transport/check_json.py $<TARGET_FILE:usb_transport_test>)

# Candidate G27 raw decoder; synthetic layout only, not linked to firmware.
add_executable(g27_raw_test g27_raw_test.cpp)
target_include_directories(g27_raw_test PRIVATE ../../components/g27_raw/include)
target_compile_options(g27_raw_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g27_raw COMMAND g27_raw_test)

add_executable(g27_ffb_test g27_ffb_test.cpp)
target_include_directories(g27_ffb_test PRIVATE ../../components/g27_raw/include)
target_compile_options(g27_ffb_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g27_ffb COMMAND g27_ffb_test)

add_subdirectory(g27_input)

# G29 HID decoder tests (native)
add_executable(g29_input_test g29_input_test.cpp)
target_include_directories(g29_input_test PRIVATE ../../components/g29_input/include ../../components/contracts/include)
target_compile_options(g29_input_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_input COMMAND g29_input_test)

# CYD UI shared graphics engine tests (native)
add_executable(cyd_ui_test cyd_ui_test.cpp
    ../../components/cyd_ui/src/pages.cpp
    ../../components/cyd_ui/src/render.cpp
    ../../components/cyd_ui/src/canvas.cpp
    ../../components/wire/codec.cpp)
target_include_directories(cyd_ui_test PRIVATE ../../components/cyd_ui/include ../../components/wire/include ../../components/contracts/include)
target_compile_options(cyd_ui_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME cyd_ui COMMAND cyd_ui_test)

# CYD UART v5 link tests (native)
add_executable(uart_link_test uart_link_test.cpp
    ../../firmware/dashboard-cyd/main/uart_link.cpp
    ../../components/wire/codec.cpp)
target_include_directories(uart_link_test PRIVATE ../../firmware/dashboard-cyd/main ../../components/cyd_ui/include ../../components/wire/include ../../components/contracts/include)
target_compile_options(uart_link_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME uart_link COMMAND uart_link_test)

# Station S3 V1 integrated core tests (native)
add_executable(station_core_test station_core_test.cpp
    ../../components/station_core/src/station_core.cpp
    ../../components/wire/codec.cpp)
target_include_directories(station_core_test PRIVATE
    ../../components/station_core/include
    ../../components/g29_input/include
    ${USB_TRANSPORT}/include
    ../../components/wire/include
    ../../components/contracts/include)
target_compile_options(station_core_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME station_core COMMAND station_core_test)

add_subdirectory(usb_ffb_writer)

add_executable(g29_ramp_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_ramp_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_ramp_test PRIVATE RC_FFB_PREFLIGHT=1 RC_G29_WATCHDOG=1 G29_RAMP_QUAL=1)
target_compile_options(g29_ramp_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_ramp COMMAND g29_ramp_test)

add_executable(g29_ramp24_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_ramp24_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_ramp24_test PRIVATE RC_FFB_PREFLIGHT=1 RC_G29_WATCHDOG=1 G29_RAMP_QUAL=1 G29_RAMP24=1)
target_compile_options(g29_ramp24_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_ramp24 COMMAND g29_ramp24_test)

add_executable(g29_ramp24_v2_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_ramp24_v2_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_ramp24_v2_test PRIVATE RC_FFB_PREFLIGHT=1 RC_G29_WATCHDOG=1 G29_RAMP_QUAL=1 G29_RAMP24=1 G29_RAMP24_V2=1)
target_compile_options(g29_ramp24_v2_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_ramp24_v2 COMMAND g29_ramp24_v2_test)

add_executable(g29_supervised_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_supervised_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_supervised_test PRIVATE RC_FFB_PREFLIGHT=1 G29_FFB_SUPERVISED_V1=1)
target_compile_options(g29_supervised_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_supervised COMMAND g29_supervised_test)
add_executable(g29_supervised_v2_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_supervised_v2_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_supervised_v2_test PRIVATE RC_FFB_PREFLIGHT=1 G29_FFB_SUPERVISED_V1=1 G29_FFB_SUPERVISED_V2=1)
target_compile_options(g29_supervised_v2_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_supervised_v2 COMMAND g29_supervised_v2_test)
add_executable(g29_supervised_v3_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_supervised_v3_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_supervised_v3_test PRIVATE RC_FFB_PREFLIGHT=1 G29_FFB_SUPERVISED_V1=1 G29_FFB_SUPERVISED_V2=1 G29_FFB_SUPERVISED_V3=1)
target_compile_options(g29_supervised_v3_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_supervised_v3 COMMAND g29_supervised_v3_test)
add_executable(g29_supervised_v4_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_supervised_v4_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_supervised_v4_test PRIVATE RC_FFB_PREFLIGHT=1 G29_FFB_SUPERVISED_V1=1 G29_FFB_SUPERVISED_V4=1)
target_compile_options(g29_supervised_v4_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_supervised_v4 COMMAND g29_supervised_v4_test)

add_executable(g29_drive_v5_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_drive_v5_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_drive_v5_test PRIVATE RC_FFB_PREFLIGHT=1
  G29_FFB_SUPERVISED_V1=1 G29_FFB_SUPERVISED_V4=1 G29_FFB_DRIVE_V5=1)
target_compile_options(g29_drive_v5_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_v5 COMMAND g29_drive_v5_test)

add_executable(g29_drive_lease_test usb_transport/drive_lease_test.cpp)
target_include_directories(g29_drive_lease_test PRIVATE ${USB_TRANSPORT}/include)
target_compile_options(g29_drive_lease_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_lease COMMAND g29_drive_lease_test)
add_test(NAME g29_drive_console
  COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_g29_drive.py)

add_executable(g29_drive_console_test usb_transport/drive_console_test.cpp)
target_include_directories(g29_drive_console_test PRIVATE
  ${USB_TRANSPORT}/include ../../firmware/station-s3/main)
target_compile_definitions(g29_drive_console_test PRIVATE RC_FFB_PREFLIGHT=1
  G29_FFB_SUPERVISED_V1=1 G29_FFB_SUPERVISED_V4=1 G29_FFB_DRIVE_V5=1)
target_compile_options(g29_drive_console_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_station_console COMMAND g29_drive_console_test)

set(DRIVE51_FLAGS RC_FFB_PREFLIGHT=1 G29_FFB_SUPERVISED_V1=1
  G29_FFB_SUPERVISED_V4=1 G29_FFB_DRIVE_V5=1 G29_FFB_DRIVE_V5_1=1)
add_executable(g29_drive_v51_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_drive_v51_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_drive_v51_test PRIVATE ${DRIVE51_FLAGS})
target_compile_options(g29_drive_v51_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_v51 COMMAND g29_drive_v51_test)
add_executable(g29_drive_v51_console_test usb_transport/drive_console_test.cpp)
target_include_directories(g29_drive_v51_console_test PRIVATE
  ${USB_TRANSPORT}/include ../../firmware/station-s3/main)
target_compile_definitions(g29_drive_v51_console_test PRIVATE ${DRIVE51_FLAGS})
target_compile_options(g29_drive_v51_console_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_v51_console COMMAND g29_drive_v51_console_test)
add_test(NAME g29_last_summary
  COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_g29_last.py)

set(DRIVE52_FLAGS RC_FFB_PREFLIGHT=1 G29_FFB_SUPERVISED_V1=1
  G29_FFB_SUPERVISED_V4=1 G29_FFB_DRIVE_V5=1 G29_FFB_DRIVE_V5_1=1 G29_FFB_DRIVE_V5_2=1)
add_executable(g29_drive_v52_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_drive_v52_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_drive_v52_test PRIVATE ${DRIVE52_FLAGS})
target_compile_options(g29_drive_v52_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_v52 COMMAND g29_drive_v52_test)
add_executable(g29_drive_v52_console_test usb_transport/drive_console_test.cpp)
target_include_directories(g29_drive_v52_console_test PRIVATE
  ${USB_TRANSPORT}/include ../../firmware/station-s3/main)
target_compile_definitions(g29_drive_v52_console_test PRIVATE ${DRIVE52_FLAGS})
target_compile_options(g29_drive_v52_console_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_v52_console COMMAND g29_drive_v52_console_test)

set(DRIVE53_FLAGS RC_FFB_PREFLIGHT=1 G29_FFB_SUPERVISED_V1=1
  G29_FFB_SUPERVISED_V4=1 G29_FFB_DRIVE_V5=1 G29_FFB_DRIVE_V5_1=1 G29_FFB_DRIVE_V5_3=1)
add_executable(g29_drive_v53_test usb_transport/ffb_bench_test.cpp
  ${USB_TRANSPORT}/usb_transport.cpp ${USB_TRANSPORT}/usb_idf_host.cpp)
target_include_directories(g29_drive_v53_test PRIVATE usb_transport/fakes ${USB_TRANSPORT}/include)
target_compile_definitions(g29_drive_v53_test PRIVATE ${DRIVE53_FLAGS})
target_compile_options(g29_drive_v53_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_v53 COMMAND g29_drive_v53_test)
add_executable(g29_drive_v53_console_test usb_transport/drive_console_test.cpp)
target_include_directories(g29_drive_v53_console_test PRIVATE
  ${USB_TRANSPORT}/include ../../firmware/station-s3/main)
target_compile_definitions(g29_drive_v53_console_test PRIVATE ${DRIVE53_FLAGS})
target_compile_options(g29_drive_v53_console_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME g29_drive_v53_console COMMAND g29_drive_v53_console_test)
add_test(NAME g29_center_panel
  COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_g29_center.py)

add_subdirectory(prototype)
add_subdirectory(../integration/station station_d1)

# Native Linux simulations only. No device, serial port or radio configuration.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
  add_test(NAME d1_bench_and_steering
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/../integration/station_pwm_host/check_profiles.py)
  set_tests_properties(d1_bench_and_steering PROPERTIES TIMEOUT 600)
endif()
add_test(NAME d1_receiver_measurements
  COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/d1_direction)
