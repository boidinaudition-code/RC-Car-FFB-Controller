cmake_minimum_required(VERSION 3.16)
option(RC_PROTOTYPE "Car prototype with measured local profile and paired S3" OFF)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/board_profile")
if(RC_PROTOTYPE)
  list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/radio"
                                   "${CMAKE_CURRENT_LIST_DIR}/../../components/wire"
                                   "${CMAKE_CURRENT_LIST_DIR}/../../components/safety")
  set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.prototype")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(RC_PROTOTYPE "${RC_PROTOTYPE}")
project(car)
set(CMAKE_CXX_STANDARD 17)
