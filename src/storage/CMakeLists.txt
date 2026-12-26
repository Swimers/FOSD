add_library(fosd_storage STATIC
    InterrogatorStorageControl.h
    InterrogatorStorageControl.cpp
    ImuStorageControl.h
    ImuStorageControl.cpp
    interfaces/StorageTypes.h
    interfaces/StorageTypes.cpp
    interfaces/IStorageWriter.h
    session/StorageSessionBase.h
    session/StorageSessionBase.cpp
    session/InterrogatorFrameAssembler.h
    session/InterrogatorFrameAssembler.cpp
    session/ImuAddressRouter.h
    session/ImuAddressRouter.cpp
    formats/InterrogatorFormat.h
    formats/InterrogatorFormat.cpp
    formats/ImuFormat.h
    formats/ImuFormat.cpp
    writers/StorageWriterFactory.h
    writers/StorageWriterFactory.cpp
    writers/CsvWriter.h
    writers/CsvWriter.cpp
    writers/SQLiteWriter.h
    writers/SQLiteWriter.cpp
)
target_include_directories(fosd_storage PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>)
target_link_libraries(fosd_storage PUBLIC fosd_core fosd_parameters Qt6::Core Qt6::Sql)
target_compile_features(fosd_storage PUBLIC cxx_std_17)
