cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/ffb_model"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/board_profile"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/wire"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/g29_input"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/usb_transport"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/station_core")

set(EXCLUDE_COMPONENTS usb_ffb_writer)
option(RC_FFB_PREFLIGHT "Build isolated FFB bench qualification (bounded USB output)" OFF)

option(RC_G29_WATCHDOG "USB-only G29 watchdog observation, disconnect 24V" OFF)
option(RC_G29_WD24 "Powered G29 watchdog observation, no force" OFF)
option(RC_G29_LED_SILENCE "G29 LED HID silence with SOF, 24 V disconnected" OFF)
if(RC_G29_LED_SILENCE)
  if(RC_G29_WD24 OR RC_G29_WATCHDOG OR NOT IDF_TARGET STREQUAL "esp32s3")
    message(FATAL_ERROR "LED requires isolated ESP32-S3 build")
  endif()
  set(RC_G29_WATCHDOG ON)
endif()
if(RC_G29_WD24 AND RC_G29_WATCHDOG)
  message(FATAL_ERROR "Select only one G29 watchdog profile")
endif()
if(RC_G29_WD24)
  set(RC_G29_WATCHDOG ON)
endif()
if(RC_G29_WATCHDOG)
  set(RC_FFB_PREFLIGHT ON)
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(station-s3)
if(RC_FFB_PREFLIGHT)
  idf_build_set_property(COMPILE_DEFINITIONS RC_FFB_PREFLIGHT=1 APPEND)
endif()
if(RC_G29_WATCHDOG)
  idf_build_set_property(COMPILE_DEFINITIONS RC_G29_WATCHDOG=1 APPEND)
endif()
if(RC_G29_WD24)
  idf_build_set_property(COMPILE_DEFINITIONS RC_G29_WD24=1 APPEND)
endif()
if(RC_G29_LED_SILENCE)
  idf_build_set_property(COMPILE_DEFINITIONS RC_G29_LED_SILENCE=1 APPEND)
endif()
