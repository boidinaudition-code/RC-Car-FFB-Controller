set(USB_FFB_WRITER_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../firmware/station-s3/components/usb_ffb_writer/usb_ffb_writer.cpp
)
set(USB_FFB_WRITER_INC
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../firmware/station-s3/components/usb_ffb_writer/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../components/g27_raw/include
)

add_executable(usb_ffb_writer_test
    ${CMAKE_CURRENT_SOURCE_DIR}/usb_ffb_writer_test.cpp
    ${USB_FFB_WRITER_SRC}
)
target_include_directories(usb_ffb_writer_test PRIVATE ${USB_FFB_WRITER_INC})
target_compile_options(usb_ffb_writer_test PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME usb_ffb_writer COMMAND usb_ffb_writer_test)
