cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/board_profile"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/wire"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/g29_input"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/usb_transport"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/station_core")

set(EXCLUDE_COMPONENTS usb_ffb_writer)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(station-s3)
