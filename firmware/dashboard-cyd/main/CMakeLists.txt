idf_component_register(SRCS "main.cpp" REQUIRES board_profile PRIV_REQUIRES esp_lcd esp_driver_spi esp_driver_gpio)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
