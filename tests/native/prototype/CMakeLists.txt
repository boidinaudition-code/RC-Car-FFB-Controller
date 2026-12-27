set(root "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(car "${root}/firmware/car")
set(components "${root}/components")
set(common "${components}/radio/session.cpp" "${components}/wire/codec.cpp"
           "${components}/safety/safety.cpp")
set(imu "${car}/main/car_calibration_store.cpp" "${car}/components/imu/imu.cpp"
        "${car}/components/imu/calibration.cpp")
find_package(Threads REQUIRED)
function(prototype_test name)
  add_executable(prototype_${name} "${name}_test.cpp" ${ARGN})
  target_include_directories(prototype_${name} PRIVATE "${root}/firmware/station-s3/main"
    "${root}/firmware/dashboard-cyd/main" "${car}/main" "${car}/components/imu/include")
  foreach(component IN ITEMS contracts settings radio safety wire cyd_ui station_core g29_input usb_transport)
    target_include_directories(prototype_${name} PRIVATE "${components}/${component}/include")
  endforeach()
  target_compile_options(prototype_${name} PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
  target_link_libraries(prototype_${name} PRIVATE Threads::Threads)
  add_test(NAME prototype_${name} COMMAND prototype_${name})
endfunction()

prototype_test(control ${common})
prototype_test(system ${common})
prototype_test(car "${components}/safety/safety.cpp")
prototype_test(imu ${imu})
prototype_test(imu_flow ${imu} ${common})
prototype_test(wizard "${root}/firmware/dashboard-cyd/main/uart_link.cpp"
   "${components}/station_core/src/station_core.cpp" "${components}/wire/codec.cpp"
   "${components}/cyd_ui/src/pages.cpp" "${components}/cyd_ui/src/render.cpp"
   "${components}/cyd_ui/src/canvas.cpp")
include(ffb.cmake)
foreach(script IN ITEMS pair car_config check)
  add_test(NAME prototype_${script} COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/${script}_test.py")
endforeach()
