add_library(fosd_calculation STATIC
    CalculationControl.cpp
    CalculationControl.h
    WeightCompiler.h
    interfaces/IFrameIFE.h
    calibration/StrainCalibration.cpp
    calibration/StrainCalibration.h
    fbg/HYYIFE.cpp
    fbg/HYYIFE.h
    fbg/Wing3FbgIFE.cpp
    fbg/Wing3FbgIFE.h
    fbg/YzxFiveIFE.cpp
    fbg/YzxFiveIFE.h
    imu/ImuBSplineIFE.cpp
    imu/ImuBSplineIFE.h
    imu/ImuBSplineSurface.cpp
    imu/ImuBSplineSurface.h
    imu/ImuMembraneIFE.cpp
    imu/ImuMembraneIFE.h
)

# Consumers include these headers as "calculation/CalculationControl.h", so the
# public include root is `src/`, not this directory.
target_include_directories(fosd_calculation
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
)

target_link_libraries(fosd_calculation
    PUBLIC
        Qt6::Core
        fosd_core
        fosd_storage
)

target_compile_features(fosd_calculation PUBLIC cxx_std_17)

target_link_libraries(fosd_calculation PUBLIC fosd_parameters)
