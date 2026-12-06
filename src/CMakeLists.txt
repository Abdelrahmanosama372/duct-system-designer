add_subdirectory(core)
add_subdirectory(application)
add_subdirectory(adapters/reports)

if(DSD_BUILD_AUTOCAD)
    add_subdirectory(adapters/autocad)
endif()
