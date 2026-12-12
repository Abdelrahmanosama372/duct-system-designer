# Application sources compile into the host module; there is no application library.
function(dsd_add_application_sources target)
    target_sources(${target} PRIVATE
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
