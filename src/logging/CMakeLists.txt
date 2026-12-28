add_library(fosd_logging STATIC
    LoggingControl.h LoggingControl.cpp
    interfaces/LoggingTypes.h interfaces/LogCategories.h interfaces/LogCategories.cpp
    core/AsyncLogDispatcher.h core/AsyncLogDispatcher.cpp
    core/RotatingFileSink.h core/RotatingFileSink.cpp
    diagnostics/LogSanitizer.h diagnostics/LogSanitizer.cpp
    crash/CrashHandlerWin.h crash/CrashHandlerWin.cpp
    diagnostics/SystemInfoCollector.h diagnostics/SystemInfoCollector.cpp
    diagnostics/DiagnosticBundler.h diagnostics/DiagnosticBundler.cpp
)
target_include_directories(fosd_logging PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fosd_logging PUBLIC Qt6::Core)
target_compile_features(fosd_logging PUBLIC cxx_std_17)
