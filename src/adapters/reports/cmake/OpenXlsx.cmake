option(DSD_FETCH_OPENXLSX "Fetch OpenXLSX into the build external folder when not installed" ON)
if(NOT TARGET OpenXLSX::OpenXLSX)
    find_package(OpenXLSX 0.5.1 CONFIG QUIET GLOBAL)
endif()
if(NOT TARGET OpenXLSX::OpenXLSX)
    if(NOT DSD_FETCH_OPENXLSX)
        message(FATAL_ERROR "OpenXLSX >= 0.5.1 is required. Install it or enable DSD_FETCH_OPENXLSX.")
    endif()
    include(FetchContent)
    set(OPENXLSX_CREATE_DOCS OFF CACHE BOOL "" FORCE)
    set(OPENXLSX_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
    set(OPENXLSX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(OPENXLSX_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
    set(OPENXLSX_ENABLE_LIBZIP OFF CACHE BOOL "" FORCE)
    set(PREFER_STATIC ON CACHE BOOL "" FORCE)
    # Keep the release static library and its dependencies on the host CRT, without MFC.
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_MFC_FLAG 0)
    set(FETCHCONTENT_BASE_DIR "${CMAKE_BINARY_DIR}/external")
    FetchContent_Declare(OpenXLSX
        GIT_REPOSITORY https://github.com/troldal/OpenXLSX.git
        GIT_TAG 85e4c1862d1ade5cdcaa001d990d26023a517dc2
        SOURCE_DIR "${CMAKE_BINARY_DIR}/external/openxlsx-src"
        BINARY_DIR "${CMAKE_BINARY_DIR}/external/openxlsx-build")
    FetchContent_MakeAvailable(OpenXLSX)
endif()

# OpenXLSX only forward-declares XML types in its public interface. Its installed
# package may bundle the backend library without installing the backend headers.
if(NOT TARGET pugixml::static AND NOT TARGET pugixml::pugixml)
    find_package(pugixml 1.15 CONFIG QUIET GLOBAL)
endif()
if(NOT TARGET pugixml::static AND NOT TARGET pugixml::pugixml)
    if(NOT DSD_FETCH_OPENXLSX)
        message(FATAL_ERROR "The Excel template adapter requires pugixml >= 1.15. Install it or enable DSD_FETCH_OPENXLSX.")
    endif()
    include(FetchContent)
    set(PUGIXML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_MFC_FLAG 0)
    FetchContent_Declare(dsd_report_xml
        GIT_REPOSITORY https://github.com/zeux/pugixml.git
        GIT_TAG v1.15
        GIT_SHALLOW TRUE
        SOURCE_DIR "${CMAKE_BINARY_DIR}/external/report-xml-src"
        BINARY_DIR "${CMAKE_BINARY_DIR}/external/report-xml-build"
        SUBBUILD_DIR "${CMAKE_BINARY_DIR}/external/report-xml-subbuild")
    FetchContent_MakeAvailable(dsd_report_xml)
endif()
