# Native ObjectARX x64 builds. A parent project may supply its own finder
# exposing the same ObjectARX::ObjectARX target and definition-file variable.
include(FindPackageHandleStandardArgs)
set(DSD_AUTOCAD_VERSION "2027" CACHE STRING "Target AutoCAD release (2025 or 2027)")
set_property(CACHE DSD_AUTOCAD_VERSION PROPERTY STRINGS 2025 2027)
if(DSD_AUTOCAD_VERSION STREQUAL "2025")
    set(_ObjectARX_api 25)
elseif(DSD_AUTOCAD_VERSION STREQUAL "2027")
    set(_ObjectARX_api 26)
else()
    message(FATAL_ERROR "Unsupported DSD_AUTOCAD_VERSION: ${DSD_AUTOCAD_VERSION}. Choose 2025 or 2027.")
endif()
set(OBJECTARX_ROOT "$ENV{ARX}" CACHE PATH "ObjectARX SDK root for the selected AutoCAD release")
find_path(OBJECTARX_INCLUDE_DIR adui.h PATHS "${OBJECTARX_ROOT}/inc" NO_DEFAULT_PATH)
find_path(OBJECTARX_X64_INCLUDE_DIR acadi.h PATHS "${OBJECTARX_ROOT}/inc-x64" NO_DEFAULT_PATH)
find_file(OBJECTARX_DEFINITION_FILE AcRxDefault.def PATHS "${OBJECTARX_ROOT}/inc" NO_DEFAULT_PATH)
set(_ObjectARX_required OBJECTARX_INCLUDE_DIR OBJECTARX_X64_INCLUDE_DIR OBJECTARX_DEFINITION_FILE)
set(_ObjectARX_libraries)
foreach(_library IN ITEMS rxapi acdb${_ObjectARX_api} acge${_ObjectARX_api} acgeoment accore acad adui${_ObjectARX_api} acui${_ObjectARX_api} AcPal)
    find_library(OBJECTARX_${_library}_LIBRARY NAMES ${_library}
        PATHS "${OBJECTARX_ROOT}/lib-x64" NO_DEFAULT_PATH)
    list(APPEND _ObjectARX_required OBJECTARX_${_library}_LIBRARY)
    list(APPEND _ObjectARX_libraries "${OBJECTARX_${_library}_LIBRARY}")
endforeach()
find_package_handle_standard_args(ObjectARX REQUIRED_VARS ${_ObjectARX_required}
    REASON_FAILURE_MESSAGE "Use the ObjectARX ${DSD_AUTOCAD_VERSION} SDK and a separate build directory for each release.")
if(ObjectARX_FOUND AND NOT TARGET ObjectARX::ObjectARX)
    add_library(ObjectARX::ObjectARX INTERFACE IMPORTED)
    set_target_properties(ObjectARX::ObjectARX PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${OBJECTARX_INCLUDE_DIR};${OBJECTARX_X64_INCLUDE_DIR}"
        INTERFACE_LINK_LIBRARIES "${_ObjectARX_libraries}")
endif()
