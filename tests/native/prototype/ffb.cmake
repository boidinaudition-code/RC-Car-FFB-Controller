# Real USB state machine, fake IDF driver, both production build switches.
set(ffb_root "${CMAKE_CURRENT_LIST_DIR}/../../..")
foreach(qualified IN ITEMS 0 1)
  set(ffb_target prototype_ffb_${qualified})
  add_executable(${ffb_target}
    "${ffb_root}/tests/native/usb_transport/ffb_bench_test.cpp"
    "${ffb_root}/components/usb_transport/usb_transport.cpp"
    "${ffb_root}/components/usb_transport/usb_idf_host.cpp"
    "${ffb_root}/components/safety/safety.cpp"
    "${ffb_root}/components/ffb_model/model.cpp")
  target_include_directories(${ffb_target} PRIVATE
    "${ffb_root}/tests/native/usb_transport/fakes"
    "${ffb_root}/components/usb_transport/include"
    "${ffb_root}/components/safety/include"
    "${ffb_root}/components/radio/include"
    "${ffb_root}/components/wire/include"
    "${ffb_root}/components/ffb_model/include"
    "${ffb_root}/components/contracts/include"
    "${ffb_root}/firmware/station-s3/main")
  target_compile_definitions(${ffb_target} PRIVATE RC_PROTOTYPE=1 RC_FFB_PREFLIGHT=1 RC_FFB_QUALIFIED=${qualified})
  target_compile_options(${ffb_target} PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
  add_test(NAME ${ffb_target} COMMAND ${ffb_target})
endforeach()
