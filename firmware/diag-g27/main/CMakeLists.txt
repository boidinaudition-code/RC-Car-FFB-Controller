idf_component_register(SRCS "main.cpp" REQUIRES board_profile usb_transport)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
