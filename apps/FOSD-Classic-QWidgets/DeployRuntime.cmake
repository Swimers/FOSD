if(NOT IS_DIRECTORY "${VtkDirectory}")
    message(FATAL_ERROR "VTK runtime directory does not exist: ${VtkDirectory}")
endif()
set(_core "vtkCommonCore-8.2")
if(DeployDebug)
    string(APPEND _core "d")
endif()
if(NOT EXISTS "${VtkDirectory}/${_core}.dll")
    message(FATAL_ERROR "Missing VTK runtime for this configuration: ${VtkDirectory}/${_core}.dll")
endif()

file(GLOB _libraries "${VtkDirectory}/*.dll")
foreach(_library IN LISTS _libraries)
    get_filename_component(_name "${_library}" NAME)
    string(TOLOWER "${_name}" _name)
    if((NOT DeployDebug AND _name MATCHES "(-8\\.2d|plugind)\\.dll$")
            OR (DeployDebug AND _name MATCHES "^(vtk.*-8\\.2|.*plugin)\\.dll$"))
        continue()
    endif()
    file(COPY "${_library}" DESTINATION "${LibraryDirectory}")
endforeach()

set(ENV{PATH} "${QtBin};$ENV{PATH}")
if(DeployDebug)
    set(_qt_options --debug --no-compiler-runtime)
else()
    set(_qt_options --release --compiler-runtime)
endif()
execute_process(
    COMMAND "${QtBin}/windeployqt.exe" ${_qt_options}
        --network --serialport --sql
        --dir "${LibraryDirectory}" --libdir "${LibraryDirectory}"
        --plugindir "${LibraryDirectory}/plugins" "${AppLibrary}"
    RESULT_VARIABLE _qt_result)
if(NOT _qt_result STREQUAL "0")
    message(FATAL_ERROR "Qt deployment failed: ${_qt_result}")
endif()
