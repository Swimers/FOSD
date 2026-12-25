#----------------------------------------------------------------
# Generated CMake target import file for configuration "Release".
#----------------------------------------------------------------

# Commands may need to know the format version.
set(CMAKE_IMPORT_FILE_VERSION 1)

# Import target "VTK::loguru" for configuration "Release"
set_property(TARGET VTK::loguru APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::loguru PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkloguru-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkloguru-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::loguru )
list(APPEND _cmake_import_check_files_for_VTK::loguru "${_IMPORT_PREFIX}/lib/vtkloguru-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkloguru-9.7.dll" )

# Import target "VTK::fmt" for configuration "Release"
set_property(TARGET VTK::fmt APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::fmt PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkfmt-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkfmt-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::fmt )
list(APPEND _cmake_import_check_files_for_VTK::fmt "${_IMPORT_PREFIX}/lib/vtkfmt-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkfmt-9.7.dll" )

# Import target "VTK::scn" for configuration "Release"
set_property(TARGET VTK::scn APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::scn PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkscn-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkscn-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::scn )
list(APPEND _cmake_import_check_files_for_VTK::scn "${_IMPORT_PREFIX}/lib/vtkscn-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkscn-9.7.dll" )

# Import target "VTK::token" for configuration "Release"
set_property(TARGET VTK::token APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::token PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtktoken-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtktoken-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::token )
list(APPEND _cmake_import_check_files_for_VTK::token "${_IMPORT_PREFIX}/lib/vtktoken-9.7.lib" "${_IMPORT_PREFIX}/bin/vtktoken-9.7.dll" )

# Import target "VTK::vtksys" for configuration "Release"
set_property(TARGET VTK::vtksys APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::vtksys PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtksys-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtksys-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::vtksys )
list(APPEND _cmake_import_check_files_for_VTK::vtksys "${_IMPORT_PREFIX}/lib/vtksys-9.7.lib" "${_IMPORT_PREFIX}/bin/vtksys-9.7.dll" )

# Import target "VTK::CommonCore" for configuration "Release"
set_property(TARGET VTK::CommonCore APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonCore PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonCore-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::loguru"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonCore-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonCore )
list(APPEND _cmake_import_check_files_for_VTK::CommonCore "${_IMPORT_PREFIX}/lib/vtkCommonCore-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonCore-9.7.dll" )

# Import target "VTK::kissfft" for configuration "Release"
set_property(TARGET VTK::kissfft APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::kissfft PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkkissfft-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkkissfft-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::kissfft )
list(APPEND _cmake_import_check_files_for_VTK::kissfft "${_IMPORT_PREFIX}/lib/vtkkissfft-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkkissfft-9.7.dll" )

# Import target "VTK::CommonMath" for configuration "Release"
set_property(TARGET VTK::CommonMath APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonMath PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonMath-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonMath-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonMath )
list(APPEND _cmake_import_check_files_for_VTK::CommonMath "${_IMPORT_PREFIX}/lib/vtkCommonMath-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonMath-9.7.dll" )

# Import target "VTK::CommonTransforms" for configuration "Release"
set_property(TARGET VTK::CommonTransforms APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonTransforms PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonTransforms-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonTransforms-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonTransforms )
list(APPEND _cmake_import_check_files_for_VTK::CommonTransforms "${_IMPORT_PREFIX}/lib/vtkCommonTransforms-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonTransforms-9.7.dll" )

# Import target "VTK::CommonMisc" for configuration "Release"
set_property(TARGET VTK::CommonMisc APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonMisc PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonMisc-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonMisc-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonMisc )
list(APPEND _cmake_import_check_files_for_VTK::CommonMisc "${_IMPORT_PREFIX}/lib/vtkCommonMisc-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonMisc-9.7.dll" )

# Import target "VTK::CommonSystem" for configuration "Release"
set_property(TARGET VTK::CommonSystem APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonSystem PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonSystem-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonSystem-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonSystem )
list(APPEND _cmake_import_check_files_for_VTK::CommonSystem "${_IMPORT_PREFIX}/lib/vtkCommonSystem-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonSystem-9.7.dll" )

# Import target "VTK::pugixml" for configuration "Release"
set_property(TARGET VTK::pugixml APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::pugixml PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkpugixml-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkpugixml-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::pugixml )
list(APPEND _cmake_import_check_files_for_VTK::pugixml "${_IMPORT_PREFIX}/lib/vtkpugixml-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkpugixml-9.7.dll" )

# Import target "VTK::CommonDataModel" for configuration "Release"
set_property(TARGET VTK::CommonDataModel APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonDataModel PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonDataModel-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMisc;VTK::CommonSystem;VTK::pugixml;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonDataModel-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonDataModel )
list(APPEND _cmake_import_check_files_for_VTK::CommonDataModel "${_IMPORT_PREFIX}/lib/vtkCommonDataModel-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonDataModel-9.7.dll" )

# Import target "VTK::CommonExecutionModel" for configuration "Release"
set_property(TARGET VTK::CommonExecutionModel APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonExecutionModel PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonExecutionModel-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMisc;VTK::CommonSystem"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonExecutionModel-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonExecutionModel )
list(APPEND _cmake_import_check_files_for_VTK::CommonExecutionModel "${_IMPORT_PREFIX}/lib/vtkCommonExecutionModel-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonExecutionModel-9.7.dll" )

# Import target "VTK::CommonCache" for configuration "Release"
set_property(TARGET VTK::CommonCache APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonCache PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonCache-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonExecutionModel"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonCache-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonCache )
list(APPEND _cmake_import_check_files_for_VTK::CommonCache "${_IMPORT_PREFIX}/lib/vtkCommonCache-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonCache-9.7.dll" )

# Import target "VTK::FiltersReduction" for configuration "Release"
set_property(TARGET VTK::FiltersReduction APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersReduction PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersReduction-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersReduction-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersReduction )
list(APPEND _cmake_import_check_files_for_VTK::FiltersReduction "${_IMPORT_PREFIX}/lib/vtkFiltersReduction-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersReduction-9.7.dll" )

# Import target "VTK::FiltersCore" for configuration "Release"
set_property(TARGET VTK::FiltersCore APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersCore PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersCore-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCache;VTK::CommonMath;VTK::CommonSystem;VTK::CommonTransforms;VTK::FiltersReduction;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersCore-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersCore )
list(APPEND _cmake_import_check_files_for_VTK::FiltersCore "${_IMPORT_PREFIX}/lib/vtkFiltersCore-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersCore-9.7.dll" )

# Import target "VTK::CommonColor" for configuration "Release"
set_property(TARGET VTK::CommonColor APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonColor PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonColor-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonColor-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonColor )
list(APPEND _cmake_import_check_files_for_VTK::CommonColor "${_IMPORT_PREFIX}/lib/vtkCommonColor-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonColor-9.7.dll" )

# Import target "VTK::CommonComputationalGeometry" for configuration "Release"
set_property(TARGET VTK::CommonComputationalGeometry APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::CommonComputationalGeometry PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkCommonComputationalGeometry-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkCommonComputationalGeometry-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::CommonComputationalGeometry )
list(APPEND _cmake_import_check_files_for_VTK::CommonComputationalGeometry "${_IMPORT_PREFIX}/lib/vtkCommonComputationalGeometry-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkCommonComputationalGeometry-9.7.dll" )

# Import target "VTK::FiltersGeometry" for configuration "Release"
set_property(TARGET VTK::FiltersGeometry APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersGeometry PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersGeometry-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::FiltersCore;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersGeometry-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersGeometry )
list(APPEND _cmake_import_check_files_for_VTK::FiltersGeometry "${_IMPORT_PREFIX}/lib/vtkFiltersGeometry-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersGeometry-9.7.dll" )

# Import target "VTK::verdict" for configuration "Release"
set_property(TARGET VTK::verdict APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::verdict PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkverdict-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkverdict-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::verdict )
list(APPEND _cmake_import_check_files_for_VTK::verdict "${_IMPORT_PREFIX}/lib/vtkverdict-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkverdict-9.7.dll" )

# Import target "VTK::FiltersVerdict" for configuration "Release"
set_property(TARGET VTK::FiltersVerdict APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersVerdict PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersVerdict-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::CommonDataModel;VTK::FiltersCore;VTK::FiltersGeometry;VTK::verdict"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersVerdict-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersVerdict )
list(APPEND _cmake_import_check_files_for_VTK::FiltersVerdict "${_IMPORT_PREFIX}/lib/vtkFiltersVerdict-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersVerdict-9.7.dll" )

# Import target "VTK::FiltersGeneral" for configuration "Release"
set_property(TARGET VTK::FiltersGeneral APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersGeneral PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersGeneral-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCache;VTK::CommonComputationalGeometry;VTK::CommonMath;VTK::CommonSystem;VTK::CommonTransforms;VTK::FiltersGeometry;VTK::FiltersVerdict;VTK::fmt"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersGeneral-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersGeneral )
list(APPEND _cmake_import_check_files_for_VTK::FiltersGeneral "${_IMPORT_PREFIX}/lib/vtkFiltersGeneral-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersGeneral-9.7.dll" )

# Import target "VTK::FiltersSources" for configuration "Release"
set_property(TARGET VTK::FiltersSources APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersSources PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersSources-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonComputationalGeometry;VTK::CommonCore;VTK::CommonTransforms;VTK::FiltersCore;VTK::FiltersGeneral"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersSources-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersSources )
list(APPEND _cmake_import_check_files_for_VTK::FiltersSources "${_IMPORT_PREFIX}/lib/vtkFiltersSources-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersSources-9.7.dll" )

# Import target "VTK::jsoncpp" for configuration "Release"
set_property(TARGET VTK::jsoncpp APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::jsoncpp PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkjsoncpp-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkjsoncpp-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::jsoncpp )
list(APPEND _cmake_import_check_files_for_VTK::jsoncpp "${_IMPORT_PREFIX}/lib/vtkjsoncpp-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkjsoncpp-9.7.dll" )

# Import target "VTK::RenderingCore" for configuration "Release"
set_property(TARGET VTK::RenderingCore APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingCore PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingCore-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonColor;VTK::CommonComputationalGeometry;VTK::CommonSystem;VTK::CommonTransforms;VTK::FiltersGeneral;VTK::FiltersGeometry;VTK::FiltersSources;VTK::jsoncpp;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingCore-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingCore )
list(APPEND _cmake_import_check_files_for_VTK::RenderingCore "${_IMPORT_PREFIX}/lib/vtkRenderingCore-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingCore-9.7.dll" )

# Import target "VTK::zlib" for configuration "Release"
set_property(TARGET VTK::zlib APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::zlib PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkzlib-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkzlib-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::zlib )
list(APPEND _cmake_import_check_files_for_VTK::zlib "${_IMPORT_PREFIX}/lib/vtkzlib-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkzlib-9.7.dll" )

# Import target "VTK::freetype" for configuration "Release"
set_property(TARGET VTK::freetype APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::freetype PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkfreetype-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkfreetype-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::freetype )
list(APPEND _cmake_import_check_files_for_VTK::freetype "${_IMPORT_PREFIX}/lib/vtkfreetype-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkfreetype-9.7.dll" )

# Import target "VTK::RenderingFreeType" for configuration "Release"
set_property(TARGET VTK::RenderingFreeType APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingFreeType PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingFreeType-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::FiltersGeneral"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingFreeType-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingFreeType )
list(APPEND _cmake_import_check_files_for_VTK::RenderingFreeType "${_IMPORT_PREFIX}/lib/vtkRenderingFreeType-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingFreeType-9.7.dll" )

# Import target "VTK::ImagingCore" for configuration "Release"
set_property(TARGET VTK::ImagingCore APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::ImagingCore PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkImagingCore-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMath;VTK::CommonTransforms"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkImagingCore-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::ImagingCore )
list(APPEND _cmake_import_check_files_for_VTK::ImagingCore "${_IMPORT_PREFIX}/lib/vtkImagingCore-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkImagingCore-9.7.dll" )

# Import target "VTK::RenderingLabel" for configuration "Release"
set_property(TARGET VTK::RenderingLabel APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingLabel PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingLabel-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMath;VTK::CommonSystem;VTK::CommonTransforms;VTK::FiltersGeneral;VTK::ImagingCore"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingLabel-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingLabel )
list(APPEND _cmake_import_check_files_for_VTK::RenderingLabel "${_IMPORT_PREFIX}/lib/vtkRenderingLabel-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingLabel-9.7.dll" )

# Import target "VTK::FiltersTexture" for configuration "Release"
set_property(TARGET VTK::FiltersTexture APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersTexture PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersTexture-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::CommonDataModel;VTK::CommonTransforms;VTK::FiltersGeneral"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersTexture-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersTexture )
list(APPEND _cmake_import_check_files_for_VTK::FiltersTexture "${_IMPORT_PREFIX}/lib/vtkFiltersTexture-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersTexture-9.7.dll" )

# Import target "VTK::lz4" for configuration "Release"
set_property(TARGET VTK::lz4 APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::lz4 PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtklz4-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtklz4-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::lz4 )
list(APPEND _cmake_import_check_files_for_VTK::lz4 "${_IMPORT_PREFIX}/lib/vtklz4-9.7.lib" "${_IMPORT_PREFIX}/bin/vtklz4-9.7.dll" )

# Import target "VTK::lzma" for configuration "Release"
set_property(TARGET VTK::lzma APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::lzma PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtklzma-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtklzma-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::lzma )
list(APPEND _cmake_import_check_files_for_VTK::lzma "${_IMPORT_PREFIX}/lib/vtklzma-9.7.lib" "${_IMPORT_PREFIX}/bin/vtklzma-9.7.dll" )

# Import target "VTK::IOCore" for configuration "Release"
set_property(TARGET VTK::IOCore APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::IOCore PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkIOCore-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonMisc;VTK::lz4;VTK::lzma;VTK::vtksys;VTK::zlib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkIOCore-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::IOCore )
list(APPEND _cmake_import_check_files_for_VTK::IOCore "${_IMPORT_PREFIX}/lib/vtkIOCore-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkIOCore-9.7.dll" )

# Import target "VTK::DICOMParser" for configuration "Release"
set_property(TARGET VTK::DICOMParser APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::DICOMParser PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkDICOMParser-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkDICOMParser-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::DICOMParser )
list(APPEND _cmake_import_check_files_for_VTK::DICOMParser "${_IMPORT_PREFIX}/lib/vtkDICOMParser-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkDICOMParser-9.7.dll" )

# Import target "VTK::jpeg" for configuration "Release"
set_property(TARGET VTK::jpeg APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::jpeg PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkjpeg-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkjpeg-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::jpeg )
list(APPEND _cmake_import_check_files_for_VTK::jpeg "${_IMPORT_PREFIX}/lib/vtkjpeg-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkjpeg-9.7.dll" )

# Import target "VTK::metaio" for configuration "Release"
set_property(TARGET VTK::metaio APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::metaio PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkmetaio-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::vtksys;VTK::zlib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkmetaio-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::metaio )
list(APPEND _cmake_import_check_files_for_VTK::metaio "${_IMPORT_PREFIX}/lib/vtkmetaio-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkmetaio-9.7.dll" )

# Import target "VTK::png" for configuration "Release"
set_property(TARGET VTK::png APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::png PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkpng-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkpng-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::png )
list(APPEND _cmake_import_check_files_for_VTK::png "${_IMPORT_PREFIX}/lib/vtkpng-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkpng-9.7.dll" )

# Import target "VTK::tiff" for configuration "Release"
set_property(TARGET VTK::tiff APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::tiff PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtktiff-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::jpeg;VTK::zlib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtktiff-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::tiff )
list(APPEND _cmake_import_check_files_for_VTK::tiff "${_IMPORT_PREFIX}/lib/vtktiff-9.7.lib" "${_IMPORT_PREFIX}/bin/vtktiff-9.7.dll" )

# Import target "VTK::IOImage" for configuration "Release"
set_property(TARGET VTK::IOImage APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::IOImage PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkIOImage-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonMath;VTK::CommonMisc;VTK::CommonSystem;VTK::CommonTransforms;VTK::DICOMParser;VTK::jpeg;VTK::metaio;VTK::png;VTK::pugixml;VTK::tiff;VTK::vtksys;VTK::zlib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkIOImage-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::IOImage )
list(APPEND _cmake_import_check_files_for_VTK::IOImage "${_IMPORT_PREFIX}/lib/vtkIOImage-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkIOImage-9.7.dll" )

# Import target "VTK::ImagingSources" for configuration "Release"
set_property(TARGET VTK::ImagingSources APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::ImagingSources PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkImagingSources-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::CommonDataModel;VTK::ImagingCore"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkImagingSources-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::ImagingSources )
list(APPEND _cmake_import_check_files_for_VTK::ImagingSources "${_IMPORT_PREFIX}/lib/vtkImagingSources-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkImagingSources-9.7.dll" )

# Import target "VTK::FiltersHybrid" for configuration "Release"
set_property(TARGET VTK::FiltersHybrid APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersHybrid PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersHybrid-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMath;VTK::CommonMisc;VTK::FiltersCore;VTK::FiltersGeneral;VTK::ImagingCore;VTK::ImagingSources;VTK::RenderingCore;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersHybrid-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersHybrid )
list(APPEND _cmake_import_check_files_for_VTK::FiltersHybrid "${_IMPORT_PREFIX}/lib/vtkFiltersHybrid-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersHybrid-9.7.dll" )

# Import target "VTK::FiltersHyperTree" for configuration "Release"
set_property(TARGET VTK::FiltersHyperTree APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersHyperTree PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersHyperTree-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::CommonSystem"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersHyperTree-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersHyperTree )
list(APPEND _cmake_import_check_files_for_VTK::FiltersHyperTree "${_IMPORT_PREFIX}/lib/vtkFiltersHyperTree-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersHyperTree-9.7.dll" )

# Import target "VTK::RenderingHyperTreeGrid" for configuration "Release"
set_property(TARGET VTK::RenderingHyperTreeGrid APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingHyperTreeGrid PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingHyperTreeGrid-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::FiltersHybrid;VTK::FiltersHyperTree"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingHyperTreeGrid-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingHyperTreeGrid )
list(APPEND _cmake_import_check_files_for_VTK::RenderingHyperTreeGrid "${_IMPORT_PREFIX}/lib/vtkRenderingHyperTreeGrid-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingHyperTreeGrid-9.7.dll" )

# Import target "VTK::x11" for configuration "Release"
set_property(TARGET VTK::x11 APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::x11 PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkx11-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkx11-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::x11 )
list(APPEND _cmake_import_check_files_for_VTK::x11 "${_IMPORT_PREFIX}/lib/vtkx11-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkx11-9.7.dll" )

# Import target "VTK::glad" for configuration "Release"
set_property(TARGET VTK::glad APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::glad PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkglad-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkglad-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::glad )
list(APPEND _cmake_import_check_files_for_VTK::glad "${_IMPORT_PREFIX}/lib/vtkglad-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkglad-9.7.dll" )

# Import target "VTK::RenderingUI" for configuration "Release"
set_property(TARGET VTK::RenderingUI APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingUI PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingUI-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingUI-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingUI )
list(APPEND _cmake_import_check_files_for_VTK::RenderingUI "${_IMPORT_PREFIX}/lib/vtkRenderingUI-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingUI-9.7.dll" )

# Import target "VTK::vtkTestOpenGLVersion" for configuration "Release"
set_property(TARGET VTK::vtkTestOpenGLVersion APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::vtkTestOpenGLVersion PROPERTIES
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkTestOpenGLVersion-9.7.exe"
  )

list(APPEND _cmake_import_check_targets VTK::vtkTestOpenGLVersion )
list(APPEND _cmake_import_check_files_for_VTK::vtkTestOpenGLVersion "${_IMPORT_PREFIX}/bin/vtkTestOpenGLVersion-9.7.exe" )

# Import target "VTK::RenderingOpenGL2" for configuration "Release"
set_property(TARGET VTK::RenderingOpenGL2 APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingOpenGL2 PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingOpenGL2-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonColor;VTK::CommonExecutionModel;VTK::CommonMath;VTK::CommonSystem;VTK::CommonTransforms;VTK::ImagingCore;VTK::RenderingFreeType;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingOpenGL2-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingOpenGL2 )
list(APPEND _cmake_import_check_files_for_VTK::RenderingOpenGL2 "${_IMPORT_PREFIX}/lib/vtkRenderingOpenGL2-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingOpenGL2-9.7.dll" )

# Import target "VTK::vtkProbeOpenGLVersion" for configuration "Release"
set_property(TARGET VTK::vtkProbeOpenGLVersion APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::vtkProbeOpenGLVersion PROPERTIES
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkProbeOpenGLVersion-9.7.exe"
  )

list(APPEND _cmake_import_check_targets VTK::vtkProbeOpenGLVersion )
list(APPEND _cmake_import_check_files_for_VTK::vtkProbeOpenGLVersion "${_IMPORT_PREFIX}/bin/vtkProbeOpenGLVersion-9.7.exe" )

# Import target "VTK::RenderingContext2D" for configuration "Release"
set_property(TARGET VTK::RenderingContext2D APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingContext2D PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingContext2D-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMath;VTK::CommonSystem;VTK::CommonTransforms;VTK::FiltersGeneral;VTK::RenderingFreeType"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingContext2D-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingContext2D )
list(APPEND _cmake_import_check_files_for_VTK::RenderingContext2D "${_IMPORT_PREFIX}/lib/vtkRenderingContext2D-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingContext2D-9.7.dll" )

# Import target "VTK::FiltersModeling" for configuration "Release"
set_property(TARGET VTK::FiltersModeling APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersModeling PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersModeling-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::CommonDataModel;VTK::CommonTransforms;VTK::FiltersCore;VTK::FiltersSources"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersModeling-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersModeling )
list(APPEND _cmake_import_check_files_for_VTK::FiltersModeling "${_IMPORT_PREFIX}/lib/vtkFiltersModeling-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersModeling-9.7.dll" )

# Import target "VTK::ImagingColor" for configuration "Release"
set_property(TARGET VTK::ImagingColor APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::ImagingColor PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkImagingColor-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::CommonDataModel;VTK::CommonSystem"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkImagingColor-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::ImagingColor )
list(APPEND _cmake_import_check_files_for_VTK::ImagingColor "${_IMPORT_PREFIX}/lib/vtkImagingColor-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkImagingColor-9.7.dll" )

# Import target "VTK::ImagingGeneral" for configuration "Release"
set_property(TARGET VTK::ImagingGeneral APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::ImagingGeneral PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkImagingGeneral-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::CommonDataModel;VTK::ImagingSources"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkImagingGeneral-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::ImagingGeneral )
list(APPEND _cmake_import_check_files_for_VTK::ImagingGeneral "${_IMPORT_PREFIX}/lib/vtkImagingGeneral-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkImagingGeneral-9.7.dll" )

# Import target "VTK::ImagingHybrid" for configuration "Release"
set_property(TARGET VTK::ImagingHybrid APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::ImagingHybrid PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkImagingHybrid-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::IOImage;VTK::ImagingCore"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkImagingHybrid-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::ImagingHybrid )
list(APPEND _cmake_import_check_files_for_VTK::ImagingHybrid "${_IMPORT_PREFIX}/lib/vtkImagingHybrid-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkImagingHybrid-9.7.dll" )

# Import target "VTK::FiltersStatistics" for configuration "Release"
set_property(TARGET VTK::FiltersStatistics APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersStatistics PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersStatistics-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonMath;VTK::CommonMisc;VTK::FiltersGeneral"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersStatistics-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersStatistics )
list(APPEND _cmake_import_check_files_for_VTK::FiltersStatistics "${_IMPORT_PREFIX}/lib/vtkFiltersStatistics-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersStatistics-9.7.dll" )

# Import target "VTK::FiltersCellGrid" for configuration "Release"
set_property(TARGET VTK::FiltersCellGrid APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersCellGrid PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersCellGrid-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::FiltersCore;VTK::token"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersCellGrid-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersCellGrid )
list(APPEND _cmake_import_check_files_for_VTK::FiltersCellGrid "${_IMPORT_PREFIX}/lib/vtkFiltersCellGrid-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersCellGrid-9.7.dll" )

# Import target "VTK::IOCellGrid" for configuration "Release"
set_property(TARGET VTK::IOCellGrid APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::IOCellGrid PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkIOCellGrid-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMisc;VTK::CommonSystem;VTK::CommonTransforms;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkIOCellGrid-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::IOCellGrid )
list(APPEND _cmake_import_check_files_for_VTK::IOCellGrid "${_IMPORT_PREFIX}/lib/vtkIOCellGrid-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkIOCellGrid-9.7.dll" )

# Import target "VTK::IOLegacy" for configuration "Release"
set_property(TARGET VTK::IOLegacy APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::IOLegacy PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkIOLegacy-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMisc;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkIOLegacy-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::IOLegacy )
list(APPEND _cmake_import_check_files_for_VTK::IOLegacy "${_IMPORT_PREFIX}/lib/vtkIOLegacy-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkIOLegacy-9.7.dll" )

# Import target "VTK::ParallelCore" for configuration "Release"
set_property(TARGET VTK::ParallelCore APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::ParallelCore PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkParallelCore-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::IOLegacy;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkParallelCore-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::ParallelCore )
list(APPEND _cmake_import_check_files_for_VTK::ParallelCore "${_IMPORT_PREFIX}/lib/vtkParallelCore-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkParallelCore-9.7.dll" )

# Import target "VTK::expat" for configuration "Release"
set_property(TARGET VTK::expat APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::expat PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkexpat-9.7.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkexpat-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::expat )
list(APPEND _cmake_import_check_files_for_VTK::expat "${_IMPORT_PREFIX}/lib/vtkexpat-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkexpat-9.7.dll" )

# Import target "VTK::IOXMLParser" for configuration "Release"
set_property(TARGET VTK::IOXMLParser APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::IOXMLParser PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkIOXMLParser-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::IOCore;VTK::expat;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkIOXMLParser-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::IOXMLParser )
list(APPEND _cmake_import_check_files_for_VTK::IOXMLParser "${_IMPORT_PREFIX}/lib/vtkIOXMLParser-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkIOXMLParser-9.7.dll" )

# Import target "VTK::IOXML" for configuration "Release"
set_property(TARGET VTK::IOXML APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::IOXML PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkIOXML-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonMisc;VTK::CommonSystem;VTK::IOCore;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkIOXML-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::IOXML )
list(APPEND _cmake_import_check_files_for_VTK::IOXML "${_IMPORT_PREFIX}/lib/vtkIOXML-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkIOXML-9.7.dll" )

# Import target "VTK::ParallelDIY" for configuration "Release"
set_property(TARGET VTK::ParallelDIY APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::ParallelDIY PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkParallelDIY-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::FiltersGeneral;VTK::FiltersGeometry;VTK::IOXML"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkParallelDIY-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::ParallelDIY )
list(APPEND _cmake_import_check_files_for_VTK::ParallelDIY "${_IMPORT_PREFIX}/lib/vtkParallelDIY-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkParallelDIY-9.7.dll" )

# Import target "VTK::FiltersExtraction" for configuration "Release"
set_property(TARGET VTK::FiltersExtraction APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::FiltersExtraction PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkFiltersExtraction-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCache;VTK::CommonDataModel;VTK::FiltersCore;VTK::FiltersHyperTree;VTK::FiltersStatistics;VTK::ParallelDIY"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkFiltersExtraction-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::FiltersExtraction )
list(APPEND _cmake_import_check_files_for_VTK::FiltersExtraction "${_IMPORT_PREFIX}/lib/vtkFiltersExtraction-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkFiltersExtraction-9.7.dll" )

# Import target "VTK::InteractionStyle" for configuration "Release"
set_property(TARGET VTK::InteractionStyle APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::InteractionStyle PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkInteractionStyle-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonCore;VTK::CommonMath;VTK::CommonSystem;VTK::CommonTransforms;VTK::FiltersCore;VTK::FiltersExtraction;VTK::FiltersSources"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkInteractionStyle-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::InteractionStyle )
list(APPEND _cmake_import_check_files_for_VTK::InteractionStyle "${_IMPORT_PREFIX}/lib/vtkInteractionStyle-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkInteractionStyle-9.7.dll" )

# Import target "VTK::RenderingAnnotation" for configuration "Release"
set_property(TARGET VTK::RenderingAnnotation APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingAnnotation PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingAnnotation-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMath;VTK::CommonTransforms;VTK::FiltersCore;VTK::FiltersGeneral;VTK::FiltersSources;VTK::ImagingColor;VTK::RenderingFreeType"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingAnnotation-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingAnnotation )
list(APPEND _cmake_import_check_files_for_VTK::RenderingAnnotation "${_IMPORT_PREFIX}/lib/vtkRenderingAnnotation-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingAnnotation-9.7.dll" )

# Import target "VTK::RenderingVolume" for configuration "Release"
set_property(TARGET VTK::RenderingVolume APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingVolume PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingVolume-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonMath;VTK::CommonMisc;VTK::CommonSystem;VTK::CommonTransforms;VTK::ImagingCore"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingVolume-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingVolume )
list(APPEND _cmake_import_check_files_for_VTK::RenderingVolume "${_IMPORT_PREFIX}/lib/vtkRenderingVolume-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingVolume-9.7.dll" )

# Import target "VTK::InteractionWidgets" for configuration "Release"
set_property(TARGET VTK::InteractionWidgets APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::InteractionWidgets PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkInteractionWidgets-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonComputationalGeometry;VTK::CommonDataModel;VTK::CommonMath;VTK::CommonSystem;VTK::CommonTransforms;VTK::FiltersCore;VTK::FiltersHybrid;VTK::FiltersModeling;VTK::FiltersTexture;VTK::ImagingColor;VTK::ImagingCore;VTK::ImagingGeneral;VTK::ImagingHybrid;VTK::InteractionStyle;VTK::RenderingAnnotation;VTK::RenderingFreeType;VTK::RenderingVolume"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkInteractionWidgets-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::InteractionWidgets )
list(APPEND _cmake_import_check_files_for_VTK::InteractionWidgets "${_IMPORT_PREFIX}/lib/vtkInteractionWidgets-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkInteractionWidgets-9.7.dll" )

# Import target "VTK::GUISupportQt" for configuration "Release"
set_property(TARGET VTK::GUISupportQt APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::GUISupportQt PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkGUISupportQt-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonSystem;VTK::FiltersExtraction;VTK::InteractionStyle"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkGUISupportQt-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::GUISupportQt )
list(APPEND _cmake_import_check_files_for_VTK::GUISupportQt "${_IMPORT_PREFIX}/lib/vtkGUISupportQt-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkGUISupportQt-9.7.dll" )

# Import target "VTK::RenderingQt" for configuration "Release"
set_property(TARGET VTK::RenderingQt APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingQt PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingQt-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonSystem;VTK::FiltersSources;VTK::FiltersTexture;VTK::GUISupportQt"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingQt-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingQt )
list(APPEND _cmake_import_check_files_for_VTK::RenderingQt "${_IMPORT_PREFIX}/lib/vtkRenderingQt-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingQt-9.7.dll" )

# Import target "VTK::RenderingContextOpenGL2" for configuration "Release"
set_property(TARGET VTK::RenderingContextOpenGL2 APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::RenderingContextOpenGL2 PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkRenderingContextOpenGL2-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMath;VTK::CommonTransforms;VTK::ImagingCore;VTK::glad"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkRenderingContextOpenGL2-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::RenderingContextOpenGL2 )
list(APPEND _cmake_import_check_files_for_VTK::RenderingContextOpenGL2 "${_IMPORT_PREFIX}/lib/vtkRenderingContextOpenGL2-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkRenderingContextOpenGL2-9.7.dll" )

# Import target "VTK::IOPLY" for configuration "Release"
set_property(TARGET VTK::IOPLY APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::IOPLY PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkIOPLY-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonDataModel;VTK::CommonMisc;VTK::vtksys"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkIOPLY-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::IOPLY )
list(APPEND _cmake_import_check_files_for_VTK::IOPLY "${_IMPORT_PREFIX}/lib/vtkIOPLY-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkIOPLY-9.7.dll" )

# Import target "VTK::IOGeometry" for configuration "Release"
set_property(TARGET VTK::IOGeometry APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(VTK::IOGeometry PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/vtkIOGeometry-9.7.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "VTK::CommonMisc;VTK::CommonSystem;VTK::CommonTransforms;VTK::FiltersGeneral;VTK::FiltersHybrid;VTK::FiltersVerdict;VTK::ImagingCore;VTK::IOImage;VTK::RenderingCore;VTK::vtksys;VTK::zlib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/vtkIOGeometry-9.7.dll"
  )

list(APPEND _cmake_import_check_targets VTK::IOGeometry )
list(APPEND _cmake_import_check_files_for_VTK::IOGeometry "${_IMPORT_PREFIX}/lib/vtkIOGeometry-9.7.lib" "${_IMPORT_PREFIX}/bin/vtkIOGeometry-9.7.dll" )

# Commands beyond this point should not need to know the version.
set(CMAKE_IMPORT_FILE_VERSION)
