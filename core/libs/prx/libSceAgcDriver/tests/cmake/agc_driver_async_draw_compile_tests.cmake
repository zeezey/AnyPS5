if(BUILD_TESTING)
    add_test(NAME agc_driver_async_draw_compile_enabled COMMAND agc_driver_async_draw_compile_tests)
    set_tests_properties(agc_driver_async_draw_compile_enabled PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_COMPUTE_WORDS=0" SKIP_RETURN_CODE 77 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_small_pipeline COMMAND agc_driver_async_draw_compile_tests)
    set_tests_properties(agc_driver_async_draw_compile_small_pipeline PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_ASYNC_DRAW_COMPILE=1" SKIP_RETURN_CODE 77 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_no_wait COMMAND agc_driver_async_draw_compile_tests)
    set_tests_properties(agc_driver_async_draw_compile_no_wait PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_DISPATCH_WAIT_MS=0" SKIP_RETURN_CODE 77 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_skip_pipeline COMMAND agc_driver_async_draw_compile_tests)
    set_tests_properties(agc_driver_async_draw_compile_skip_pipeline PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_COMPUTE_WORDS=0;APS5_ASYNC_COMPUTE_WAIT_MS=0" SKIP_RETURN_CODE 77 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_disabled COMMAND agc_driver_async_draw_compile_tests)
    set_tests_properties(agc_driver_async_draw_compile_disabled PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1" SKIP_RETURN_CODE 77 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_busy_default COMMAND agc_driver_async_draw_compile_tests --busy-pool-skips)
    set_tests_properties(agc_driver_async_draw_compile_busy_default PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_COMPUTE_WORDS=0" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_busy_default_small_pipeline COMMAND agc_driver_async_draw_compile_tests --busy-pool-skips)
    set_tests_properties(agc_driver_async_draw_compile_busy_default_small_pipeline PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_busy_dispatch_wait_60000 COMMAND agc_driver_async_draw_compile_tests --busy-pool-skips)
    set_tests_properties(agc_driver_async_draw_compile_busy_dispatch_wait_60000 PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_COMPUTE_WORDS=0;APS5_ASYNC_DISPATCH_WAIT_MS=60000" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_busy_wait_ready_0 COMMAND agc_driver_async_draw_compile_tests --busy-pool-skips)
    set_tests_properties(agc_driver_async_draw_compile_busy_wait_ready_0 PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_COMPUTE_WORDS=0;APS5_ASYNC_DISPATCH_WAIT_READY=0" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_busy_wait_ready COMMAND agc_driver_async_draw_compile_tests --busy-pool-runs)
    set_tests_properties(agc_driver_async_draw_compile_busy_wait_ready PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_COMPUTE_WORDS=0;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_busy_wait_ready_small_pipeline COMMAND agc_driver_async_draw_compile_tests --busy-pool-runs)
    set_tests_properties(agc_driver_async_draw_compile_busy_wait_ready_small_pipeline PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_busy_wait_ready_caps_0 COMMAND agc_driver_async_draw_compile_tests --busy-pool-runs)
    set_tests_properties(agc_driver_async_draw_compile_busy_wait_ready_caps_0 PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_COMPUTE_WORDS=0;APS5_ASYNC_DISPATCH_WAIT_READY=1;APS5_ASYNC_DISPATCH_WAIT_MS=0;APS5_ASYNC_COMPUTE_WAIT_MS=0" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_sync_busy COMMAND agc_driver_async_draw_compile_tests --busy-pool-runs)
    set_tests_properties(agc_driver_async_draw_compile_sync_busy PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_wait_ready_sync COMMAND agc_driver_async_draw_compile_tests --busy-pool-runs)
    set_tests_properties(agc_driver_async_draw_compile_wait_ready_sync PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_wait_ready_failed_build COMMAND agc_driver_async_draw_compile_tests --wait-ready-failed-build)
    set_tests_properties(agc_driver_async_draw_compile_wait_ready_failed_build PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_wait_ready_failed_create COMMAND agc_driver_async_draw_compile_tests --wait-ready-failed-create)
    set_tests_properties(agc_driver_async_draw_compile_wait_ready_failed_create PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_COMPUTE_WORDS=0;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_wait_ready_failed_preparation COMMAND agc_driver_async_draw_compile_tests --wait-ready-failed-preparation)
    set_tests_properties(agc_driver_async_draw_compile_wait_ready_failed_preparation PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_PREBUILD_THREADS=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_wait_ready_draw_skipped COMMAND agc_driver_async_draw_compile_tests --wait-ready-draw-skipped)
    set_tests_properties(agc_driver_async_draw_compile_wait_ready_draw_skipped PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_wait_ready_look_ahead COMMAND agc_driver_async_draw_compile_tests --wait-ready-look-ahead)
    set_tests_properties(agc_driver_async_draw_compile_wait_ready_look_ahead PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_ASYNC_DRAW_COMPILE=1;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_test(NAME agc_driver_async_draw_compile_wait_ready_still_waiting COMMAND agc_driver_async_draw_compile_tests --wait-ready-still-waiting)
    set_tests_properties(agc_driver_async_draw_compile_wait_ready_still_waiting PROPERTIES ENVIRONMENT "ANYPS5_NO_SHADER_CACHE=1;APS5_ASYNC_DISPATCH_WAIT_READY=1" SKIP_RETURN_CODE 77 TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    if(WIN32)
        set_tests_properties(
            agc_driver_async_draw_compile_enabled
            agc_driver_async_draw_compile_small_pipeline
            agc_driver_async_draw_compile_no_wait
            agc_driver_async_draw_compile_skip_pipeline
            agc_driver_async_draw_compile_disabled
            agc_driver_async_draw_compile_busy_default
            agc_driver_async_draw_compile_busy_default_small_pipeline
            agc_driver_async_draw_compile_busy_dispatch_wait_60000
            agc_driver_async_draw_compile_busy_wait_ready_0
            agc_driver_async_draw_compile_busy_wait_ready
            agc_driver_async_draw_compile_busy_wait_ready_small_pipeline
            agc_driver_async_draw_compile_busy_wait_ready_caps_0
            agc_driver_async_draw_compile_sync_busy
            agc_driver_async_draw_compile_wait_ready_sync
            agc_driver_async_draw_compile_wait_ready_failed_build
            agc_driver_async_draw_compile_wait_ready_failed_create
            agc_driver_async_draw_compile_wait_ready_failed_preparation
            agc_driver_async_draw_compile_wait_ready_draw_skipped
            agc_driver_async_draw_compile_wait_ready_look_ahead
            agc_driver_async_draw_compile_wait_ready_still_waiting
            PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:libc>")
    endif()
endif()
