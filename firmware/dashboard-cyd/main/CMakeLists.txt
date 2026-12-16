idf_component_register(SRCS "main.cpp" "../components/display/canvas.cpp"
    INCLUDE_DIRS "../components/display/include"
    REQUIRES board_profile wire
    PRIV_REQUIRES esp_lcd esp_driver_spi esp_driver_gpio esp_driver_uart esp_timer esp_hw_support)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
