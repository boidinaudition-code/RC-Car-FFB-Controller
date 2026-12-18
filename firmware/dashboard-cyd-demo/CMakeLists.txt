cmake_minimum_required(VERSION 3.16)
set(COMPONENTS main)
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../components/board_profile"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/wire"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/cyd_ui"
    "${CMAKE_CURRENT_LIST_DIR}/../../components/cyd_panel")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(dashboard_cyd_demo)
set(CMAKE_CXX_STANDARD 17)
