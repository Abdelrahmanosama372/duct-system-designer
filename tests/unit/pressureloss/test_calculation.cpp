#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "ductsystem/visitors/pressure_loss_calculator.hpp"
#include "pressureloss/duct_friction_calculator.hpp"
#include "pressureloss/pressure_loss_tree.hpp"
#include <gtest/gtest.h>
#include <numbers>
namespace dsd::pressureloss::test {
namespace {
using namespace ductsystem;
constexpr auto material = Material::GalvanizedSteel;
constexpr auto pressure = PressureLevel::LowPressure;
std::shared_ptr<SheetMetalNode> duct(int id, double flow = 1000, double w = 400, double h = 200,
                                     double length = 2000) {
    return std::make_shared<SheetMetalNode>(
        std::make_unique<RectangularDuct>(id, flow, pressure, material, w, h, length));
}
std::shared_ptr<const DuctSystem> system(std::shared_ptr<SheetMetalNode> root,
                                         SystemType type = SystemType::Supply) {
    return std::make_shared<const DuctSystem>(
        "pressure-test", DuctFittingTree{std::move(root)},
        DuctSystemConfig{material, pressure, {150, 300, 1.5}, type});
}
class PressureCalculation : public ::testing::Test {
  protected:
    PressureLossTablesManager tables{std::filesystem::path{DSD_PRESSURE_LOSS_DATA_DIR} /
                                     "config.yaml"};
    AirProperties air{1.2, 1.8e-5, 0.00015};
};
TEST_F(PressureCalculation,
       StraightDuctUsesSharedFrictionAndReportsRectangularVelocityEnergyWithoutDensity) {
    auto model = system(duct(1));
    PressureLossCalculatorVisitor visitor{*model, tables, air};
    visitor.calculate();
    const auto loss = visitor.results().at(1).front();
    const double velocity = 1000 * 0.0004719474432 / 0.08;
    EXPECT_NEAR(loss.reference_velocity_m_s, velocity, 1e-12);
    EXPECT_NEAR(loss.velocity_energy_m2_s2, velocity * velocity / 2, 1e-12);
    const auto calculator = DuctFrictionCalculator{air};
    const double diameter = calculator.equivalent_diameter_mm(400, 200);
    EXPECT_NEAR(loss.pressure_loss_pa, calculator.pressure_loss_pa_m(1000, diameter) * 2, 1e-10);
    EXPECT_NEAR(loss.pressure_loss_pa,
                loss.loss_coefficient * air.density_kg_m3 * loss.velocity_energy_m2_s2, 1e-12);
}
TEST_F(PressureCalculation, ElbowComposesBaseAndAngleFactorAndVerticalDimensionSwap) {
    for (bool vertical : {false, true}) {
        auto root = duct(1);
        auto elbow = std::make_shared<SheetMetalNode>(std::make_unique<RectangularElbow>(
            2, 1000, pressure, material, std::numbers::pi / 4, 400, 200,
            vertical ? ElbowOrientation::Downward : ElbowOrientation::Horizontal));
        root->add_child(elbow);
        auto model = system(root);
        PressureLossCalculatorVisitor visitor{*model, tables, air};
        visitor.calculate();
        const auto loss = visitor.results().at(2).front();
        EXPECT_NEAR(loss.loss_coefficient, (vertical ? 0.13 : 0.18) * 0.6, 1e-12);
        ASSERT_EQ(loss.table_coefficients.size(), 2);
        EXPECT_EQ(loss.table_coefficients[0].table_id, "cr3_1_cp");
    }
}
TEST_F(PressureCalculation, ReducerUsesLargerIncludedAngleAndOutletVelocityIgnoresRotation) {
    auto root = duct(1, 500);
    auto reducer = std::make_unique<RectangularReducer>(2, 500, pressure, material, 400, 200, 400,
                                                        200, 800, 300, 200);
    reducer->outlet_rotation = 0.5;
    root->add_child(std::make_shared<SheetMetalNode>(std::move(reducer)));
    auto model = system(root);
    PressureLossCalculatorVisitor visitor{*model, tables, air};
    visitor.calculate();
    const auto loss = visitor.results().at(2).front();
    // Area ratio 3, angle 90 degrees: halfway between rows 2 (1.3) and 4 (10.24).
    EXPECT_NEAR(loss.loss_coefficient, 5.77, 1e-12);
    EXPECT_NEAR(loss.reference_velocity_m_s, 500 * 0.0004719474432 / 0.24, 1e-12);
}
TEST_F(PressureCalculation, TakeoffKeepsBranchAndStraightLossesOnTheirOwnRoutes) {
    auto root = duct(1);
    auto shoe = std::make_shared<SheetMetalNode>(std::make_unique<RectangularShoeTakeoff>(
        2, 500, pressure, material, TakeoffSide::Left, 400, 200, 3, 150));
    shoe->add_child(duct(3, 500));
    root->add_child(shoe);
    root->add_child(duct(4, 500));
    auto model = system(root);
    PressureLossCalculatorVisitor visitor{*model, tables, air};
    visitor.calculate();
    const auto &loss = visitor.results().at(2);
    ASSERT_EQ(loss.size(), 2);
    EXPECT_DOUBLE_EQ(loss[0].loss_coefficient, 3.1);
    EXPECT_DOUBLE_EQ(loss[1].loss_coefficient, 0.99);
    EXPECT_EQ(loss[0].flow_path, FlowPath::Branch);
    EXPECT_EQ(loss[1].flow_path, FlowPath::Straight);
    auto tree =
        PressureLossTree::build(model, visitor.results(), {{3, "AT-branch"}, {4, "AT-straight"}});
    const auto routes = tree.terminal_routes();
    ASSERT_EQ(routes.size(), 2);
    for (const auto &route : routes) {
        std::size_t shoe_nodes = 0;
        for (auto index : route.node_indices)
            if (tree.nodes()[index].loss.component_id == 2) {
                ++shoe_nodes;
                EXPECT_EQ(tree.nodes()[index].loss.flow_path,
                          route.terminal_id == "AT-branch" ? FlowPath::Branch : FlowPath::Straight);
            }
        EXPECT_EQ(shoe_nodes, 1);
    }
    const double shared = visitor.results().at(1)[0].pressure_loss_pa;
    EXPECT_NEAR(tree.maximum_pressure_loss(),
                shared + loss[0].pressure_loss_pa + visitor.results().at(3)[0].pressure_loss_pa,
                1e-10);
    EXPECT_EQ(tree.maximum_pressure_route().terminal_id, "AT-branch");
    EXPECT_EQ(&tree.component(2), &shoe->component());
}
TEST_F(PressureCalculation, OpposingBranchesUseTheFullCommonFlowAndHaveNoStraightLossOrCapRoute) {
    auto root = duct(1);
    for (int i = 0; i < 2; ++i) {
        auto shoe = std::make_shared<SheetMetalNode>(std::make_unique<RectangularShoeTakeoff>(
            2 + i * 2, 500, pressure, material, i ? TakeoffSide::Right : TakeoffSide::Left, 400,
            200, 3 + i * 2, 150));
        shoe->add_child(duct(3 + i * 2, 500));
        root->add_child(shoe);
    }
    root->add_child(std::make_shared<SheetMetalNode>(
        std::make_unique<RectangularEndcap>(6, 0, pressure, material, 400, 200)));
    auto model = system(root);
    PressureLossCalculatorVisitor visitor{*model, tables, air};
    visitor.calculate();
    EXPECT_FALSE(visitor.results().contains(6));
    for (int id : {2, 4}) {
        ASSERT_EQ(visitor.results().at(id).size(), 1);
        EXPECT_DOUBLE_EQ(visitor.results().at(id)[0].loss_coefficient, 3.1);
    }
    const auto tree =
        PressureLossTree::build(model, visitor.results(), {{3, "AT-left"}, {5, "AT-right"}});
    EXPECT_EQ(tree.terminal_routes().size(), 2);
    EXPECT_TRUE(std::none_of(tree.nodes().begin(), tree.nodes().end(),
                             [](const auto &node) { return node.loss.component_id == 6; }));
}
TEST_F(PressureCalculation, ZeroFlowZerosTheComponentAndAllDescendantsWithoutLoadingTables) {
    auto root = duct(1, 0);
    root->add_child(duct(2, 500));
    auto elbow = std::make_shared<SheetMetalNode>(
        std::make_unique<RectangularElbow>(3, 500, pressure, material, std::numbers::pi / 2));
    root->add_child(elbow);
    auto model = system(root);
    auto config = tables.config();
    for (auto &[id, path] : config.tables) {
        (void)id;
        path = "nonexistent.yaml";
    }
    PressureLossTablesManager missing{config};
    PressureLossCalculatorVisitor visitor{*model, missing, air};
    visitor.calculate();
    for (const auto &[id, losses] : visitor.results()) {
        (void)id;
        const auto &loss = losses[0];
        EXPECT_DOUBLE_EQ(loss.pressure_loss_pa, 0);
        EXPECT_DOUBLE_EQ(loss.loss_coefficient, 0);
        EXPECT_DOUBLE_EQ(loss.flow_cfm, 0);
        EXPECT_DOUBLE_EQ(loss.velocity_energy_m2_s2, 0);
        EXPECT_TRUE(loss.table_coefficients.empty());
    }
}
TEST_F(PressureCalculation, ZeroDemandBranchDoesNotSuppressLossOnTheIndependentMainPath) {
    auto root = duct(1);
    auto shoe = std::make_shared<SheetMetalNode>(std::make_unique<RectangularShoeTakeoff>(
        2, 0, pressure, material, TakeoffSide::Left, 400, 200, 3, 150));
    shoe->add_child(duct(3, 500));
    root->add_child(shoe);
    root->add_child(duct(4, 1000));
    auto model = system(root);
    PressureLossCalculatorVisitor visitor{*model, tables, air};
    visitor.calculate();
    const auto &losses = visitor.results().at(2);
    ASSERT_EQ(losses.size(), 2);
    EXPECT_DOUBLE_EQ(losses[0].pressure_loss_pa, 0);
    EXPECT_TRUE(losses[0].table_coefficients.empty());
    EXPECT_DOUBLE_EQ(visitor.results().at(3)[0].pressure_loss_pa, 0);
    EXPECT_DOUBLE_EQ(losses[1].loss_coefficient, 0.03);
    EXPECT_GT(losses[1].pressure_loss_pa, 0);
    auto tree = PressureLossTree::build(model, visitor.results(), {{3, "AT-zero"}, {4, "AT-main"}});
    EXPECT_EQ(tree.maximum_pressure_route().terminal_id, "AT-main");
}
TEST_F(PressureCalculation, RejectsUnsupportedSystemsAndRetainsNoPartialResultsOnLookupFailure) {
    auto model = system(duct(1), SystemType::Return);
    PressureLossCalculatorVisitor unsupported{*model, tables, air};
    EXPECT_THROW(unsupported.calculate(), std::invalid_argument);
    auto root = duct(1);
    root->add_child(std::make_shared<SheetMetalNode>(std::make_unique<RectangularElbow>(
        2, 1000, pressure, material, std::numbers::pi / 2, 400, 200)));
    model = system(root);
    auto config = tables.config();
    config.tables.at("cr3_1_cp") = "missing.yaml";
    PressureLossTablesManager missing{config};
    PressureLossCalculatorVisitor visitor{*model, missing, air};
    EXPECT_THROW(visitor.calculate(), std::invalid_argument);
    EXPECT_TRUE(visitor.results().empty());
}
TEST_F(PressureCalculation, TreeRejectsUnresolvedEndpointsAndMismatchedComponentResults) {
    auto root = duct(1);
    root->add_child(duct(2));
    auto model = system(root);
    ComponentPressureLoss a;
    a.component_id = 1;
    ComponentPressureLoss b;
    b.component_id = 2;
    const std::map<int, std::vector<ComponentPressureLoss>> losses{{1, {a}}, {2, {b}}};
    EXPECT_THROW((void)PressureLossTree::build(model, losses, {{3, "missing"}}),
                 std::invalid_argument);
    EXPECT_THROW((void)PressureLossTree::build(model, losses, {{1, "not-a-neck"}}),
                 std::invalid_argument);
    b.component_id = 99;
    EXPECT_THROW((void)PressureLossTree::build(model, {{1, {a}}, {2, {b}}}, {{2, "AT"}}),
                 std::invalid_argument);
}
TEST_F(PressureCalculation,
       MaximumRoutePreservesNegativeCoefficientsAndDoesNotTreatZeroAsTheMaximum) {
    auto root = duct(1);
    root->add_child(duct(2));
    root->add_child(duct(3));
    auto model = system(root);
    ComponentPressureLoss a;
    a.component_id = 1;
    a.pressure_loss_pa = -10;
    ComponentPressureLoss b;
    b.component_id = 2;
    b.pressure_loss_pa = -5;
    ComponentPressureLoss c;
    c.component_id = 3;
    c.pressure_loss_pa = -1;
    auto tree =
        PressureLossTree::build(model, {{1, {a}}, {2, {b}}, {3, {c}}}, {{2, "AT-a"}, {3, "AT-b"}});
    EXPECT_DOUBLE_EQ(tree.maximum_pressure_loss(), -11);
    EXPECT_EQ(tree.maximum_pressure_route().component_ids, (std::vector<int>{1, 3}));
    model.reset();
    root.reset();
    EXPECT_EQ(tree.component(3).id, 3);
}
} // namespace
} // namespace dsd::pressureloss::test
