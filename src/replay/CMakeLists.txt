add_library(fosd_replay STATIC
    interfaces/ReplayTypes.h
    interfaces/IReplayReader.h
    readers/CsvReplayReader.h
    readers/CsvReplayReader.cpp
    readers/SqliteReplayReader.h
    readers/SqliteReplayReader.cpp
    readers/ImuReplayReader.h
    readers/ImuReplayReader.cpp
    readers/ReplayReaderFactory.h
    readers/ReplayReaderFactory.cpp
    engine/ReplayClock.h
    engine/ReplayClock.cpp
    dispatch/ReplayDispatcher.h
    dispatch/ReplayDispatcher.cpp
    ReplayControl.h
    ReplayControl.cpp
)

target_include_directories(fosd_replay PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(fosd_replay PUBLIC fosd_core fosd_calculation Qt6::Core Qt6::Sql)
target_compile_features(fosd_replay PUBLIC cxx_std_17)
