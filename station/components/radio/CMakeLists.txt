idf_component_register(SRCS "session.cpp" "esp_now_backend.cpp" INCLUDE_DIRS "include"
                       REQUIRES wire esp_wifi esp_timer esp_hw_support
                       PRIV_REQUIRES esp_event esp_netif)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror -pedantic)
