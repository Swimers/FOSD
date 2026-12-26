add_library(fosd_communication STATIC
    ConnectControl.cpp
    ConnectControl.h
    interfaces/ITransport.h
    interfaces/ITransportTypes.h
    interfaces/IPacketDecoder.h
    decoders/PacketDecoders.cpp
    decoders/PacketDecoders.h
    transports/Tcp.cpp
    transports/Tcp.h
    transports/Udp.cpp
    transports/Udp.h
    transports/Usart.cpp
    transports/Usart.h
    transports/Serialport.cpp
    transports/Serialport.h
)

# Consumers include these headers as "communication/ConnectControl.h", so the
# public include root is `src/`, not this directory.
target_include_directories(fosd_communication
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
)

# Qt is part of the module's public interface: TransportTypes.h exposes
# QSerialPort/QHostAddress and the signals use Qt types.
target_link_libraries(fosd_communication
    PUBLIC
        Qt6::Core
        Qt6::Network
        Qt6::SerialPort
)

target_link_libraries(fosd_communication PUBLIC fosd_parameters)
