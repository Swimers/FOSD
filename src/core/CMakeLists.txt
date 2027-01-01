add_library(fosd_core STATIC
    models/FrameData.h
    models/CalibratedData.h
    models/ImuFrame.h
    models/CalculationResult.h
    models/MeshGeometry.h
    models/MeshGeometry.cpp
    models/DeformationStatistics.h
    models/DeformationStatistics.cpp
    models/DeformationResultAccessor.h
    models/DeformationResultAccessor.cpp
    models/DeformationWeights.h
    models/DeformationWeights.cpp
    repositories/FrameRepository.h
    repositories/FrameRepository.cpp
    repositories/CalculationRepository.h
    repositories/CalculationRepository.cpp
)

# Only VTK's configured type headers are needed; no rendering libraries or DLLs.
# Override FOSD_VTK_TYPES_INCLUDE_DIR when using a different VTK installation.
if(WIN32)
    set(_fosd_vtk_types_default "${PROJECT_SOURCE_DIR}/lib/VTK/VTK-9.7.3-Qt6-Win-x64/include/vtk-9.7")
else()
    set(_fosd_vtk_types_default "${PROJECT_SOURCE_DIR}/lib/VTK/VTK-RK3588-Linux-debug/include/vtk-8.2")
endif()
find_path(FOSD_VTK_TYPES_INCLUDE_DIR vtkType.h HINTS "${_fosd_vtk_types_default}")
if(NOT FOSD_VTK_TYPES_INCLUDE_DIR)
    message(FATAL_ERROR "Set FOSD_VTK_TYPES_INCLUDE_DIR to the directory containing vtkType.h")
endif()
target_include_directories(fosd_core SYSTEM PUBLIC "${FOSD_VTK_TYPES_INCLUDE_DIR}")
target_include_directories(fosd_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>)
find_package(Threads REQUIRED)
target_compile_features(fosd_core PUBLIC cxx_std_17)
target_link_libraries(fosd_core PUBLIC Qt6::Core PRIVATE Threads::Threads)
