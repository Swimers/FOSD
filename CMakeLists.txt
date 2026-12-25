cmake_minimum_required(VERSION 3.16)

project(FOSD VERSION 3.6.8 LANGUAGES CXX)

set(FOSD_CLASSIC_VERSION "${PROJECT_VERSION}" CACHE STRING "Displayed version of FOSD-Classic-QWidgets")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# ---------------------------------------------------------------------------
# Build options
# ---------------------------------------------------------------------------
option(FOSD_BUILD_TESTS "Build the unit test suite" ON) 
option(FOSD_BUILD_VISUALIZATION_TESTS "Build VTK runtime tests (requires matching runtime DLLs)" OFF)
if(FOSD_BUILD_VISUALIZATION_TESTS AND NOT FOSD_BUILD_TESTS)
    message(FATAL_ERROR "Visualization runtime tests require FOSD_BUILD_TESTS=ON")
endif()
option(FOSD_BUILD_WORKBENCH_APP "Build the main FOSD-Classic-QWidgets application" ON)
option(FOSD_WORKBENCH_BUILD_TESTS "Build the FOSD-Classic-QWidgets tests" ON)
option(FOSD_BUILD_COMMUNICATION_ASSISTANT_QML "Build the standalone QML communication assistant" OFF)
option(FOSD_ASSISTANT_QML_BUILD_TESTS "Build the QML communication assistant tests" OFF)
option(FOSD_BUILD_WIDGETS_ASSISTANT "Build the QWidgets communication assistant" OFF)
option(FOSD_WIDGETS_ASSISTANT_BUILD_TESTS "Build QWidgets assistant tests" OFF)

if(FOSD_WORKBENCH_BUILD_TESTS AND NOT (FOSD_BUILD_WORKBENCH_APP OR FOSD_BUILD_TESTS))
    message(FATAL_ERROR "Workbench tests require FOSD_BUILD_WORKBENCH_APP or FOSD_BUILD_TESTS=ON")
endif()

if(FOSD_WIDGETS_ASSISTANT_BUILD_TESTS AND NOT FOSD_BUILD_WIDGETS_ASSISTANT)
    message(FATAL_ERROR "Widgets assistant tests require FOSD_BUILD_WIDGETS_ASSISTANT=ON")
endif()

if(FOSD_ASSISTANT_QML_BUILD_TESTS AND NOT FOSD_BUILD_COMMUNICATION_ASSISTANT_QML)
    message(FATAL_ERROR "Assistant tests require FOSD_BUILD_COMMUNICATION_ASSISTANT_QML=ON")
endif()

# Qt6 kit directory. Override on the command line when the kit lives elsewhere:
#   cmake -DFOSD_QT_ROOT=<path-to-qt-kit> ..
set(FOSD_QT_ROOT "D:/AppData/Qt/Qt6.11.2/6.11.2/msvc2022_64"
    CACHE PATH "Qt6 kit directory")

if(FOSD_QT_ROOT)
    list(APPEND CMAKE_PREFIX_PATH "${FOSD_QT_ROOT}")
endif()

# ---------------------------------------------------------------------------
# Global C++ / Qt settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Group every artifact under build/bin and build/lib instead of scattering
# them per subdirectory.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

include(Windows)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
find_package(Qt6 6.5 REQUIRED COMPONENTS Core)
if(FOSD_BUILD_WORKBENCH_APP OR FOSD_BUILD_TESTS OR FOSD_BUILD_COMMUNICATION_ASSISTANT_QML OR FOSD_BUILD_WIDGETS_ASSISTANT)
    find_package(Qt6 6.5 REQUIRED COMPONENTS SerialPort Network)
endif()

if(FOSD_BUILD_WORKBENCH_APP OR FOSD_BUILD_WIDGETS_ASSISTANT)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
endif()
if(FOSD_BUILD_WORKBENCH_APP OR FOSD_WORKBENCH_BUILD_TESTS)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Core5Compat)
endif()
if(FOSD_BUILD_WORKBENCH_APP OR FOSD_BUILD_TESTS)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Sql)
endif()
if(FOSD_BUILD_COMMUNICATION_ASSISTANT_QML)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Qml Quick QuickControls2)
endif()
if(FOSD_BUILD_TESTS OR FOSD_ASSISTANT_QML_BUILD_TESTS OR FOSD_WIDGETS_ASSISTANT_BUILD_TESTS
        OR FOSD_WORKBENCH_BUILD_TESTS)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    enable_testing()
endif()

# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------
if(FOSD_BUILD_WORKBENCH_APP OR FOSD_BUILD_TESTS
        OR FOSD_BUILD_COMMUNICATION_ASSISTANT_QML OR FOSD_BUILD_WIDGETS_ASSISTANT)
    add_subdirectory(src)
endif()
if(FOSD_BUILD_WORKBENCH_APP OR FOSD_WORKBENCH_BUILD_TESTS)
    add_subdirectory(ui/FOSD-Classic-QWidgets)
endif()
if(FOSD_BUILD_WORKBENCH_APP)
    add_subdirectory(apps/FOSD-Classic-QWidgets)
endif()
if(FOSD_BUILD_COMMUNICATION_ASSISTANT_QML OR FOSD_BUILD_WIDGETS_ASSISTANT)
    add_subdirectory(ui/communication-assistant-QML)
endif()
if(FOSD_BUILD_COMMUNICATION_ASSISTANT_QML)
    add_subdirectory(apps/communication-assistant-QML)
endif()
if(FOSD_BUILD_WIDGETS_ASSISTANT)
    add_subdirectory(ui/CommunicationAssistantWidgets)
    add_subdirectory(apps/CommunicationAssistantWidgets)
endif()

if(TARGET fosd_protocol)
    add_subdirectory(tools/mp-wavelength-simulator)
    add_subdirectory(tools/serial-wavelength-simulator)
endif()
if(TARGET fosd_calculation AND TARGET fosd_protocol)
    add_subdirectory(tools/wing3-fbg-simulator)
endif()

if(FOSD_BUILD_TESTS)
    add_subdirectory(test)
endif()
