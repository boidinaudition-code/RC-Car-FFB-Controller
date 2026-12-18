# IDF component registration (firmware build).
idf_component_register(
    SRCS "usb_ffb_writer.cpp"
    INCLUDE_DIRS "include"
    REQUIRES ""
)

# Host-only static library for native unit tests.
# Guard prevents this block from running under IDF CMake.
if(NOT ESP_PLATFORM)
    add_library(usb_ffb_writer_host STATIC usb_ffb_writer.cpp)
    target_include_directories(usb_ffb_writer_host PUBLIC
        include
        ../../../../components/g27_raw/include
    )
    target_compile_options(usb_ffb_writer_host PRIVATE
        -Wall -Wextra -Werror -pedantic -UNDEBUG
    )
endif()
