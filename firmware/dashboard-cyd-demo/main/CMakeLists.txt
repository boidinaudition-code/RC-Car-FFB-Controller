idf_component_register(
    SRCS "main.cpp" "demo_source.cpp"
    INCLUDE_DIRS "."
    REQUIRES board_profile wire cyd_ui cyd_panel
    PRIV_REQUIRES esp_driver_uart esp_timer freertos)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
