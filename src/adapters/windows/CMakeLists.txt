# Attach the ordinary Windows adapter directly to existing consumers.
function(dsd_add_windows_identity_sources target)
    if(NOT WIN32)
        message(FATAL_ERROR "Machine identity collection and CNG hashing require Windows.")
    endif()
    target_sources(${target} PRIVATE
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/machine_identity_provider.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/machine_fingerprint.cpp")
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/include"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../application/include")
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_link_libraries(${target} PRIVATE advapi32 ole32 oleaut32 wbemuuid bcrypt)
endfunction()
