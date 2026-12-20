cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/board_profile"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/usb_transport")
# Reuse only the passive LED profile and its OUT allowlist.
set(RC_G29_LED_SILENCE ON)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(g29_wdt_s3_qual)
if(NOT IDF_TARGET STREQUAL "esp32s3")
  message(FATAL_ERROR "ESP32-S3 only")
endif()
idf_build_set_property(COMPILE_DEFINITIONS RC_FFB_PREFLIGHT=1 APPEND)
idf_build_set_property(COMPILE_DEFINITIONS RC_G29_WATCHDOG=1 APPEND)
idf_build_set_property(COMPILE_DEFINITIONS RC_G29_LED_SILENCE=1 APPEND)
