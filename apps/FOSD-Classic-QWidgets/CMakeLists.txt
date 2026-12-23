# Executable entry only; UI composition is provided by ui/.
add_executable(FOSD-Classic-QWidgets WIN32 main.cpp)
target_link_libraries(FOSD-Classic-QWidgets PRIVATE fosd_classic_application)
target_compile_definitions(FOSD-Classic-QWidgets PRIVATE FOSD_CLASSIC_VERSION="${FOSD_CLASSIC_VERSION}")
if(WIN32)
    string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" version_number "${FOSD_CLASSIC_VERSION}")
    string(REPLACE "." "," version_fields "${version_number}")
    configure_file(version.rc.in version.rc @ONLY)
    target_sources(FOSD-Classic-QWidgets PRIVATE FOSD-Classic-QWidgets.manifest
        "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
    fosd_deploy_vtk_runtime(FOSD-Classic-QWidgets)
    add_custom_command(TARGET FOSD-Classic-QWidgets POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:FOSD-Classic-QWidgets>/Updater"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/Updater/UpdateClient.ps1"
            "$<TARGET_FILE_DIR:FOSD-Classic-QWidgets>/Updater/UpdateClient.ps1"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/Updater/Updater.Core.psm1"
            "$<TARGET_FILE_DIR:FOSD-Classic-QWidgets>/Updater/Updater.Core.psm1"
        VERBATIM)
    set_target_properties(FOSD-Classic-QWidgets PROPERTIES
        VS_DEBUGGER_ENVIRONMENT
            "PATH=${FOSD_VISUALIZATION_VTK_RUNTIME_DIR};${FOSD_QT_ROOT}/bin;%PATH%")
endif()
