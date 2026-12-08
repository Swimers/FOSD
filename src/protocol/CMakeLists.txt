add_library(fosd_protocol STATIC
    IFrameParser.h
    IFrameParser.cpp
    MPWavelengthParser.h
    MPWavelengthParser.cpp
    JCSWavelengthParser.h
    JCSWavelengthParser.cpp
    JCSChannelParser.h
    JCSChannelParser.cpp
    ProtocolControl.h
    ProtocolControl.cpp
    ImuPoller.h
    ImuPoller.cpp
    ImuFilter.h
    ImuFilter.cpp
    ModbusRtu.h
    ModbusRtu.cpp
)

# Consumers include these headers as "protocol/ProtocolControl.h", so the
# public include root is `src/`, not this directory.
target_include_directories(fosd_protocol
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
)

target_link_libraries(fosd_protocol
    PUBLIC
        Qt5::Core
        fosd_core
        fosd_communication
        fosd_parameters
)
