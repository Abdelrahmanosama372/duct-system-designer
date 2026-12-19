# HLR is an optional diagnostic dependency. Never eagerly import its DBX: the
# ordinary plugin must still APPLOAD on machines without the HLR runtime.
option(DSD_ENABLE_SECTION_TEST "Build HLR section generation and the DSD_SECTION_TEST command" ON)
if(DSD_ENABLE_SECTION_TEST)
    if(NOT DSD_AUTOCAD_VERSION)
        set(DSD_AUTOCAD_VERSION "2027")
    endif()
    if(DSD_AUTOCAD_VERSION STREQUAL "2025")
        set(_dsd_hlr_api 25)
    elseif(DSD_AUTOCAD_VERSION STREQUAL "2027")
        set(_dsd_hlr_api 26)
    else()
        message(FATAL_ERROR "DSD_SECTION_TEST supports AutoCAD 2025 and 2027")
    endif()
    set(OBJECTARX_HLR_ROOT "${OBJECTARX_ROOT}/utils/HlrApi" CACHE PATH "ObjectARX HLR utility root")
    find_path(OBJECTARX_HLR_INCLUDE_DIR Hlr.h PATHS "${OBJECTARX_HLR_ROOT}/inc" NO_DEFAULT_PATH)
    find_library(OBJECTARX_HLR_LIBRARY NAMES "AsdkHlrApi${_dsd_hlr_api}"
        PATHS "${OBJECTARX_HLR_ROOT}/lib-x64" NO_DEFAULT_PATH)
    if(NOT OBJECTARX_HLR_INCLUDE_DIR OR NOT OBJECTARX_HLR_LIBRARY)
        message(FATAL_ERROR
            "DSD_SECTION_TEST needs Hlr.h and AsdkHlrApi${_dsd_hlr_api}.lib. "
            "Set OBJECTARX_HLR_ROOT to the SDK utils/HlrApi directory, "
            "or set DSD_ENABLE_SECTION_TEST=OFF to build without the diagnostic.")
    endif()
    target_include_directories(DuctSystemDesignerUi PRIVATE "${OBJECTARX_HLR_INCLUDE_DIR}")
    target_compile_definitions(DuctSystemDesignerUi PRIVATE
        DSD_SECTION_TEST_HLR DSD_HLR_API_VERSION=${_dsd_hlr_api})
    target_link_libraries(DuctSystemDesignerUi PRIVATE "${OBJECTARX_HLR_LIBRARY}" delayimp)
    target_link_options(DuctSystemDesignerUi PRIVATE "/DELAYLOAD:AsdkHlrApi${_dsd_hlr_api}.dbx")
endif()
