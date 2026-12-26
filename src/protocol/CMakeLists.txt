add_library(fosd_protocol STATIC
    ProtocolControl.h
    ProtocolControl.cpp
    interfaces/IFrameParser.h
    interfaces/IFrameParser.cpp
    parsers/MPWavelengthParser.h
    parsers/MPWavelengthParser.cpp
    parsers/JCSWavelengthParser.h
    parsers/JCSWavelengthParser.cpp
    parsers/JCSChannelParser.h
    parsers/JCSChannelParser.cpp
    parsers/SerialWavelengthParser.h
    parsers/SerialWavelengthParser.cpp
    imu/ImuPoller.h
    imu/ImuPoller.cpp
    imu/ImuFilter.h
    imu/ImuFilter.cpp
    imu/ModbusRtu.h
    imu/ModbusRtu.cpp
)

# Consumers include these headers as "protocol/ProtocolControl.h", so the
# public include root is `src/`, not this directory.
target_include_directories(fosd_protocol
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
)

target_link_libraries(fosd_protocol
    PUBLIC
        Qt6::Core
        fosd_core
        fosd_communication
        fosd_parameters
)
