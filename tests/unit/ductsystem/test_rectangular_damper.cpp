#include "ductsystem/duct_system.hpp"
#include "ductsystem/models/rectangular/rectangular_damper.hpp"
#include "ductsystem/visitors/sheet_metal_component_const_visitor.hpp"
#include "ductsystem/visitors/sheet_metal_component_visitor.hpp"
#include "geometry/spatial_placement.hpp"
#include "test_helpers.hpp"
#include <numbers>

namespace dsd::ductsystem::test {
namespace {
class DamperModelTest : public ::testing::TestWithParam<DamperType> {};

TEST_P(DamperModelTest, CreatesInlineEquipmentWithOwnIdentityAndDefaultLength) {
    const RectangularDamper damper{17, 350, pressure, material, GetParam(), 400, 200};
    EXPECT_EQ(damper.id, 17);
    EXPECT_EQ(damper.type, GetParam());
    EXPECT_DOUBLE_EQ(damper.flow, 350);
    EXPECT_EQ(damper.pressure_level, pressure);
    EXPECT_EQ(damper.material, material);
    EXPECT_EQ(damper.width, 400);
    EXPECT_EQ(damper.height, 200);
    EXPECT_DOUBLE_EQ(damper.length, 150);
}

TEST_P(DamperModelTest, ConnectsBetweenNeighboringDuctsInOwningNetwork) {
    auto upstream =
        std::make_shared<SheetMetalNode>(std::make_unique<RectangularDuct>(0, 350, pressure, material, 400, 200, 2000));
    auto downstream =
        std::make_shared<SheetMetalNode>(std::make_unique<RectangularDuct>(1, 350, pressure, material, 400, 200, 2000));
    auto damper = std::make_shared<SheetMetalNode>(
        std::make_unique<RectangularDamper>(2, 350, pressure, material, GetParam(), 400, 200));
    upstream->add_child(downstream);
    upstream->insert_between(*downstream, damper);
    DuctSystem system{"NET-007", DuctFittingTree{upstream}, {material, pressure, {150, 300, 1}, SystemType::Supply}};
    EXPECT_EQ(system.system_name(), "NET-007");
    EXPECT_EQ(system.preorder_traversal(),
              (std::vector<SheetMetalNode *>{upstream.get(), damper.get(), downstream.get()}));
    EXPECT_EQ(damper->parent().lock(), upstream);
    ASSERT_EQ(damper->children().size(), 1);
    EXPECT_EQ(damper->children().front(), downstream);
    EXPECT_EQ(downstream->parent().lock(), damper);
    const auto &equipment = dynamic_cast<const RectangularDamper &>(damper->component());
    const auto &duct = dynamic_cast<const RectangularDuct &>(downstream->component());
    EXPECT_EQ(equipment.width, duct.width);
    EXPECT_EQ(equipment.height, duct.height);
    EXPECT_FALSE(damper->is_duct_fitting());
    const auto &immutable = system;
    EXPECT_EQ(immutable.preorder_traversal().size(), 3);
    EXPECT_EQ(immutable.level_order_traversal().size(), 3);
}

TEST_P(DamperModelTest, UsesExistingSpatialPlacementForHorizontalAndVerticalAxes) {
    const RectangularDamper damper{17, 350, pressure, material, GetParam(), 400, 200, 225};
    geometry::SpatialPlacements placements;
    placements.emplace(damper.id, geometry::ComponentPlacement3D::from_angles({100, 200, 3000}, std::numbers::pi / 2));
    const auto horizontal = placements.at(damper.id).at(damper.length);
    EXPECT_NEAR(horizontal.x, 100, 1e-9);
    EXPECT_NEAR(horizontal.y, 425, 1e-9);
    EXPECT_NEAR(horizontal.z, 3000, 1e-9);
    placements.at(damper.id) = geometry::ComponentPlacement3D::from_angles({100, 200, 3000}, 0, -std::numbers::pi / 2);
    const auto vertical = placements.at(damper.id).at(damper.length);
    EXPECT_NEAR(vertical.x, 100, 1e-9);
    EXPECT_NEAR(vertical.y, 200, 1e-9);
    EXPECT_NEAR(vertical.z, 2775, 1e-9);
}

INSTANTIATE_TEST_SUITE_P(DamperTypes, DamperModelTest, ::testing::Values(DamperType::Manual, DamperType::Motorized));

TEST(DamperModelValidation, RejectsUnknownType) {
    EXPECT_THROW((void)(RectangularDamper{0, 100, pressure, material, static_cast<DamperType>(99), 400, 200}),
                 std::invalid_argument);
}

class InvalidDamperDimensionTest : public ::testing::TestWithParam<double> {};

TEST_P(InvalidDamperDimensionTest, RejectsInvalidWidthHeightAndLength) {
    EXPECT_THROW((void)(RectangularDamper{0, 100, pressure, material, DamperType::Manual, GetParam(), 200}),
                 std::invalid_argument);
    EXPECT_THROW((void)(RectangularDamper{0, 100, pressure, material, DamperType::Manual, 400, GetParam()}),
                 std::invalid_argument);
    EXPECT_THROW((void)(RectangularDamper{0, 100, pressure, material, DamperType::Manual, 400, 200, GetParam()}),
                 std::invalid_argument);
}

INSTANTIATE_TEST_SUITE_P(DamperValidation, InvalidDamperDimensionTest,
                         ::testing::Values(0.0, -1.0, std::numeric_limits<double>::quiet_NaN(),
                                           std::numeric_limits<double>::infinity(),
                                           -std::numeric_limits<double>::infinity()),
                         invalid_number_name);

TEST(DamperModelValidation, RetainsBaseIdentifierAndAirflowValidation) {
    EXPECT_THROW((void)(RectangularDamper{-1, 100, pressure, material, DamperType::Manual, 400, 200}),
                 std::invalid_argument);
    EXPECT_THROW((void)(RectangularDamper{0, -1, pressure, material, DamperType::Manual, 400, 200}),
                 std::invalid_argument);
    EXPECT_NO_THROW((void)(RectangularDamper{0, 0, pressure, material, DamperType::Manual, 400, 200}));
}

TEST(DamperModelValidation, RetainsMaterialAndPressureValidation) {
    EXPECT_THROW(
        (void)(RectangularDamper{0, 100, static_cast<PressureLevel>(99), material, DamperType::Manual, 400, 200}),
        std::invalid_argument);
    EXPECT_THROW((void)(RectangularDamper{0, 100, pressure, static_cast<Material>(99), DamperType::Manual, 400, 200}),
                 std::invalid_argument);
}

TEST(DamperModelLifecycle, TreeOwnsEquipmentAndReleasesItWithTheNetwork) {
    std::weak_ptr<SheetMetalNode> observer;
    {
        auto root = duct_node(0);
        auto damper = std::make_shared<SheetMetalNode>(
            std::make_unique<RectangularDamper>(1, 100, pressure, material, DamperType::Manual, 400, 200));
        observer = damper;
        root->add_child(damper);
        damper.reset();
        DuctSystem network{"NET-001", DuctFittingTree{root}, {material, pressure, {150, 300, 1}, SystemType::Supply}};
        EXPECT_FALSE(observer.expired());
    }
    EXPECT_TRUE(observer.expired());
}

TEST(DamperModelLifecycle, DuplicateComponentIdentityIsRejectedByExistingTree) {
    auto root = duct_node(0);
    root->add_child(std::make_shared<SheetMetalNode>(
        std::make_unique<RectangularDamper>(0, 100, pressure, material, DamperType::Manual, 400, 200)));
    DuctSystem network{"NET-001", DuctFittingTree{root}, {material, pressure, {150, 300, 1}, SystemType::Supply}};
    EXPECT_THROW((void)network.preorder_traversal(), std::invalid_argument);
}

class DamperDispatchVisitor : public SheetMetalComponentVisitor, public SheetMetalComponentConstVisitor {
public:
    RectangularDamper *mutable_damper = nullptr;
    const RectangularDamper *const_damper = nullptr;

    void visit_rectangular_damper(RectangularDamper &c) override {
        mutable_damper = &c;
    }

    void visit_rectangular_damper(const RectangularDamper &c) override {
        const_damper = &c;
    }

    void visit_rectangular_duct(RectangularDuct &) override {
    }

    void visit_rectangular_elbow(RectangularElbow &) override {
    }

    void visit_rectangular_shoetakeoff(RectangularShoeTakeoff &) override {
    }

    void visit_rectangular_reducer(RectangularReducer &) override {
    }

    void visit_rectangular_endcap(RectangularEndcap &) override {
    }

    void visit_rectangular_duct(const RectangularDuct &) override {
    }

    void visit_rectangular_elbow(const RectangularElbow &) override {
    }

    void visit_rectangular_shoetakeoff(const RectangularShoeTakeoff &) override {
    }

    void visit_rectangular_reducer(const RectangularReducer &) override {
    }

    void visit_rectangular_endcap(const RectangularEndcap &) override {
    }
};

TEST(DamperModelVisitor, DispatchesThroughMutableAndConstBaseReferences) {
    RectangularDamper damper{17, 350, pressure, material, DamperType::Motorized, 400, 200};
    DamperDispatchVisitor visitor;
    SheetMetalComponent &mutable_base = damper;
    visitor.visit(mutable_base);
    EXPECT_EQ(visitor.mutable_damper, &damper);
    const SheetMetalComponent &const_base = damper;
    const_base.accept(visitor);
    EXPECT_EQ(visitor.const_damper, &damper);
}

} // namespace
} // namespace dsd::ductsystem::test
