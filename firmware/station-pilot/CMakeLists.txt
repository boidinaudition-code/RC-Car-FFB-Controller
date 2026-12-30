cmake_minimum_required(VERSION 3.16)
set(COMPONENTS main)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/safety")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(station_pilot_g29)
if(NOT IDF_TARGET STREQUAL "esp32s3" OR
   NOT "${IDF_VERSION_MAJOR}.${IDF_VERSION_MINOR}.${IDF_VERSION_PATCH}" STREQUAL "5.4.2")
  message(FATAL_ERROR "station-pilot requires ESP32-S3 and ESP-IDF 5.4.2")
endif()
