#include "application/multi_level_model_builder.hpp"
#include "application/section_generation.hpp"
#include "multi_level_test_helpers.hpp"
#include <limits>

namespace dsd::application::test {
namespace {
TEST(SectionRegionState, EditsDoNotReplaceTheGeneratedDefinitionUntilGenerationSucceeds) {
    const SectionDefinition original{{0, 0, 0}, {4000, 0, 0}, 2000};
    SectionRegionState region(original);
    EXPECT_FALSE(region.needs_regeneration());
    auto changed = original;
    changed.depth = 3500;
    region.edit(changed);
    EXPECT_TRUE(region.needs_regeneration());
    EXPECT_DOUBLE_EQ(region.current().depth, 3500);
    // Failed generation does not call generated(), so the pending edit survives.
    EXPECT_TRUE(region.needs_regeneration());
    region.generated();
    EXPECT_FALSE(region.needs_regeneration());
    EXPECT_DOUBLE_EQ(region.current().depth, 3500);
}

TEST(SectionRegionState, ReversingTwiceAndRestoringDimensionsClearsTheDirtyState) {
    const SectionDefinition original{{50, 100, 0}, {4050, 100, 0}, 2000};
    SectionRegionState region(original);
    auto changed = original;
    changed.reverse = true;
    region.edit(changed);
    EXPECT_TRUE(region.needs_regeneration());
    changed.reverse = false;
    region.edit(changed);
    EXPECT_FALSE(region.needs_regeneration());
    changed.first.x = -450;
    region.edit(changed);
    EXPECT_TRUE(region.needs_regeneration());
    region.edit(original);
    EXPECT_FALSE(region.needs_regeneration());
}

TEST(SectionRegionState, EditingOneSectionDoesNotChangeAnotherSectionsPendingDefinition) {
    const SectionDefinition original{{0, 0, 0}, {4000, 0, 0}, 2000};
    SectionRegionState first(original), second(original);
    auto changed = original;
    changed.depth = 3000;
    first.edit(changed);
    EXPECT_TRUE(first.needs_regeneration());
    EXPECT_FALSE(second.needs_regeneration());
    EXPECT_DOUBLE_EQ(second.current().depth, 2000);
}

LevelBoundary boundary(std::string id, double elevation, double x = 0) {
    return {{id, L"Floor", elevation, "A1"}, {{{x - 100, -100}, {x + 5000, -100}, {x + 5000, 3000}, {x - 100, 3000}}}};
}

TEST(SectionGeneration, ResolvesCurrentAndNextFloorByElevationRegardlessOfProjectOrder) {
    auto current = boundary("LVL-1", 4000);
    const auto plan =
        plan_section({{0, 0, 0}, {4000, 0, 0}, 2000}, {current},
                     {{"LVL-3", L"Third", 12000, ""}, {"LVL-1", L"First", 4000, ""}, {"LVL-2", L"Second", 8000, ""}});
    ASSERT_TRUE(plan.level);
    ASSERT_TRUE(plan.above);
    EXPECT_EQ(plan.above->id, "LVL-2");
    EXPECT_EQ(plan.volume.bottom(), 4000);
    EXPECT_EQ(plan.volume.top(), 8000);
}

TEST(SectionGeneration, MissingLevelAndLastFloorKeepTheirRequiredOpenLimits) {
    const SectionDefinition cut{{0, 0, 0}, {4000, 0, 0}, 2000};
    const auto unknown = plan_section(cut, {}, {});
    EXPECT_FALSE(unknown.volume.bottom());
    EXPECT_FALSE(unknown.volume.top());
    auto top = boundary("LVL-1", 4000);
    const auto last = plan_section(cut, {top}, {top.level});
    EXPECT_EQ(last.volume.bottom(), 4000);
    EXPECT_FALSE(last.volume.top());
    EXPECT_FALSE(last.above);
}

TEST(SectionGeneration, ReversedCutFindsTheLevelOnItsRetainedSideAndRejectsAmbiguousBoundaries) {
    auto floor = boundary("LVL-1", 4000);
    const SectionDefinition cut{{0, 2000, 0}, {4000, 2000, 0}, 2000, true};
    EXPECT_TRUE(plan_section(cut, {floor}, {floor.level}).level);
    EXPECT_THROW((void)plan_section(cut, {floor, floor}, {floor.level}), std::invalid_argument);
}

TEST(SectionGeneration, NamesPreserveSpacesAndRejectPathsAndWindowsReservedNames) {
    EXPECT_EQ(normalize_section_name(L"  Section A-A  "), L"Section A-A");
    for (const auto *name :
         {L"", L"  ", L"../other", L"C:\\outside", L"A?B", L"CON", L"aux.dwg", L"LPT1", L"COM9", L"ending."})
        EXPECT_THROW((void)normalize_section_name(name), std::invalid_argument);
    EXPECT_EQ(normalize_section_name(L"COM10"), L"COM10");
}

RegisteredNetwork record() {
    auto network = two_level_network();
    RegisteredNetwork result{network, {}};
    result.model = std::make_shared<const NetworkModel>(MultiLevelNetworkModelBuilder{}.build(network, {150, 300, 1}));
    return result;
}

TEST(SectionGeneration, ReturnsAssembledModelsToTheSelectedFloorsDrawingCoordinatesWithoutAddingZTwice) {
    auto network = record();
    auto ground = boundary("LVL-0", 0, 7500);
    const auto plan =
        plan_section({{8000, 0, 0}, {11000, 0, 0}, 2000}, {ground}, {ground.level, {"LVL-1", L"First", 4000, "A2"}});
    const auto solids = prepare_section_solids(network, plan);
    ASSERT_FALSE(solids.empty());
    bool terminal = false;
    for (const auto &solid : solids) {
        EXPECT_FALSE(solid.white);
        EXPECT_EQ(solid.color, network.network.color_index);
        if (solid.item_id != "AT-001" || !std::holds_alternative<geometry::LoftedSolid>(solid.definition))
            continue;
        const auto &body = std::get<geometry::LoftedSolid>(solid.definition);
        if (std::abs((body.outlet[1] - body.outlet[0]).length() - 600) > 1e-6)
            continue;
        geometry::Point3D center{};
        for (auto p : body.inlet)
            center = center + p;
        center = center * .25;
        EXPECT_NEAR(center.x, 8000, 1e-7);
        EXPECT_NEAR(center.z, 1000, 1e-7);
        terminal = true;
    }
    EXPECT_TRUE(terminal);
}

TEST(SectionGeneration, SkipsNetworksWhichDoNotParticipateInTheSelectedFloor) {
    auto network = record();
    auto unrelated = boundary("LVL-99", 9000);
    const auto plan = plan_section({{0, 0, 0}, {4000, 0, 0}, 2000}, {unrelated}, {unrelated.level});
    EXPECT_TRUE(prepare_section_solids(network, plan).empty());
}

TEST(SectionGeneration, AppliesSingleLevelAndLegacyFloorOffsetsExactlyOnceWithoutMutatingModels) {
    const auto floor = boundary("LVL-1", 4000);
    const auto plan = plan_section({{0, 0, 0}, {4000, 0, 0}, 2000}, {floor}, {floor.level});
    for (bool assigned : {false, true}) {
        auto input = draft({path("A", {{0, 0}, {4000, 0}})});
        input.name = L"Single level";
        input.flow_source = NetworkFlowSource::ManualDuctFlows;
        DsdApplication app;
        auto network = app.prepare_network(input, {});
        for (auto &segment : network.segmented_lines_infos)
            segment.metadata = {{"flow", "500"},
                                {"width", "400"},
                                {"height", "200"},
                                {"elevation", "3000"},
                                {"elevation_reference", "COD"}};
        if (assigned)
            network.single_level = floor.level;
        app.register_network(network);
        const auto &registered = app.registered_network_record(network.id);
        const double before = registered.model->placements.at(0).origin.z;
        const auto solids = prepare_section_solids(registered, plan);
        ASSERT_FALSE(solids.empty());
        const auto &duct = std::get<geometry::ExtrudedSolid>(solids.front().definition);
        EXPECT_NEAR(duct.profile.front().z, 6900, 1e-7);
        EXPECT_DOUBLE_EQ(registered.model->placements.at(0).origin.z, before);
        EXPECT_EQ(registered.network.segmented_lines_infos.front().metadata.at("elevation"), "3000");
    }
}
} // namespace
} // namespace dsd::application::test
