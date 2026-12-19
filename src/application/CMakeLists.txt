set(DSD_LICENSE_SERVER_URL "" CACHE STRING "Deployed DSD licensing Apps Script /exec URL")
if(DSD_LICENSE_SERVER_URL STREQUAL "")
    message(FATAL_ERROR "DSD_LICENSE_SERVER_URL is required. Supply -DDSD_LICENSE_SERVER_URL=<deployed HTTPS /exec URL>.")
elseif(NOT DSD_LICENSE_SERVER_URL MATCHES "^https://script[.]google[.]com/macros/s/[A-Za-z0-9_-]+/exec$")
    message(FATAL_ERROR "DSD_LICENSE_SERVER_URL must be the deployed HTTPS Google Apps Script /exec URL.")
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Json.cmake")
function(dsd_add_licensing_sources target)
    target_sources(${target} PRIVATE
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/licensing/license_configuration.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/licensing/license_time.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/licensing/license_token_verifier.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/licensing/license_server_client.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/licensing/license_manager.cpp")
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/include")
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE DSD_LICENSE_SERVER_URL="${DSD_LICENSE_SERVER_URL}")
    target_link_libraries(${target} PRIVATE nlohmann_json::nlohmann_json)
endfunction()

# Application sources compile into the host module; there is no application library.
function(dsd_add_application_sources target)
    dsd_add_licensing_sources(${target})
    target_sources(${target} PRIVATE
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/licensing/machine_identity.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/section_generation.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_selection.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/riser_flow_summary.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/multi_level_model_builder.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/riser_symbol_factory.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/multi_level_riser_fittings.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/multi_level_floor_models.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/multi_level_model_inputs.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/multi_level_processor.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/multi_level_topology.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/multi_level_drawing.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/multi_level_network.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_branch_exclusion.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/reports/duct_weight_report.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/reports/duct_fitting_weight_report.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/reports/pressure_loss_report_1.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/reports/pressure_loss_report_2.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/application.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_processing.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_properties.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_analyzer.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_input_resolver.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_analysis_config.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_registration.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_sizing_configuration.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/friction_velocity_service.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_topology_analyzer.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/duct_system_builder.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_geometry_generator.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_model_builder.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_3d_generator.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_pressure_loss.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_elevation_planner.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/duct_annotations.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_record_codec.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_recovery.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_discovery.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_segmentor.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_equipment.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/network_topology.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/visualization_rectangle_factory.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/visualization_text_factory.cpp"
    )
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/include"
    )
    target_link_libraries(${target} PRIVATE dsd::core)
endfunction()
