# Build and run the core regression suite without the GUI or simulators.
add_custom_target(fosd_fast_tests)

function(fosd_add_test name tier)
    add_executable(${name} ${ARGN})

    target_link_libraries(${name}
        PRIVATE
            Qt6::Test
    )

    # QTEST_MAIN provides main(); the executable must stay a console app so the
    # test output is visible and CTest can capture it.
    set_target_properties(${name} PROPERTIES WIN32_EXECUTABLE OFF)

    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "${tier}" TIMEOUT 60)
    if(tier STREQUAL "fast")
        add_dependencies(fosd_fast_tests ${name})
    endif()
endfunction()

fosd_add_test(test_config fast config_tests.cpp)
target_link_libraries(test_config PRIVATE fosd_config)
fosd_add_test(test_logging fast logging_tests.cpp)
target_link_libraries(test_logging PRIVATE fosd_logging fosd_parameters)
add_executable(fosd_crash_probe crash_probe.cpp)
target_link_libraries(fosd_crash_probe PRIVATE fosd_logging Qt6::Core)
set_target_properties(fosd_crash_probe PROPERTIES WIN32_EXECUTABLE OFF)
fosd_add_test(test_crash_dump integration crash_dump_tests.cpp)
target_link_libraries(test_crash_dump PRIVATE fosd_logging)
add_dependencies(test_crash_dump fosd_crash_probe)
target_compile_definitions(test_crash_dump PRIVATE FOSD_CRASH_PROBE_PATH="$<TARGET_FILE:fosd_crash_probe>")
fosd_add_test(test_parameters fast parameters_tests.cpp)
target_link_libraries(test_parameters PRIVATE fosd_parameters fosd_communication fosd_calculation)
target_compile_definitions(test_parameters PRIVATE FOSD_PARAMETER_TEMPLATE_SOURCE="${PROJECT_SOURCE_DIR}/src/config/core-defaults.ini")

fosd_add_test(test_communication integration communication_tests.cpp)
target_link_libraries(test_communication PRIVATE fosd_communication)

fosd_add_test(test_packet_decoders fast packet_decoder_tests.cpp)
target_link_libraries(test_packet_decoders PRIVATE fosd_communication)

fosd_add_test(test_protocol fast protocol_tests.cpp)
target_link_libraries(test_protocol PRIVATE fosd_protocol)

fosd_add_test(test_imu_acquisition fast imu_acquisition_tests.cpp)
target_link_libraries(test_imu_acquisition PRIVATE fosd_protocol)

# Both JCS formats share a test runner while retaining their direct parser cases.
fosd_add_test(test_jcs_parsers fast jcs_parser_tests.cpp)
target_link_libraries(test_jcs_parsers PRIVATE fosd_protocol)

fosd_add_test(test_serial_wavelength_parser fast serial_wavelength_parser_tests.cpp)
target_link_libraries(test_serial_wavelength_parser PRIVATE fosd_calculation fosd_protocol)

fosd_add_test(test_calculation fast calculation_tests.cpp)
target_link_libraries(test_calculation PRIVATE fosd_calculation fosd_protocol)
fosd_add_test(test_deformation_weights fast deformation_weights_tests.cpp)
target_link_libraries(test_deformation_weights PRIVATE fosd_calculation)

fosd_add_test(test_imu_membrane fast imu_membrane_tests.cpp)
target_link_libraries(test_imu_membrane PRIVATE fosd_calculation)
target_compile_definitions(test_imu_membrane PRIVATE FOSD_MEMBRANE_STL_PATH="${PROJECT_SOURCE_DIR}/data/model/imu_membrane_1000x1000mm.stl")

fosd_add_test(test_storage fast storage_tests.cpp)
target_link_libraries(test_storage PRIVATE fosd_calculation fosd_protocol)

fosd_add_test(test_replay fast replay_tests.cpp)
target_link_libraries(test_replay PRIVATE fosd_replay fosd_calculation fosd_protocol)

# Real loopback UDP/TCP -> decoder -> MP parser -> calibration/HYY -> storage.
fosd_add_test(test_end_to_end integration end_to_end_tests.cpp)
target_link_libraries(test_end_to_end PRIVATE fosd_calculation fosd_protocol)

# Opt-in because the trimmed SDK has no runtime DLLs; no OpenGL context is
# needed, but a full matching VTK runtime must be provided on PATH.
if(FOSD_BUILD_VISUALIZATION_TESTS)
    fosd_add_test(test_visualization visualization visualization_tests.cpp)
    target_link_libraries(test_visualization PRIVATE fosd_visualization)
    fosd_add_test(test_gpu_deformation visualization gpu_deformation_tests.cpp)
    target_link_libraries(test_gpu_deformation PRIVATE fosd_visualization)
    fosd_add_test(test_gpu_scalar_color visualization gpu_scalar_color_tests.cpp)
    target_link_libraries(test_gpu_scalar_color PRIVATE fosd_visualization fosd_calculation)
    fosd_add_test(test_gpu_interaction visualization gpu_interaction_tests.cpp)
    target_link_libraries(test_gpu_interaction PRIVATE fosd_visualization fosd_calculation)
    fosd_add_test(test_keypoint_interaction visualization keypoint_interaction_tests.cpp)
    target_link_libraries(test_keypoint_interaction PRIVATE fosd_visualization)
    fosd_add_test(test_scene_environment visualization scene_environment_tests.cpp)
    target_link_libraries(test_scene_environment PRIVATE fosd_visualization)
endif()
