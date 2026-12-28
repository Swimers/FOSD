add_library(fosd_visualization STATIC
    VisualizationControl.h
    VisualizationControl.cpp
    interfaces/VisualizationTypes.h
    mesh/MeshManager.h 
    mesh/MeshManager.cpp
    render/DeformationRenderer.h
    render/DeformationRenderer.cpp
    render/GpuCapabilityProbe.h
    render/GpuCapabilityProbe.cpp
    render/GpuScalarReducer.h
    render/GpuScalarReducer.cpp
    render/DeformationPolyDataMapper.h
    render/DeformationPolyDataMapper.cpp
    render/ScalarColorMapper.h 
    render/ScalarColorMapper.cpp
    marker/KeyPointManager.h 
    marker/KeyPointManager.cpp
    marker/KeyPointCreator.h
    marker/KeyPointCreator.cpp
    interaction/ModelInteractorStyle.h 
    interaction/ModelInteractorStyle.cpp
    interaction/PointPicker.h 
    interaction/PointPicker.cpp
    scene/SceneEnvironment.h 
    scene/SceneEnvironment.cpp
)

# Public includes use visualization/..., with src/ as their root.
target_include_directories(fosd_visualization
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
)

get_filename_component(_vtk_include_parent "${FOSD_VTK_TYPES_INCLUDE_DIR}" DIRECTORY)
get_filename_component(_vtk_sdk_default "${_vtk_include_parent}" DIRECTORY)
set(FOSD_VISUALIZATION_VTK_ROOT "${_vtk_sdk_default}" CACHE PATH "VTK 9.7 SDK for visualization (matching core's VTK headers)")
if(WIN32)
    set(FOSD_VISUALIZATION_VTK_RUNTIME_DIR
        "${FOSD_VISUALIZATION_VTK_ROOT}/bin"
        CACHE PATH "Directory containing the matching VTK runtime DLLs")

    function(fosd_deploy_vtk_runtime target)
        if(NOT IS_DIRECTORY "${FOSD_VISUALIZATION_VTK_RUNTIME_DIR}")
            message(FATAL_ERROR
                "VTK runtime directory does not exist: ${FOSD_VISUALIZATION_VTK_RUNTIME_DIR}")
        endif()
        file(GLOB _fosd_vtk_runtime_dlls
            "${FOSD_VISUALIZATION_VTK_RUNTIME_DIR}/*.dll")
        if(NOT _fosd_vtk_runtime_dlls)
            message(FATAL_ERROR
                "No VTK runtime DLLs found in: ${FOSD_VISUALIZATION_VTK_RUNTIME_DIR}")
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${FOSD_VISUALIZATION_VTK_RUNTIME_DIR}"
                "$<TARGET_FILE_DIR:${target}>"
            COMMENT "Deploying VTK runtime DLLs for ${target}"
            VERBATIM)
    endfunction()
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)

set(_fosd_vtk_components
    CommonCore CommonColor CommonDataModel CommonExecutionModel CommonMath
    FiltersCore FiltersSources IOGeometry
    RenderingCore RenderingOpenGL2 RenderingAnnotation RenderingFreeType
    InteractionStyle)
if(FOSD_BUILD_WORKBENCH_APP)
    list(APPEND _fosd_vtk_components GUISupportQt)
endif()
find_package(VTK 9.7 REQUIRED
    PATHS "${FOSD_VISUALIZATION_VTK_ROOT}"
    COMPONENTS ${_fosd_vtk_components})

add_library(fosd_visualization_vtk INTERFACE)
target_link_libraries(fosd_visualization_vtk INTERFACE
    VTK::CommonCore VTK::CommonColor VTK::CommonDataModel VTK::CommonExecutionModel VTK::CommonMath
    VTK::FiltersCore VTK::FiltersSources VTK::IOGeometry
    VTK::RenderingCore VTK::RenderingOpenGL2 VTK::RenderingAnnotation VTK::RenderingFreeType
    VTK::InteractionStyle)

target_link_libraries(fosd_visualization PUBLIC fosd_core Qt6::Core Qt6::Widgets fosd_visualization_vtk)

target_compile_features(fosd_visualization PUBLIC cxx_std_17)

vtk_module_autoinit(
    TARGETS fosd_visualization
    MODULES ${VTK_LIBRARIES}
)

if(FOSD_BUILD_WORKBENCH_APP)
    find_package(Qt6 6.5 REQUIRED COMPONENTS OpenGL OpenGLWidgets)
    add_library(fosd_visualization_qt INTERFACE)
    target_link_libraries(fosd_visualization_qt INTERFACE
        fosd_visualization_vtk
        Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets
        VTK::GUISupportQt)
endif()

target_link_libraries(fosd_visualization PUBLIC fosd_parameters)
