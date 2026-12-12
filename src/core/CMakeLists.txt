include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/YamlCpp.cmake")
add_library(dsd_core STATIC
    ductsystem/src/configs.cpp
    ductsystem/src/sheet_metal_component.cpp
    ductsystem/src/rectangular_models.cpp
    ductsystem/src/sheet_metal_node.cpp
    ductsystem/src/duct_fitting_tree.cpp
    ductsystem/src/duct_system.cpp
    ductsystem/src/duct_system_sizer.cpp
    ductsystem/src/visitors/sheet_metal_component_visitor.cpp
    ductsystem/src/visitors/area_calculator.cpp
    ductsystem/src/visitors/geometry_constructor.cpp
    ductsystem/src/visitors/geometry_3d_constructor.cpp
    ductsystem/src/visitors/pressure_loss_calculator.cpp
    geometry/src/primitives.cpp
    geometry/src/plan_paths.cpp
    geometry/src/geometric_representation.cpp
    geometry/src/source_geometry_repository.cpp
    geometry/src/rectangular_geometry_builder.cpp
    geometry/src/placement_context_manager.cpp
    sizing/src/models.cpp
    sizing/src/duct_sizer_config.cpp
    sizing/src/duct_sizer.cpp
    sizing/src/equal_velocity.cpp
    sizing/src/equal_friction.cpp
    pressureloss/src/component_info.cpp
    pressureloss/src/table_translator.cpp
    pressureloss/src/interpolators.cpp
    pressureloss/src/tabulated_data.cpp
    pressureloss/src/table_loaders.cpp
    pressureloss/src/pressure_loss_tables_manager.cpp
    pressureloss/src/duct_friction_calculator.cpp
    pressureloss/src/calculation_strategy.cpp
    pressureloss/src/pressure_loss_tree.cpp
)
add_library(dsd::core ALIAS dsd_core)

target_compile_features(dsd_core PUBLIC cxx_std_20)
set_target_properties(dsd_core PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(dsd_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/sizing/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/ductsystem/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/geometry/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/pressureloss/include"
)

# Static core consumers (application/ARX/tests) also link the YAML parser.
target_link_libraries(dsd_core PRIVATE yaml-cpp::yaml-cpp)
