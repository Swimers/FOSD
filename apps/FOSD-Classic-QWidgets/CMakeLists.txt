# UI composition is provided by ui/. On Windows the root EXE only loads
# the application DLL, so Qt and VTK can live outside the executable directory.
if(WIN32)
    set(_deploy "${CMAKE_BINARY_DIR}/deploy/$<CONFIG>")
    add_library(fosd_classic_runtime SHARED main.cpp)
    set_target_properties(fosd_classic_runtime PROPERTIES
        OUTPUT_NAME FOSD-Classic-Application
        RUNTIME_OUTPUT_DIRECTORY "${_deploy}/lib")
    target_compile_definitions(fosd_classic_runtime PRIVATE FOSD_CLASSIC_RUNTIME_DLL)

    add_executable(FOSD-Classic-QWidgets WIN32 launcher.cpp FOSD-Classic-QWidgets.manifest)
    target_link_libraries(FOSD-Classic-QWidgets PRIVATE user32)
    set_target_properties(FOSD-Classic-QWidgets PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        RUNTIME_OUTPUT_DIRECTORY "${_deploy}"
        VS_DEBUGGER_WORKING_DIRECTORY "${_deploy}")

    get_target_property(_qt_core Qt5::Core IMPORTED_LOCATION_RELEASE)
    get_filename_component(_qt_bin "${_qt_core}" DIRECTORY)
    if(NOT EXISTS "${_qt_bin}/windeployqt.exe")
        message(FATAL_ERROR "windeployqt.exe is required in the Qt bin directory: ${_qt_bin}")
    endif()
    add_custom_target(fosd_classic_deploy
        COMMAND ${CMAKE_COMMAND}
            "-DVtkDirectory=${FOSD_VISUALIZATION_VTK_RUNTIME_DIR}"
            "-DLibraryDirectory=${_deploy}/lib"
            "-DDeployDebug=$<CONFIG:Debug>"
            "-DQtBin=${_qt_bin}"
            "-DAppLibrary=$<TARGET_FILE:fosd_classic_runtime>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/DeployRuntime.cmake"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_deploy}/config" "${_deploy}/Updater"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/qt.conf" "${_deploy}/qt.conf"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/src/config/core-defaults.ini" "${_deploy}/config/core-defaults.ini"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/Updater/UpdateClient.ps1"
            "${CMAKE_SOURCE_DIR}/Updater/Updater.Core.psm1" "${_deploy}/Updater"
        DEPENDS fosd_classic_runtime
        COMMENT "Deploying FOSD Qt and VTK libraries into deploy/$<CONFIG>/lib"
        VERBATIM)
    add_dependencies(FOSD-Classic-QWidgets fosd_classic_deploy)
    set(_app_runtime fosd_classic_runtime)
else()
    add_executable(FOSD-Classic-QWidgets main.cpp)
    set(_app_runtime FOSD-Classic-QWidgets)
endif()

target_link_libraries(${_app_runtime} PRIVATE fosd_classic_application)
target_compile_definitions(${_app_runtime} PRIVATE FOSD_CLASSIC_VERSION="${FOSD_CLASSIC_VERSION}")
