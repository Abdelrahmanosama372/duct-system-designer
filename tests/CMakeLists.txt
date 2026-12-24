find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(sizing_tests
    unit/sizing/test_models.cpp
    unit/sizing/test_duct_sizer_config.cpp
    unit/sizing/test_duct_sizer.cpp
    unit/sizing/test_equal_velocity.cpp
    unit/sizing/test_equal_friction.cpp
)
target_link_libraries(sizing_tests PRIVATE dsd::core GTest::gtest_main)
set_target_properties(sizing_tests PROPERTIES CXX_EXTENSIONS OFF)
gtest_discover_tests(sizing_tests NO_PRETTY_VALUES)

add_executable(ductsystem_tests
    unit/ductsystem/test_component_models.cpp
    unit/ductsystem/test_rectangular_duct.cpp
    unit/ductsystem/test_rectangular_fittings.cpp
    unit/ductsystem/test_configs.cpp
    unit/ductsystem/test_sheet_metal_node.cpp
    unit/ductsystem/test_duct_fitting_tree.cpp
    unit/ductsystem/test_duct_system.cpp
    unit/ductsystem/visitors/test_sheet_metal_component_visitor.cpp
    unit/ductsystem/visitors/test_area_calculator.cpp
)
target_link_libraries(ductsystem_tests PRIVATE dsd::core GTest::gtest_main)
set_target_properties(ductsystem_tests PROPERTIES CXX_EXTENSIONS OFF)
gtest_discover_tests(ductsystem_tests NO_PRETTY_VALUES)

add_executable(geometry_tests
    unit/geometry/test_primitives.cpp
    unit/geometry/test_plan_paths.cpp
    unit/geometry/test_rectangular_geometry_builder.cpp
    unit/geometry/test_placement.cpp
    unit/geometry/test_section_volume.cpp
    integration/test_rectangular_geometry_pipeline.cpp
)
target_link_libraries(geometry_tests PRIVATE dsd::core GTest::gtest_main)
set_target_properties(geometry_tests PROPERTIES CXX_EXTENSIONS OFF)
gtest_discover_tests(geometry_tests NO_PRETTY_VALUES)

add_executable(application_tests
    application/licensing/test_machine_identity.cpp
    application/test_section_generation.cpp
    application/test_application.cpp
    application/test_multi_level_network.cpp
    application/test_multi_level_topology.cpp
    application/test_multi_level_processing.cpp
    application/test_multi_level_model.cpp
    application/test_network_discovery.cpp
    application/test_network_segmentor.cpp
    application/test_visualization_rectangle_factory.cpp
    application/test_visualization_text_factory.cpp
    application/test_network_flow_sources.cpp
    application/test_network_branch_exclusion.cpp
    application/test_terminal_dangling_ducts.cpp
    application/test_network_processing.cpp
    application/test_network_properties.cpp
    application/test_network_batch_properties.cpp
    application/test_network_selection.cpp
    application/test_network_registration.cpp
    application/test_network_analyzer.cpp
    application/test_friction_velocity_baseline.cpp
    application/test_network_generation.cpp
    application/test_network_3d.cpp
    application/test_network_pressure_loss.cpp
    application/test_elevation_generation.cpp
    application/test_duct_annotations.cpp
    application/test_multi_level_persistence.cpp
    application/test_network_persistence.cpp
)
dsd_add_application_sources(application_tests)
target_link_libraries(application_tests PRIVATE GTest::gtest_main)
set_target_properties(application_tests PROPERTIES CXX_EXTENSIONS OFF)
gtest_discover_tests(application_tests NO_PRETTY_VALUES)

add_executable(pressureloss_tests
    unit/pressureloss/test_tables.cpp
    unit/pressureloss/test_calculation.cpp)
target_link_libraries(pressureloss_tests PRIVATE dsd::core GTest::gtest_main)
target_compile_definitions(pressureloss_tests PRIVATE
    DSD_PRESSURE_LOSS_DATA_DIR="${PROJECT_SOURCE_DIR}/data/pressure_loss")
set_target_properties(pressureloss_tests PROPERTIES CXX_EXTENSIONS OFF)
gtest_discover_tests(pressureloss_tests NO_PRETTY_VALUES)

target_compile_definitions(application_tests PRIVATE
    DSD_PRESSURE_LOSS_DATA_DIR="${PROJECT_SOURCE_DIR}/data/pressure_loss")

add_executable(report_tests
    reports/test_excel_export.cpp
    reports/test_multi_level_reports.cpp)
dsd_add_application_sources(report_tests)
dsd_add_report_export_sources(report_tests)
target_link_libraries(report_tests PRIVATE GTest::gtest_main)
target_compile_definitions(report_tests PRIVATE DSD_REPORT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
gtest_discover_tests(report_tests NO_PRETTY_VALUES)

# Pure CNG tests use synthetic identities and require neither AutoCAD nor hardware reads.
if(WIN32)
    add_executable(machine_fingerprint_tests
        windows/test_machine_fingerprint.cpp
        "${PROJECT_SOURCE_DIR}/src/application/src/licensing/machine_identity.cpp")
    dsd_add_windows_identity_sources(machine_fingerprint_tests)
    target_link_libraries(machine_fingerprint_tests PRIVATE GTest::gtest_main)
    set_target_properties(machine_fingerprint_tests PROPERTIES CXX_EXTENSIONS OFF)
    gtest_discover_tests(machine_fingerprint_tests NO_PRETTY_VALUES)

    option(DSD_TEST_MACHINE_IDENTITY_INTEGRATION "Run hardware-dependent Windows identity tests" OFF)
    if(DSD_TEST_MACHINE_IDENTITY_INTEGRATION)
        add_executable(machine_identity_integration_tests
            windows/test_machine_identity_collection.cpp
            "${PROJECT_SOURCE_DIR}/src/application/src/licensing/machine_identity.cpp")
        dsd_add_windows_identity_sources(machine_identity_integration_tests)
        target_link_libraries(machine_identity_integration_tests PRIVATE GTest::gtest_main)
        set_target_properties(machine_identity_integration_tests PROPERTIES CXX_EXTENSIONS OFF)
        add_test(NAME MachineIdentityIntegration COMMAND machine_identity_integration_tests)
        set_tests_properties(MachineIdentityIntegration PROPERTIES LABELS "windows;integration" TIMEOUT 180)
    endif()
endif()

add_executable(licensing_tests
    application/licensing/test_license_manager.cpp
    application/licensing/test_license_token.cpp
    application/licensing/test_license_server_client.cpp)
dsd_add_licensing_sources(licensing_tests)
target_link_libraries(licensing_tests PRIVATE GTest::gtest_main)
set_target_properties(licensing_tests PROPERTIES CXX_EXTENSIONS OFF)
gtest_discover_tests(licensing_tests NO_PRETTY_VALUES)

if(WIN32)
    add_executable(licensing_windows_tests windows/test_license_services.cpp
        "${PROJECT_SOURCE_DIR}/src/application/src/licensing/machine_identity.cpp")
    dsd_add_licensing_sources(licensing_windows_tests)
    dsd_add_windows_licensing_sources(licensing_windows_tests)
    target_link_libraries(licensing_windows_tests PRIVATE GTest::gtest_main)
    target_compile_definitions(licensing_windows_tests PRIVATE
        DSD_LICENSE_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/licensing")
    set_target_properties(licensing_windows_tests PROPERTIES CXX_EXTENSIONS OFF)
    gtest_discover_tests(licensing_windows_tests NO_PRETTY_VALUES)

    option(DSD_TEST_LICENSE_SERVER_INTEGRATION "Build opt-in tests against the actual Apps Script deployment" OFF)
    if(DSD_TEST_LICENSE_SERVER_INTEGRATION)
        add_executable(license_server_integration_tests windows/test_license_server_live.cpp
            "${PROJECT_SOURCE_DIR}/src/application/src/licensing/machine_identity.cpp")
        dsd_add_licensing_sources(license_server_integration_tests)
        dsd_add_windows_licensing_sources(license_server_integration_tests)
        target_link_libraries(license_server_integration_tests PRIVATE GTest::gtest_main)
        add_test(NAME LicenseServerLive COMMAND license_server_integration_tests)
        set_tests_properties(LicenseServerLive PROPERTIES LABELS "windows;integration;licensing" TIMEOUT 300)
    endif()
endif()
