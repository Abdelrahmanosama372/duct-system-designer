option(DSD_FETCH_JSON "Fetch nlohmann JSON when not installed" ON)
if(NOT TARGET nlohmann_json::nlohmann_json)
    find_package(nlohmann_json 3.11.3 CONFIG QUIET)
endif()
if(NOT TARGET nlohmann_json::nlohmann_json)
    if(NOT DSD_FETCH_JSON)
        message(FATAL_ERROR "nlohmann_json >= 3.11.3 is required, or enable DSD_FETCH_JSON.")
    endif()
    include(FetchContent)
    set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
    set(JSON_Install OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(dsd_json
        URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
        URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_DIR "${CMAKE_BINARY_DIR}/external/json-src"
        BINARY_DIR "${CMAKE_BINARY_DIR}/external/json-build"
        SUBBUILD_DIR "${CMAKE_BINARY_DIR}/external/json-subbuild")
    FetchContent_MakeAvailable(dsd_json)
endif()
