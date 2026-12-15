set(COMPONENTS main esp_psram)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/main" "${CMAKE_CURRENT_LIST_DIR}/../../components" "${CMAKE_CURRENT_LIST_DIR}/../car/components/imu")
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/../car/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/../car/bench/sdkconfig.defaults")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)