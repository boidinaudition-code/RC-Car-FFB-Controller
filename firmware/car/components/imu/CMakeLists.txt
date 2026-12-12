idf_component_register(SRCS "imu.cpp" "calibration.cpp" "service.cpp" "idf_i2c.cpp"
    INCLUDE_DIRS "include" "../../../../components/contracts/include"
    REQUIRES esp_driver_i2c board_profile)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
