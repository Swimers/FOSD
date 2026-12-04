# Keep the FOSD executable name while sharing the Classic startup and workbench.
add_executable(FOSD WIN32 ../FOSD-Classic-QWidgets/main.cpp)
target_link_libraries(FOSD PRIVATE fosd_classic_application)
if(WIN32)
    fosd_deploy_vtk_runtime(FOSD)
    set_target_properties(FOSD PROPERTIES
        VS_DEBUGGER_ENVIRONMENT
            "PATH=${FOSD_VISUALIZATION_VTK_RUNTIME_DIR};${FOSD_QT_ROOT}/bin;%PATH%")
endif()
