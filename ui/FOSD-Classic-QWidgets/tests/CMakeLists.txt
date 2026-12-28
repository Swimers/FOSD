add_executable(test_update_features update_features_tests.cpp)
target_link_libraries(test_update_features PRIVATE fosd_classic_widgets fosd_logging fosd_parameters Qt6::Test Qt6::Core5Compat)
add_test(NAME test_update_features COMMAND test_update_features -o update-features-test.txt,txt -o -,txt)
set_tests_properties(test_update_features PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_FONTDIR=$ENV{WINDIR}/Fonts"
    LABELS desktop
    TIMEOUT 30)
if(TARGET Qt6::QOffscreenIntegrationPlugin)
    set_property(TEST test_update_features APPEND PROPERTY ENVIRONMENT
        "QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QOffscreenIntegrationPlugin>")
endif()

if(TARGET fosd_classic_application)
    add_executable(test_workbench_model workbench_model_tests.cpp workbench_test_packets.h)
    target_link_libraries(test_workbench_model PRIVATE fosd_classic_model fosd_classic_presenters Qt6::Test)
    add_test(NAME test_workbench_model COMMAND test_workbench_model)
    set_tests_properties(test_workbench_model PROPERTIES LABELS integration TIMEOUT 60)

    add_executable(test_workbench_markers workbench_marker_tests.cpp)
    target_link_libraries(test_workbench_markers PRIVATE fosd_classic_model
        fosd_classic_widgets fosd_classic_presenters Qt6::Test)
    add_test(NAME test_workbench_markers COMMAND test_workbench_markers)

    add_executable(test_workbench_main workbench_main_tests.cpp)
    target_link_libraries(test_workbench_main PRIVATE fosd_classic_application Qt6::Test)
    add_test(NAME test_workbench_main COMMAND test_workbench_main -o workbench-main-test.txt,txt -o -,txt)
    set_tests_properties(test_workbench_markers test_workbench_main PROPERTIES
        LABELS desktop RESOURCE_LOCK fosd_desktop TIMEOUT 120)
endif()
