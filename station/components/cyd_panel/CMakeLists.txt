idf_component_register(
    SRCS "src/st7789_panel.cpp"
    INCLUDE_DIRS "include"
    REQUIRES cyd_ui
    PRIV_REQUIRES esp_lcd esp_driver_spi esp_driver_gpio esp_hw_support freertos)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
