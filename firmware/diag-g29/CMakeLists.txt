cmake_minimum_required(VERSION 3.16)
set(COMPONENTS main)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/board_profile"
                         "${CMAKE_CURRENT_LIST_DIR}/../../components/usb_transport")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(diag_g29_passive)
