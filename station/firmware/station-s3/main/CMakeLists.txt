idf_component_register(SRCS "main.cpp" "supervision_rtc.c" "provision.cpp"
    INCLUDE_DIRS "." "../../../components/contracts/include"
    REQUIRES ffb_model board_profile wire g29_input usb_transport driver esp_timer esp_system esp_hw_support
             hal soc nvs_flash radio esp_wifi esp_event esp_netif esp_partition)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
