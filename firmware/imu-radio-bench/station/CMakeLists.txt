cmake_minimum_required(VERSION 3.16)
include(${CMAKE_CURRENT_LIST_DIR}/../bench.cmake)
project(station_imu_radio_bench)
idf_build_set_property(COMPILE_DEFINITIONS RC_ISOLATED_IMU_BENCH APPEND)