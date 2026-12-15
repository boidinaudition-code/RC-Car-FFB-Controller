# Store inerte sur PC uniquement : aucun SDK, service, runtime ou actionneur.
foreach(target store_test probe proof_test qualified_copy_test)
  add_executable(car_calibration_${target}
    ${target}.cpp ../../../firmware/car/main/car_calibration_store.cpp)
  target_include_directories(car_calibration_${target} PRIVATE
    ../../../firmware/car/main ../../../components/contracts/include
    ../../../components/settings/include ../settings)
  target_compile_options(car_calibration_${target} PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
  target_link_libraries(car_calibration_${target} PRIVATE Threads::Threads)
endforeach()
foreach(n RANGE 1 6)
  add_test(NAME qualified_S${n} COMMAND car_calibration_qualified_copy_test ${n})
  set_tests_properties(qualified_S${n} PROPERTIES TIMEOUT 10)
endforeach()
add_test(NAME car_calibration_store COMMAND car_calibration_store_test)
add_test(NAME car_calibration_proof COMMAND car_calibration_proof_test)
add_test(NAME car_calibration_files
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_probe.py
          $<TARGET_FILE:car_calibration_probe> ${CMAKE_CURRENT_BINARY_DIR})
set_tests_properties(car_calibration_store car_calibration_proof car_calibration_files PROPERTIES TIMEOUT 15)
