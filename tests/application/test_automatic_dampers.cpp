#include "application/automatic_damper_assigner.hpp"
#include "application/network_model_builder.hpp"
#include "application/network_persistence.hpp"
#include "application/reports/report_data.hpp"
#include "ductsystem/models/rectangular/rectangular_damper.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/visitors/geometry_3d_constructor.hpp"
#include "multi_level_test_helpers.hpp"
#include "network_test_helpers.hpp"
#include <filesystem>
#include <set>

namespace dsd::application::test {
namespace {
using namespace ductsystem;
const FittingSizingConfig fittings{150, 300, 1};

DuctNetwork damper_network(std::vector<SourcePath> paths) {
    auto n = draft(std::move(paths));
    n.name = L"Damper network";
    for (const auto &source : n.lines) {
        const auto id = network_item_id("DUCT", n.segmented_lines_infos.size() + 1);
        n.segmented_lines_infos.push_back({id,
                                           {source.vertices.front(), source.vertices.back()},
                                           {{"flow", "500"},
                                            {"width", "400"},
                                            {"height", "200"},
                                            {"elevation", "3000"},
                                            {"elevation_reference", "COD"}},
                                           {{source.source_id, 0}}});
    }
    n.segmented_lines_infos.front().metadata["flow"] = "1000";
    n.network_ids_tree.root_id = "DUCT-001";
    n.damper_configuration = NetworkDamperConfiguration{};
    return n;
}

void terminal(DuctNetwork &n, geometry::Point p) {
    const auto index = n.air_terminal_blocks_infos.size() + 1;
    const auto id = network_item_id("AT", index);
    n.air_terminal_blocks_infos.push_back(
        {id,
         block("terminal-" + id, L"Terminal", p),
         {{"flow", "500"}, {"width", "200"}, {"height", "200"}, {"elevation", "1000"}}});
}

DuctNetwork two_branches() {
    auto n = damper_network({path("root", {{0, 0}, {6000, 0}}), path("straight", {{6000, 0}, {12000, 0}}),
                             path("side", {{6000, 0}, {6000, 14000}})});
    terminal(n, {12000, 0});
    terminal(n, {6000, 14000});
    return n;
}

std::vector<const RectangularDamper *> dampers(const NetworkModel &m) {
    std::vector<const RectangularDamper *> result;
    for (const auto *node : m.system->preorder_traversal())
        if (const auto *c = dynamic_cast<const RectangularDamper *>(&node->component()))
            result.push_back(c);
    return result;
}

const SheetMetalNode *node_for(const NetworkModel &m, int id) {
    for (const auto *node : m.system->preorder_traversal())
        if (node->component().id == id)
            return node;
    return nullptr;
}

pressureloss::PressureLossTablesManager tables() {
    return pressureloss::PressureLossTablesManager{std::filesystem::path(DSD_PRESSURE_LOSS_DATA_DIR) / "config.yaml"};
}

TEST(AutomaticDampers, PlacesOnBothSplitOutletsAndNeverOnSingleLevelRoot) {
    const auto n = two_branches();
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    ASSERT_EQ(dampers(m).size(), 2);
    EXPECT_EQ(m.system->dftree().root().component().id, m.topology.ducts.front().component_id);
    for (const auto *d : dampers(m)) {
        EXPECT_EQ(d->type, DamperType::Manual);
        EXPECT_DOUBLE_EQ(d->length, 150);
        const auto *node = node_for(m, d->id);
        ASSERT_EQ(node->children().size(), 1);
        const auto &downstream = dynamic_cast<const RectangularDuct &>(node->children().front()->component());
        EXPECT_EQ(d->width, downstream.width);
        EXPECT_EQ(d->height, downstream.height);
        const auto &frame = m.placements.at(d->id);
        const auto &next = m.placements.at(downstream.id);
        EXPECT_NEAR((frame.at(d->length) - next.origin).length(), 0, 1e-7);
        EXPECT_NEAR((frame.longitudinal_axis - next.longitudinal_axis).length(), 0, 1e-7);
    }
}

TEST(AutomaticDampers, UsesMotorizedTypeAndConfigurableBodyLength) {
    auto n = two_branches();
    n.damper_configuration = {DamperType::Motorized, false, 225};
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    ASSERT_EQ(dampers(m).size(), 2);
    for (const auto *d : dampers(m)) {
        EXPECT_EQ(d->type, DamperType::Motorized);
        EXPECT_DOUBLE_EQ(d->length, 225);
    }
}

TEST(AutomaticDampers, StraightContinuationDamperFollowsReducer) {
    auto n = two_branches();
    n.segmented_lines_infos[1].metadata["width"] = "300";
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    const auto *downstream = node_for(m, m.topology.ducts[1].component_id);
    const auto damper = downstream->parent().lock();
    ASSERT_NE(dynamic_cast<const RectangularDamper *>(&damper->component()), nullptr);
    const auto reducer = damper->parent().lock();
    ASSERT_TRUE(reducer);
    ASSERT_NE(dynamic_cast<const RectangularReducer *>(&reducer->component()), nullptr);
}

TEST(AutomaticDampers, NMinusOneUsesExistingCriticalTerminalRoute) {
    auto n = two_branches();
    n.damper_configuration->n_minus_one = true;
    const auto t = tables();
    const auto m = NetworkModelBuilder{}.build(n, fittings, &t);
    ASSERT_EQ(dampers(m).size(), 1);
    ASSERT_TRUE(m.damper_reference_terminal);
    EXPECT_EQ(*m.damper_reference_terminal, "AT-002");
    const auto *side = node_for(m, m.topology.ducts[2].component_id);
    EXPECT_EQ(dynamic_cast<const RectangularDamper *>(&side->parent().lock()->component()), nullptr);
}

TEST(AutomaticDampers, NMinusOneWithoutPressureTablesReportsMissingDecisionData) {
    auto n = two_branches();
    n.damper_configuration->n_minus_one = true;
    EXPECT_THROW((void)NetworkModelBuilder{}.build(n, fittings), std::invalid_argument);
}

TEST(AutomaticDampers, NMinusOneDoesNotInventReferenceForUnsupportedSystem) {
    auto n = two_branches();
    n.system_type = NetworkSystemType::Return;
    n.damper_configuration->n_minus_one = true;
    const auto t = tables();
    try {
        (void)NetworkModelBuilder{}.build(n, fittings, &t);
        FAIL();
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("Supply"), std::string::npos);
    }
}

TEST(AutomaticDampers, NestedSplitGetsDampersOnEveryOutlet) {
    auto n = damper_network({path("root", {{0, 0}, {6000, 0}}), path("main", {{6000, 0}, {12000, 0}}),
                             path("side", {{6000, 0}, {6000, 6000}}), path("end", {{12000, 0}, {24000, 0}}),
                             path("nested", {{12000, 0}, {12000, 6000}})});
    n.segmented_lines_infos[1].metadata["flow"] = "750";
    n.segmented_lines_infos[2].metadata["flow"] = "250";
    n.segmented_lines_infos[3].metadata["flow"] = "500";
    n.segmented_lines_infos[4].metadata["flow"] = "250";
    terminal(n, {6000, 6000});
    terminal(n, {24000, 0});
    terminal(n, {12000, 6000});
    auto m = NetworkModelBuilder{}.build(n, fittings);
    ASSERT_EQ(dampers(m).size(), 4);
    n.damper_configuration->n_minus_one = true;
    const auto t = tables();
    m = NetworkModelBuilder{}.build(n, fittings, &t);
    EXPECT_EQ(dampers(m).size(), 3);
    ASSERT_TRUE(m.damper_reference_terminal);
    const auto *shared = node_for(m, m.topology.ducts[1].component_id);
    EXPECT_NE(dynamic_cast<const RectangularDamper *>(&shared->parent().lock()->component()), nullptr);
}

TEST(AutomaticDampers, ZeroEligibleBranchesIsSafeWithNMinusOne) {
    auto n = damper_network({path("root", {{0, 0}, {6000, 0}})});
    n.damper_configuration->n_minus_one = true;
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    EXPECT_TRUE(dampers(m).empty());
    EXPECT_FALSE(m.damper_reference_terminal);
}

TEST(AutomaticDampers, SingleEligibleTerminalReferenceDoesNotNeedPressureTables) {
    auto n = damper_network({path("root", {{0, 0}, {3000, 0}}), path("continuation", {{3000, 0}, {6000, 0}})});
    terminal(n, {3000, 0});
    n.damper_configuration->n_minus_one = true;
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    EXPECT_EQ(dampers(m).size(), 1);
    EXPECT_EQ(m.damper_reference_terminal, "AT-001");
}

TEST(AutomaticDampers, InlineTerminalDropGetsItsOwnSizedDamper) {
    auto n = damper_network({path("root", {{0, 0}, {3000, 0}}), path("continuation", {{3000, 0}, {6000, 0}})});
    terminal(n, {3000, 0});
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    ASSERT_EQ(dampers(m).size(), 2);
    const auto all = dampers(m);
    const auto found = std::find_if(all.begin(), all.end(), [&](const auto *value) {
        return m.placements.at(value->id).longitudinal_axis.z < -0.99;
    });
    ASSERT_NE(found, all.end());
    const auto *d = *found;
    const auto *node = node_for(m, d->id);
    EXPECT_NEAR(m.placements.at(d->id).longitudinal_axis.z, -1, 1e-9);
    const auto &target = dynamic_cast<const RectangularDuct &>(node->children().front()->component());
    EXPECT_EQ(d->width, target.width);
    EXPECT_EQ(d->height, target.height);
    EXPECT_GE(*target.length, 400);
}

TEST(AutomaticDampers, ReprocessingDoesNotDuplicateComponentsOrTrimAgain) {
    const auto n = two_branches();
    auto m = NetworkModelBuilder{}.build(n, fittings);
    auto system = std::const_pointer_cast<DuctSystem>(m.system);
    const auto first = dampers(m);
    const auto count = m.system->preorder_traversal().size();
    AutomaticDamperAssigner{}.assign(*system, m, n);
    EXPECT_EQ(dampers(m), first);
    EXPECT_EQ(m.system->preorder_traversal().size(), count);
    const auto rebuilt = NetworkModelBuilder{}.build(n, fittings);
    ASSERT_EQ(dampers(rebuilt).size(), first.size());
    for (std::size_t i = 0; i < first.size(); ++i)
        EXPECT_EQ(dampers(rebuilt)[i]->id, first[i]->id);
}

TEST(AutomaticDampers, MultiLevelFloorEntrancesAreDampedButRiserSpansAreNot) {
    auto n = three_level_network();
    n.damper_configuration = NetworkDamperConfiguration{};
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    ASSERT_EQ(dampers(m).size(), 3);
    for (const auto &info : m.topology.ducts) {
        const auto *node = node_for(m, info.component_id);
        if (std::holds_alternative<VerticalDuctAxis>(info.axis)) {
            const auto parent = node->parent().lock();
            if (parent)
                EXPECT_EQ(dynamic_cast<const RectangularDamper *>(&parent->component()), nullptr);
        } else if (!info.parent || std::holds_alternative<VerticalDuctAxis>(m.topology.ducts[*info.parent].axis)) {
            const auto parent = node->parent().lock();
            ASSERT_TRUE(parent);
            EXPECT_NE(dynamic_cast<const RectangularDamper *>(&parent->component()), nullptr);
        }
    }
    for (const auto *d : dampers(m))
        EXPECT_NEAR(m.placements.at(d->id).longitudinal_axis.z, 0, 1e-9);
}

TEST(AutomaticDamperPlanOutput, IncludesHousingAndKeepsDownstreamConnectionContinuous) {
    const auto m = NetworkModelBuilder{}.build(two_branches(), fittings);
    for (const auto *d : dampers(m)) {
        ASSERT_TRUE(m.plan_geometry.contains(d->id));
        const auto &plan = m.plan_geometry.at(d->id);
        ASSERT_FALSE(plan.primitives.empty());
        ASSERT_EQ(plan.layout_skeleton.size(), 1);
        const auto *node = node_for(m, d->id);
        const auto child = node->children().front()->component().id;
        const auto &downstream = m.plan_geometry.at(child).layout_skeleton.front();
        EXPECT_NEAR(plan.layout_skeleton.back().end.x, downstream.start.x, 1e-7);
        EXPECT_NEAR(plan.layout_skeleton.back().end.y, downstream.start.y, 1e-7);
    }
}

TEST(AutomaticDamperSolidOutput, ExportsHousingShaftAndAccessoryForEveryAssignedDamper) {
    for (const auto type : {DamperType::Manual, DamperType::Motorized}) {
        auto n = two_branches();
        n.damper_configuration->type = type;
        auto model = NetworkModelBuilder{}.build(n, fittings);
        RegisteredNetwork record{n, std::nullopt};
        record.model = std::make_shared<const NetworkModel>(std::move(model));
        const auto solids = Network3DGenerator{}.generate(record, {});
        for (const auto *d : dampers(*record.model)) {
            EXPECT_EQ(
                std::count_if(solids.begin(), solids.end(), [&](const auto &s) { return s.component_id == d->id; }), 3);
        }
    }
}
TEST(AutomaticDampers, DisabledConfigurationLeavesLegacyModelUnchanged) {
    auto n = two_branches();
    n.damper_configuration.reset();
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    EXPECT_TRUE(dampers(m).empty());
    EXPECT_FALSE(m.damper_configuration);
}

TEST(AutomaticDampers, SourceGeometryAndMetadataRemainUnchanged) {
    const auto n = two_branches();
    const auto m = NetworkModelBuilder{}.build(n, fittings);
    EXPECT_EQ(n.lines[1].vertices.front().x, 6000);
    EXPECT_EQ(n.lines[1].vertices.back().x, 12000);
    EXPECT_EQ(n.segmented_lines_infos[1].raw_line.length(), 6000);
    EXPECT_EQ(n.segmented_lines_infos[1].metadata.at("flow"), "500");
    EXPECT_EQ(n.air_terminal_blocks_infos.size(), 2);
    EXPECT_EQ(m.item_components.at("DMP-001").size(), 1);
    EXPECT_EQ(m.item_components.at("DMP-002").size(), 1);
}

TEST(AutomaticDampers, InsufficientSpaceReportsOwnerAndDoesNotPartiallyModifyModel) {
    auto n = two_branches();
    auto input = n;
    input.damper_configuration.reset();
    auto m = NetworkModelBuilder{}.build(input, fittings);
    auto system = std::const_pointer_cast<DuctSystem>(m.system);
    auto *target = const_cast<SheetMetalNode *>(node_for(m, m.topology.ducts[2].component_id));
    dynamic_cast<RectangularDuct &>(target->component()).length = 100;
    try {
        AutomaticDamperAssigner{}.assign(*system, m, n);
        FAIL();
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("DUCT-003"), std::string::npos);
        EXPECT_NE(std::string(e.what()).find("damper"), std::string::npos);
    }
    EXPECT_TRUE(dampers(m).empty());
    EXPECT_FALSE(m.damper_configuration);
}

TEST(AutomaticDamperPersistence, RestoresBothTypesIdentityDimensionsFramesAndConnections) {
    for (const auto type : {DamperType::Manual, DamperType::Motorized}) {
        auto n = two_branches();
        n.damper_configuration = NetworkDamperConfiguration{type, false, 225};
        persistence::NetworkRecord record;
        record.registered.network = n;
        record.registered.model = std::make_shared<const NetworkModel>(NetworkModelBuilder{}.build(n, fittings));
        const auto encoded = persistence::NetworkRecordCodec::encode_network(record);
        const auto restored = persistence::NetworkRecordCodec::decode_network(encoded);
        EXPECT_EQ(persistence::NetworkRecordCodec::encode_network(restored), encoded);
        ASSERT_TRUE(restored.registered.network.damper_configuration);
        EXPECT_EQ(*restored.registered.network.damper_configuration, *n.damper_configuration);
        const auto &m = *restored.registered.model;
        ASSERT_EQ(dampers(m).size(), 2);
        const auto originals = dampers(*record.registered.model);
        const auto reloaded = dampers(m);
        for (std::size_t i = 0; i < reloaded.size(); ++i) {
            const auto *d = reloaded[i];
            EXPECT_EQ(d->type, type);
            EXPECT_DOUBLE_EQ(d->length, 225);
            EXPECT_EQ(d->id, originals[i]->id);
            EXPECT_EQ(d->width, originals[i]->width);
            EXPECT_EQ(d->height, originals[i]->height);
            EXPECT_EQ(m.placements.at(d->id).origin, record.registered.model->placements.at(d->id).origin);
            EXPECT_EQ(m.placements.at(d->id).longitudinal_axis,
                      record.registered.model->placements.at(d->id).longitudinal_axis);
            const auto *node = node_for(m, d->id);
            ASSERT_EQ(node->children().size(), 1);
            EXPECT_EQ(node->children().front()->parent().lock().get(), node);
            EXPECT_TRUE(node->parent().lock());
            EXPECT_EQ(m.plan_geometry.at(d->id).primitives.size(), type == DamperType::Manual ? 6 : 9);
        }
    }
}

TEST(AutomaticDamperPersistence, NMinusOneReferenceSurvivesReloadAndRegenerationWithoutDuplicates) {
    auto n = two_branches();
    n.damper_configuration->n_minus_one = true;
    auto t = std::make_shared<const pressureloss::PressureLossTablesManager>(
        std::filesystem::path(DSD_PRESSURE_LOSS_DATA_DIR) / "config.yaml");
    persistence::NetworkRecord record;
    record.registered.network = n;
    record.registered.model = std::make_shared<const NetworkModel>(NetworkModelBuilder{}.build(n, fittings, t.get()));
    auto restored =
        persistence::NetworkRecordCodec::decode_network(persistence::NetworkRecordCodec::encode_network(record));
    EXPECT_EQ(restored.registered.model->damper_reference_terminal, "AT-002");
    // AutoCAD source rebinding supplies the original drawing paths on reload.
    restored.registered.network = n;
    DsdApplication app;
    app.set_damper_pressure_loss_tables(t);
    app.restore_networks({restored.registered});
    const auto cached = app.prepare_network_generation(n.id, fittings);
    EXPECT_EQ(dampers(*cached.model).size(), 1);
    const auto rebuilt = app.prepare_network_generation(n.id, {150, 300, 1.5});
    EXPECT_EQ(dampers(*rebuilt.model).size(), 1);
    EXPECT_EQ(rebuilt.model->damper_reference_terminal, "AT-002");
    EXPECT_EQ(dampers(*cached.model).front()->id, dampers(*rebuilt.model).front()->id);
}

TEST(AutomaticDamperAnalysis, ReportsSpaceFailureBeforeRegistrationAndShowsPlacementCheck) {
    auto n = two_branches();
    n.damper_configuration->body_length_mm = 100000;
    DsdApplication app;
    std::optional<NetworkAnalysisCheckState> state;
    const auto result = app.analyze_network(n, [&](auto check, auto value) {
        if (check == NetworkAnalysisCheck::DamperPlacement)
            state = value;
    });
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(state, NetworkAnalysisCheckState::Failed);
    EXPECT_EQ(result.issues.front().item_id, "DUCT-002");
    EXPECT_NE(result.issues.front().message.find("damper"), std::string::npos);
    EXPECT_THROW(app.register_network(n), std::invalid_argument);
    EXPECT_TRUE(app.registered_networks().empty());
}

TEST(AutomaticDamperAnalysis, AcceptsAvailableSpaceAndPreservesOwnIdentityInSolidOutput) {
    const auto n = two_branches();
    DsdApplication app;
    ASSERT_TRUE(app.analyze_network(n).ok());
    ASSERT_NO_THROW(app.register_network(n));
    const auto output = app.prepare_3d_export({n.id});
    const auto &model = *app.registered_network_record(n.id).model;
    for (const auto *d : dampers(model)) {
        for (const auto &solid : output.solids)
            if (solid.component_id == d->id)
                EXPECT_TRUE(solid.item_id.starts_with("DMP-"));
    }
}

TEST(AutomaticDamperIntegration, ReportsRemainUsableWithoutAddingDamperResistanceOrBOQItems) {
    const auto n = two_branches();
    DsdApplication app;
    app.register_network(n);
    const auto &model = *app.registered_network_record(n.id).model;
    const auto t = tables();
    const auto calculation = app.calculate_network_pressure_loss(n.id, t);
    const auto duct_report = reports::DuctWeightReportGenerator{}.generate(model, {});
    const auto fitting_report = reports::DuctFittingWeightReportGenerator{}.generate(model, {});
    const auto pressure1 = reports::PressureLossReport1Generator{}.generate(model, {});
    const auto pressure2 = reports::PressureLossReport2Generator{}.generate(model, calculation, {});
    EXPECT_FALSE(duct_report.rows.empty());
    EXPECT_FALSE(fitting_report.rows.empty());
    EXPECT_FALSE(pressure1.sections.empty());
    EXPECT_FALSE(pressure2.routes.empty());
    for (const auto *d : dampers(model)) {
        for (const auto &row : fitting_report.rows)
            EXPECT_NE(row.component_id, d->id);
        for (const auto &node : calculation.tree.nodes())
            if (node.loss.component_id == d->id)
                EXPECT_DOUBLE_EQ(node.loss.pressure_loss_pa, 0);
    }
}

TEST(AutomaticDamperRegression, PreservesAutomaticSizingFlowsAndTerminalSideOutlets) {
    auto n = two_branches();
    n.flow_source = NetworkFlowSource::AirTerminals;
    for (auto &segment : n.segmented_lines_infos) {
        segment.metadata["width"] = "AC";
        segment.metadata["height"] = "AC";
        segment.metadata["flow"] = "0";
    }
    auto original = n;
    original.damper_configuration.reset();
    const auto before = NetworkModelBuilder{}.build(original, fittings);
    const auto after = NetworkModelBuilder{}.build(n, fittings);
    ASSERT_EQ(before.topology.ducts.size(), after.topology.ducts.size());
    for (std::size_t i = 0; i < before.topology.ducts.size(); ++i) {
        const auto &a = before.topology.ducts[i];
        const auto &b = after.topology.ducts[i];
        EXPECT_EQ(a.flow, b.flow);
        EXPECT_EQ(a.width, b.width);
        EXPECT_EQ(a.height, b.height);
        EXPECT_EQ(a.parent, b.parent);
        EXPECT_EQ(a.children, b.children);
        const auto &da = dynamic_cast<const RectangularDuct &>(node_for(before, a.component_id)->component());
        const auto &db = dynamic_cast<const RectangularDuct &>(node_for(after, b.component_id)->component());
        EXPECT_NEAR(
            (before.placements.at(a.component_id).at(*da.length) - after.placements.at(b.component_id).at(*db.length))
                .length(),
            0, 1e-7);
    }
    EXPECT_EQ(n.segmented_lines_infos.front().metadata.at("width"), "AC");
    EXPECT_EQ(n.air_terminal_blocks_infos.front().metadata, original.air_terminal_blocks_infos.front().metadata);
}

TEST(AutomaticDamperRegression, NormalArrangementSupportsReturnAndExhaust) {
    for (const auto type : {NetworkSystemType::Return, NetworkSystemType::Exhaust}) {
        auto n = two_branches();
        n.system_type = type;
        const auto model = NetworkModelBuilder{}.build(n, fittings);
        EXPECT_EQ(dampers(model).size(), 2);
    }
}

TEST(AutomaticDamperRegression, ManualDuctEndpointsDoNotBecomeInventedTerminalReferences) {
    auto n = two_branches();
    n.air_terminal_blocks_infos.clear();
    n.damper_configuration->n_minus_one = true;
    const auto model = NetworkModelBuilder{}.build(n, fittings);
    EXPECT_EQ(dampers(model).size(), 2);
    EXPECT_FALSE(model.damper_reference_terminal);
}

TEST(AutomaticDamperRegression, RepeatedGenerationRetainsIdentityAndSourceInputs) {
    const auto n = two_branches();
    DsdApplication app;
    app.register_network(n);
    std::vector<int> ids;
    for (int cycle = 0; cycle < 3; ++cycle) {
        auto output = app.prepare_network_generation(n.id, fittings);
        std::vector<int> current;
        for (const auto *d : dampers(*output.model))
            current.push_back(d->id);
        if (cycle == 0)
            ids = current;
        else
            EXPECT_EQ(current, ids);
        EXPECT_EQ(current.size(), 2);
        app.commit_network_generation(std::move(output));
        EXPECT_EQ(app.registered_network(n.id).segmented_lines_infos.size(), 3);
        EXPECT_EQ(app.registered_network(n.id).lines[1].vertices.back().x, 12000);
    }
}

TEST(AutomaticDamperRegression, InlineDamperRetainsRequiredStraightTerminalDropLength) {
    auto n = damper_network({path("root", {{0, 0}, {3000, 0}}), path("continuation", {{3000, 0}, {6000, 0}})});
    terminal(n, {3000, 0});
    auto original = n;
    original.damper_configuration.reset();
    const auto base = NetworkModelBuilder{}.build(original, fittings);
    const RectangularDuct *drop = nullptr;
    for (const auto *node : base.system->preorder_traversal())
        if (const auto *c = dynamic_cast<const RectangularDuct *>(&node->component()); c && !c->plan_visible)
            drop = c;
    ASSERT_NE(drop, nullptr);
    n.air_terminal_blocks_infos.front().metadata["elevation"] = std::to_string(1000 + *drop->length - 450);
    DsdApplication app;
    const auto result = app.analyze_network(n);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.issues.front().item_id, "AT-001");
    EXPECT_NE(result.issues.front().message.find("damper"), std::string::npos);
}

TEST(AutomaticDamperRegression, ChangedConfigurationRequiresFreshModelInsteadOfDuplicateInsertion) {
    auto n = two_branches();
    auto model = NetworkModelBuilder{}.build(n, fittings);
    auto system = std::const_pointer_cast<DuctSystem>(model.system);
    n.damper_configuration->type = DamperType::Motorized;
    EXPECT_THROW(AutomaticDamperAssigner{}.assign(*system, model, n), std::invalid_argument);
    ASSERT_EQ(dampers(model).size(), 2);
    for (const auto *d : dampers(model))
        EXPECT_EQ(d->type, DamperType::Manual);
    const auto rebuilt = NetworkModelBuilder{}.build(n, fittings);
    for (const auto *d : dampers(rebuilt))
        EXPECT_EQ(d->type, DamperType::Motorized);
}
} // namespace
} // namespace dsd::application::test
