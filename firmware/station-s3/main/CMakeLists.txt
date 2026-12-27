if(RC_PROTOTYPE)
  set(station_storage nvs_flash)
  if(RC_D1_RADIO_BENCH)
    set(station_storage "")
  endif()
  idf_component_register(SRCS "proto_station.cpp" "supervision_rtc.c"
                         INCLUDE_DIRS "." "../../../components/contracts/include"
                         REQUIRES ffb_model wire g29_input usb_transport station_core driver esp_timer
                                  ${station_storage} esp_system esp_hw_support hal soc radio safety)
  return()
endif()
set(station_sources "main.cpp")
if(G29_FFB_SUPERVISED_V1)
  list(APPEND station_sources "supervision.cpp" "supervision_rtc.c")
endif()
idf_component_register(SRCS ${station_sources}
                       INCLUDE_DIRS "." "../../../components/contracts/include"
                       REQUIRES ffb_model wire g29_input usb_transport station_core driver esp_timer nvs_flash esp_system esp_hw_support hal soc)
