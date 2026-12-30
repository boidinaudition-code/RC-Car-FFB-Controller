set(shared "../../../components")
# Deliberately omit the historical IDF backend, runtime, radio and NVS.
idf_component_register(SRCS "main.cpp" "${shared}/usb_transport/usb_transport.cpp"
                            "${shared}/station_core/src/station_core.cpp"
  INCLUDE_DIRS "../include" "../../station-s3/main"
               "${shared}/usb_transport/include" "${shared}/g29_input/include"
               "${shared}/station_core/include" "${shared}/contracts/include"
               "${shared}/radio/include" "${shared}/wire/include"
  REQUIRES usb esp_timer esp_psram safety)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
