cmake_minimum_required(VERSION 3.16)
# Application autonome. Aucun profil de conduite et aucun fichier de clés compilé.
set(IDF_TARGET esp32s3 CACHE STRING "ESP32-S3 N16R8")
if(NOT IDF_TARGET STREQUAL "esp32s3" OR RC_CONTROLS_QUALIFIED OR RC_FFB_QUALIFIED)
  message(FATAL_ERROR "RC_PEDALS_BENCH requires an ESP32-S3 with the standalone G29 adapter and the V8 spring profile")
endif()
set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.prototype;sdkconfig.d1-bench")
foreach(component board_profile wire g29_input usb_transport radio ffb_model)
  list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/${component}")
endforeach()
set(EXCLUDE_COMPONENTS usb_ffb_writer)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(station-s3)

# RC_PROTOTYPE et RC_FFB_PREFLIGHT activent la bascule USB, le STOP
# d'initialisation du G29 et GET_REPORT. RC_FFB_QUALIFIED reste absent.
foreach(feature RC_PEDALS_BENCH RC_PROTOTYPE RC_FFB_PREFLIGHT RC_IMU_SPRING_V8)
  idf_build_set_property(COMPILE_DEFINITIONS ${feature}=1 APPEND)
endforeach()
foreach(key CONFIG_ESP_WIFI_NVS_ENABLED CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE
            CONFIG_ESP_PHY_INIT_DATA_IN_PARTITION)
  idf_build_get_config(enabled ${key})
  if(enabled)
    message(FATAL_ERROR "RC_PEDALS_BENCH forbids ${key}. Use a fresh SDKCONFIG")
  endif()
endforeach()
foreach(key CONFIG_ESP_PHY_ENABLE_USB CONFIG_ESP_INT_WDT CONFIG_ESP_TASK_WDT_EN
            CONFIG_ESP_TASK_WDT_INIT CONFIG_ESP_BROWNOUT_DET)
  idf_build_get_config(enabled ${key})
  if(NOT enabled)
    message(FATAL_ERROR "RC_PEDALS_BENCH requires ${key}. Use a fresh SDKCONFIG")
  endif()
endforeach()
