if(RC_PROTOTYPE)
  idf_component_register(SRCS "proto_runtime.cpp" "proto_pwm.cpp" "proto_vehicle.cpp"
                              "proto_imu.cpp" "car_calibration_store.cpp"
                         INCLUDE_DIRS "../../../components/settings/include"
                                      "../../../components/contracts/include"
                         REQUIRES board_profile imu radio wire safety nvs_flash esp_system
                                  esp_timer esp_hw_support esp_driver_gpio esp_driver_rmt)
  include("${CMAKE_CURRENT_LIST_DIR}/../../../components/radio/prototype.cmake")
  rc_local_include(${COMPONENT_LIB})
else()
  idf_component_register(SRCS "main.cpp" REQUIRES board_profile)
endif()
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
