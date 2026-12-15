# Store inerte sur PC uniquement : aucun SDK, service, runtime ou actionneur.
foreach(target store_test probe proof_test qualified_copy_test correlation_test)
  add_executable(car_calibration_${target}
    ${target}.cpp ../../../firmware/car/main/car_calibration_store.cpp)
  target_include_directories(car_calibration_${target} PRIVATE
    ../../../firmware/car/main ../../../components/contracts/include
    ../../../components/settings/include ../settings)
  target_compile_options(car_calibration_${target} PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
  target_link_libraries(car_calibration_${target} PRIVATE Threads::Threads)
endforeach()
target_link_libraries(car_calibration_correlation_test PRIVATE imu_under_test)
add_test(NAME car_calibration_correlation COMMAND car_calibration_correlation_test)
set_tests_properties(car_calibration_correlation PROPERTIES TIMEOUT 15)
set(display ../../../firmware/dashboard-cyd/components/display)
add_executable(notice_e2e notice_e2e.cpp ../../../firmware/car/main/car_calibration_store.cpp
  ../../../components/safety/safety.cpp ${display}/render.cpp ${display}/canvas.cpp)
target_include_directories(notice_e2e PRIVATE ../../../firmware/car/main ../../../components/settings/include
  ../../../components/safety/include ../settings ${display}/include)
target_link_libraries(notice_e2e PRIVATE imu_under_test wire_codec Threads::Threads)
target_compile_options(notice_e2e PRIVATE -Wall -Wextra -Werror -pedantic -UNDEBUG)
add_test(NAME diagnostic_volant_e2e COMMAND notice_e2e)
foreach(region reason remote)
  add_test(NAME diagnostic_pixels_${region} COMMAND notice_e2e ${region})
endforeach()
target_compile_definitions(car_calibration_qualified_copy_test PRIVATE RC_NATIVE_S4 RC_NATIVE_S6)
# Instrumentation ELF du seul binaire hôte ; aucune substitution du mutex.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SIZEOF_VOID_P EQUAL 8)
  target_compile_definitions(car_calibration_qualified_copy_test PRIVATE RC_S4_ELF_COUNTERS)
  foreach(sym pthread_mutex_trylock malloc calloc realloc aligned_alloc posix_memalign
      _Znwm _Znam _ZnwmSt11align_val_t _ZnamSt11align_val_t
      _ZnwmRKSt9nothrow_t _ZnamRKSt9nothrow_t
      _ZnwmSt11align_val_tRKSt9nothrow_t _ZnamSt11align_val_tRKSt9nothrow_t)
    target_link_options(car_calibration_qualified_copy_test PRIVATE "LINKER:--wrap=${sym}")
  endforeach()
endif()
foreach(n RANGE 1 6)
  add_test(NAME qualified_S${n} COMMAND car_calibration_qualified_copy_test ${n})
  set_tests_properties(qualified_S${n} PROPERTIES TIMEOUT 10)
endforeach()
# Allocateur process-global : deux processus frais, même témoin sans limite.
foreach(mode observed silent)
  add_test(NAME qualified_S6_incarnation_${mode} COMMAND car_calibration_qualified_copy_test 6 ${mode})
  set_tests_properties(qualified_S6_incarnation_${mode} PROPERTIES TIMEOUT 10)
endforeach()
add_test(NAME car_calibration_store COMMAND car_calibration_store_test)
add_test(NAME car_calibration_proof COMMAND car_calibration_proof_test)
add_test(NAME car_calibration_files
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_probe.py
          $<TARGET_FILE:car_calibration_probe> ${CMAKE_CURRENT_BINARY_DIR})
set_tests_properties(car_calibration_store car_calibration_proof car_calibration_files PROPERTIES TIMEOUT 15)
