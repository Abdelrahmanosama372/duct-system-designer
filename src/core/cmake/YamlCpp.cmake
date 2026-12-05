option(DSD_FETCH_YAML_CPP "Fetch yaml-cpp into the build external folder when not installed" ON)
if(NOT TARGET yaml-cpp::yaml-cpp)
    find_package(yaml-cpp 0.8 CONFIG QUIET)
endif()
if(NOT TARGET yaml-cpp::yaml-cpp AND NOT TARGET yaml-cpp)
    if(NOT DSD_FETCH_YAML_CPP)
        message(FATAL_ERROR "yaml-cpp >= 0.8 is required. Install it or enable DSD_FETCH_YAML_CPP.")
    endif()
    include(FetchContent)
    set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
    set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(yaml-cpp
        GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
        GIT_TAG 0.8.0
        GIT_SHALLOW TRUE
        SOURCE_DIR "${CMAKE_BINARY_DIR}/external/yaml-cpp-src"
        BINARY_DIR "${CMAKE_BINARY_DIR}/external/yaml-cpp-build"
        SUBBUILD_DIR "${CMAKE_BINARY_DIR}/external/yaml-cpp-subbuild")
    # Core is also added by the standalone MFC adapter. Never build yaml-cpp with MFC.
    set(_dsd_saved_mfc_flag "${CMAKE_MFC_FLAG}")
    set(CMAKE_MFC_FLAG 0)
    FetchContent_MakeAvailable(yaml-cpp)
    set(CMAKE_MFC_FLAG "${_dsd_saved_mfc_flag}")
    set_target_properties(yaml-cpp PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
if(NOT TARGET yaml-cpp::yaml-cpp)
    add_library(yaml-cpp::yaml-cpp ALIAS yaml-cpp)
endif()
