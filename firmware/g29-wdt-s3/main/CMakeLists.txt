idf_component_register(SRCS "main.cpp" "rtc_probe.c" INCLUDE_DIRS "."
  REQUIRES usb_transport esp_system esp_hw_support esp_timer nvs_flash esp_rom hal soc)
