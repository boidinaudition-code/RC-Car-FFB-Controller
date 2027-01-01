idf_component_register(
    SRCS "src/st7789_panel.cpp"
    INCLUDE_DIRS "include"
    REQUIRES cyd_ui
    PRIV_REQUIRES esp_lcd esp_driver_spi esp_driver_gpio esp_hw_support freertos)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
# Limiter les chemins d'erreur aux sources du projet, indépendamment du PC.
target_compile_options(${COMPONENT_LIB} PRIVATE "-fmacro-prefix-map=${CMAKE_CURRENT_LIST_DIR}=station/components/${COMPONENT_NAME}")
