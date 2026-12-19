idf_component_register(SRCS "main.cpp"
                       INCLUDE_DIRS "." "../../../components/contracts/include"
                       REQUIRES wire g29_input usb_transport station_core driver esp_timer nvs_flash)
