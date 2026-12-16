idf_component_register(SRCS "main.cpp" REQUIRES board_profile wire PRIV_REQUIRES esp_driver_uart esp_timer esp_hw_support)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
