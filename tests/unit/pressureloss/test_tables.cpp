#include "pressureloss/pressure_loss_tables_manager.hpp"
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <limits>
#include <numbers>
#include <random>
namespace dsd::pressureloss::test {
namespace {
const std::filesystem::path data = DSD_PRESSURE_LOSS_DATA_DIR;
TEST(PressureLossInterpolation,
     LinearInterpolatesAndExtrapolatesBothEndsWithoutClampingNegativeResults) {
    const LinearInterpolator linear;
    EXPECT_DOUBLE_EQ(linear.interpolate(2, {0, 4}, {1, 9}), 5);
    EXPECT_DOUBLE_EQ(linear.interpolate(-2, {0, 4}, {1, 9}), -3);
    EXPECT_DOUBLE_EQ(linear.interpolate(6, {0, 4}, {1, 9}), 13);
    EXPECT_DOUBLE_EQ(linear.interpolate(4, {0, 4}, {1, 9}), 9);
}
TEST(PressureLossInterpolation, BilinearPreservesAnAffineSurfaceInsideAndOutsideEveryBoundary) {
    // f(row,column)=2+3*row-4*column+5*row*column.
    const std::vector<double> rows{1, 3}, columns{2, 6};
    const std::vector<std::vector<double>> values{{7, 11}, {33, 77}};
    for (double r : {-2., 1., 2., 3., 8.})
        for (double c : {-1., 2., 4., 6., 9.})
            EXPECT_NEAR(BilinearInterpolator{}.interpolate(r, c, rows, columns, values),
                        2 + 3 * r - 4 * c + 5 * r * c, 1e-10);
}
TEST(PressureLossInterpolation, RejectsUnorderedAxesMalformedShapesAndNonfiniteValues) {
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW((void)LinearInterpolator{}.interpolate(1, {0, 0}, {1, 2}), std::invalid_argument);
    EXPECT_THROW((void)LinearInterpolator{}.interpolate(1, {1, 0}, {1, 2}), std::invalid_argument);
    EXPECT_THROW((void)LinearInterpolator{}.interpolate(1, {0}, {1}), std::invalid_argument);
    EXPECT_THROW((void)LinearInterpolator{}.interpolate(nan, {0, 1}, {1, 2}),
                 std::invalid_argument);
    EXPECT_THROW((void)LinearInterpolator{}.interpolate(1, {0, 1}, {1}), std::invalid_argument);
    EXPECT_THROW((void)BilinearInterpolator{}.interpolate(0, 0, {0, 1}, {0, 1}, {{1, 2}}),
                 std::invalid_argument);
    EXPECT_THROW((void)BilinearInterpolator{}.interpolate(0, 0, {0, 1}, {0, 1}, {{1, nan}, {2, 3}}),
                 std::invalid_argument);
}
TEST(PressureLossTranslator, DerivesParametersFromPhysicalDataAndSwapsVerticalBendDimensions) {
    TableTranslator translator;
    PressureLossComponentInfo elbow =
        ElbowPressureLossInfo{{400, 200, 100}, 800, std::numbers::pi / 4, false};
    EXPECT_DOUBLE_EQ(translator.resolve("radius_to_width_ratio", elbow), 2);
    EXPECT_DOUBLE_EQ(translator.resolve("height_to_width_ratio", elbow), 0.5);
    EXPECT_DOUBLE_EQ(translator.resolve("elbow_angle", elbow), 45);
    elbow = ElbowPressureLossInfo{{400, 200, 100}, 400, -std::numbers::pi / 2, true};
    EXPECT_DOUBLE_EQ(translator.resolve("radius_to_width_ratio", elbow), 2);
    EXPECT_DOUBLE_EQ(translator.resolve("height_to_width_ratio", elbow), 2);
    EXPECT_DOUBLE_EQ(translator.resolve("elbow_angle", elbow), 90);
    EXPECT_THROW((void)translator.resolve("cr3_1_cp", elbow), std::invalid_argument);
    EXPECT_THROW((void)translator.resolve("branch_to_common_flow_ratio", elbow),
                 std::invalid_argument);
    PressureLossComponentInfo transition =
        ReducerPressureLossInfo{{400, 200, 100}, {800, 300, 100}, 200};
    EXPECT_DOUBLE_EQ(translator.resolve("outlet_to_inlet_area_ratio", transition), 3);
    EXPECT_DOUBLE_EQ(translator.resolve("transition_angle", transition), 90);
    PressureLossComponentInfo shoe =
        ShoeTakeoffPressureLossInfo{{400, 200, 1000}, {200, 100, 250}, {400, 200, 750}};
    EXPECT_DOUBLE_EQ(translator.resolve("branch_to_common_area_ratio", shoe), 0.25);
    EXPECT_DOUBLE_EQ(translator.resolve("branch_to_common_flow_ratio", shoe), 0.25);
    EXPECT_DOUBLE_EQ(translator.resolve("straight_to_common_area_ratio", shoe), 1);
    EXPECT_DOUBLE_EQ(translator.resolve("straight_to_common_flow_ratio", shoe), 0.75);
}
TEST(PressureLossYaml, LoadsAllSuppliedTablesAndPreservesTheirNumericalValues) {
    const YamlTableLoader loader;
    const auto elbow = loader.load(data / "tables/smooth_radius_elbow_loss.yaml");
    EXPECT_EQ(elbow.values.size(), 5);
    EXPECT_DOUBLE_EQ(elbow.values[0][0], 1.53);
    EXPECT_EQ(elbow.row.parameter, "radius_to_width_ratio");
    const auto transition = loader.load(data / "tables/pyramidal_transition_supply_loss.yaml");
    EXPECT_DOUBLE_EQ(transition.values.back().back(), 238.59);
    EXPECT_EQ(transition.values.size(), 10);
    const auto branch = loader.load(data / "tables/takeoff_45_branch_loss.yaml");
    EXPECT_EQ(branch.values.size(), 11);
    EXPECT_DOUBLE_EQ(branch.values.back().back(), 0.88);
    const auto straight = loader.load(data / "tables/takeoff_45_straight_loss.yaml");
    EXPECT_DOUBLE_EQ(straight.values[0][0], 2.36);
    EXPECT_DOUBLE_EQ(straight.values.back().back(), 0.03);
    const auto angle = loader.load(data / "tables/elbow_angle_factor.yaml");
    EXPECT_EQ(angle.values[0].size(), 11);
    EXPECT_DOUBLE_EQ(angle.values[0][3], 0.6);
}
TEST(PressureLossTables, SelectsAndCachesGenericTablesAndMultipliesNoEngineeringFactorsItself) {
    PressureLossTablesManager manager{data / "config.yaml"};
    const auto table =
        manager.table(ductsystem::SystemType::Supply, ComponentType::Elbow, "base_coefficient");
    EXPECT_EQ(table, manager.table(ductsystem::SystemType::Supply, ComponentType::Elbow,
                                   "base_coefficient"));
    const PressureLossComponentInfo info =
        ElbowPressureLossInfo{{400, 200, 100}, 800, std::numbers::pi / 4, false};
    EXPECT_DOUBLE_EQ(table->lookup(info), 0.18);
    EXPECT_DOUBLE_EQ(
        manager.table(ductsystem::SystemType::Supply, ComponentType::Elbow, "angle_factor")
            ->lookup(info),
        0.6);
    EXPECT_THROW((void)manager.table(ductsystem::SystemType::Return, ComponentType::Elbow,
                                     "base_coefficient"),
                 std::invalid_argument);
    EXPECT_THROW(
        (void)manager.table(ductsystem::SystemType::Supply, ComponentType::Elbow, "missing"),
        std::invalid_argument);
    EXPECT_THROW((void)manager.table(ductsystem::SystemType::Supply, ComponentType::Elbow,
                                     "base_coefficient", "sr4_2_co"),
                 std::invalid_argument);
}
TEST(PressureLossTables, PreservesNegativeExtrapolatedCoefficientsFromSuppliedElbowTable) {
    PressureLossTablesManager manager{data / "config.yaml"};
    const auto table =
        manager.table(ductsystem::SystemType::Supply, ComponentType::Elbow, "base_coefficient");
    EXPECT_NEAR(
        table->lookup(ElbowPressureLossInfo{{400, 200, 100}, 4000, std::numbers::pi / 2, false}),
        -0.14, 1e-12);
}
class TemporaryTables : public ::testing::Test {
  protected:
    std::filesystem::path folder;
    void SetUp() override {
        std::random_device random;
        do {
            folder = std::filesystem::temp_directory_path() /
                     ("dsd-pressure-tables-" + std::to_string(random()));
        } while (!std::filesystem::create_directory(folder));
    }
    void TearDown() override { std::filesystem::remove_all(folder); }
    void write(const std::string &text) { std::ofstream(folder / "table.yaml") << text; }
};
TEST_F(TemporaryTables, OptionalTablesAreExplicitlyAllowedAndCachedAfterLoading) {
    write("schema_version: 1\ntable:\n  id: custom\n  quantity: {unit: dimensionless}\n  "
          "data_type: 1d\n  axis: {name: elbow_angle, unit: degree, values: [0, 90]}\n  values: "
          "[0, 2]\n  interpolation: {method: linear, out_of_range: extrapolate}\n");
    auto config = YamlTableConfigLoader{}.load(data / "config.yaml");
    config.tables.emplace("custom", folder / "table.yaml");
    config.selections.at({ductsystem::SystemType::Supply, ComponentType::Elbow, "angle_factor"})
        .optional_tables = {"custom"};
    PressureLossTablesManager manager{config};
    const auto custom = manager.table(ductsystem::SystemType::Supply, ComponentType::Elbow,
                                      "angle_factor", "custom");
    std::filesystem::remove(folder / "table.yaml");
    EXPECT_EQ(custom, manager.table(ductsystem::SystemType::Supply, ComponentType::Elbow,
                                    "angle_factor", "custom"));
    EXPECT_DOUBLE_EQ(
        custom->lookup(ElbowPressureLossInfo{{100, 100, 100}, 200, std::numbers::pi / 4, false}),
        1);
    config.selections.begin()->second.optional_tables = {"nonexistent"};
    EXPECT_THROW((void)PressureLossTablesManager{config}, std::invalid_argument);
}
TEST_F(TemporaryTables, RejectsInvalidYamlAndMalformedNumericalDefinitions) {
    write("table: [");
    EXPECT_THROW((void)YamlTableLoader{}.load(folder / "table.yaml"), std::invalid_argument);
    write("schema_version: 2\ntable: {}\n");
    EXPECT_THROW((void)YamlTableLoader{}.load(folder / "table.yaml"), std::invalid_argument);
    auto definition = YamlTableLoader{}.load(data / "tables/smooth_radius_elbow_loss.yaml");
    definition.values[0].pop_back();
    EXPECT_THROW(definition.validate(), std::invalid_argument);
    definition = YamlTableLoader{}.load(data / "tables/smooth_radius_elbow_loss.yaml");
    definition.row.values[1] = definition.row.values[0];
    EXPECT_THROW(definition.validate(), std::invalid_argument);
    definition = YamlTableLoader{}.load(data / "tables/elbow_angle_factor.yaml");
    definition.out_of_range = "reject";
    EXPECT_THROW(definition.validate(), std::invalid_argument);
}
} // namespace
} // namespace dsd::pressureloss::test
