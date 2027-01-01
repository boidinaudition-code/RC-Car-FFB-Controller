idf_component_register(SRCS "usb_transport.cpp" "usb_diagnostic.cpp" "usb_idf_host.cpp" "usb_runtime.cpp"
  INCLUDE_DIRS "include" "../contracts/include"
  REQUIRES usb esp_driver_uart esp_timer board_profile
  PRIV_REQUIRES hal esp_app_format)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
# Limiter les chemins d'erreur aux sources du projet, indépendamment du PC.
target_compile_options(${COMPONENT_LIB} PRIVATE "-fmacro-prefix-map=${CMAKE_CURRENT_LIST_DIR}=station/components/${COMPONENT_NAME}")
