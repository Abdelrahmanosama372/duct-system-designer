#include "application/network_persistence.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "network_test_helpers.hpp"
#include <numbers>

namespace dsd::application::test {
namespace {
using namespace geometry;
using namespace ductsystem;
DuctNetwork network3d(double rise = 0) {
    auto n =
        draft({path("A", {{0, 0, 9999}, {4000, 0, -9999}}), path("B", {{4000, 0}, {8000, 0}})});
    n.name = L"3D network";
    n.color_index = 121;
    Metadata data{{"width", "400"},
                  {"height", "200"},
                  {"flow", "0"},
                  {"elevation", "5000"},
                  {"elevation_reference", "COD"}};
    n.segmented_lines_infos = {{"DUCT-001", {{0, 0}, {4000, 0}}, data, {{"A", 0}}},
                               {"DUCT-002", {{4000, 0}, {8000, 0}}, data, {{"B", 0}}}};
    n.segmented_lines_infos[1].metadata["elevation"] = std::to_string(5000 + rise);
    n.network_ids_tree.root_id = "DUCT-001";
    n.network_ids_tree.parents = {
        {"DUCT-001", {}}, {"DUCT-002", "DUCT-001"}, {"AT-001", "DUCT-002"}};
    n.air_terminal_blocks_infos = {{"AT-001",
                                    block("T", L"Terminal", {8000, 0}),
                                    {{"flow", "0"},
                                     {"width", "200"},
                                     {"height", "150"},
                                     {"face_size", "600x500"},
                                     {"elevation", "1000"}}}};
    return n;
}
Point3D center(const Rectangle3D &points) {
    Point3D value;
    for (auto p : points)
        value = value + p;
    return value * 0.25;
}
void near(Point3D actual, Point3D expected) {
    EXPECT_NEAR(actual.x, expected.x, 1e-7);
    EXPECT_NEAR(actual.y, expected.y, 1e-7);
    EXPECT_NEAR(actual.z, expected.z, 1e-7);
}
Vector3D cross(Vector3D a, Vector3D b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Point3D rotated(Point3D p, Point3D origin, Vector3D axis, double angle) {
    const auto v = p - origin;
    const double dot = v.x * axis.x + v.y * axis.y + v.z * axis.z;
    return origin + v * std::cos(angle) + cross(axis, v) * std::sin(angle) +
           axis * (dot * (1 - std::cos(angle)));
}
TEST(Network3D, RegistrationBuildsSharedModelWithoutMarking2DAsGenerated) {
    DsdApplication app;
    app.register_network(network3d());
    const auto &record = app.registered_network_record("NET-001");
    ASSERT_TRUE(record.model);
    ASSERT_FALSE(record.generation);
    EXPECT_EQ(record.model->placements.size(), record.model->system->preorder_traversal().size());
    const auto projection = app.prepare_network_generation("NET-001", {150, 300, 1.5});
    EXPECT_EQ(projection.system, record.model->system);
    EXPECT_EQ(projection.model, record.model);
    EXPECT_THROW((void)app.prepare_network_annotations("NET-001", {}), std::invalid_argument);
    const auto output = app.prepare_3d_export({"NET-001"});
    ASSERT_FALSE(output.solids.empty());
    EXPECT_FALSE(record.generation);
    EXPECT_DOUBLE_EQ(record.model->placements.at(0).origin.z, 5000);
}
TEST(Network3D, FloorOffsetMovesDuctsFittingsAndTerminalBodiesWithoutChangingInputs) {
    for (const auto reference : {"COD", "BOD"}) {
        auto n = network3d(800);
        for (auto& segment : n.segmented_lines_infos)
            segment.metadata["elevation_reference"] = reference;
        DsdApplication baseline;
        baseline.register_network(n);
        n.single_level = BuildingLevel{"LVL-002", L"First floor", 4000, "F1"};
        DsdApplication app;
        app.register_network(n);
        const auto& model = *app.registered_network_record(n.id).model;
        const auto& original = *baseline.registered_network_record(n.id).model;
        ASSERT_EQ(model.placements.size(), original.placements.size());
        for (const auto& [id, frame] : original.placements)
            near(model.placements.at(id).origin, frame.origin + Vector3D{0, 0, 4000});
        EXPECT_EQ(app.registered_network(n.id).segmented_lines_infos[0].metadata,
                  n.segmented_lines_infos[0].metadata);
        const auto output = app.prepare_3d_export({n.id});
        for (const auto& solid : output.solids)
            if (solid.white)
                near(center(std::get<LoftedSolid>(solid.definition).inlet), {8000, 0, 5000});
        persistence::NetworkRecord record;
        record.registered = app.registered_network_record(n.id);
        const persistence::NetworkRecoveryService recovery;
        EXPECT_TRUE(recovery.plan(record, [](const auto&, bool) { return true; },
                                  [](const auto&) { return true; }, {*n.single_level}).consistent());
        EXPECT_FALSE(recovery.plan(record, [](const auto& handle, bool) { return handle != "F1"; },
                                   [](const auto&) { return true; }, {*n.single_level}).consistent());
        auto decoded = persistence::NetworkRecordCodec::decode_network(
            persistence::NetworkRecordCodec::encode_network(record));
        EXPECT_EQ(decoded.registered.network.single_level, n.single_level);
        for (const auto& [id, frame] : model.placements)
            near(decoded.registered.model->placements.at(id).origin, frame.origin);
        // Rebuilding with new fitting settings must apply the floor offset once.
        const auto rebuilt = app.prepare_network_generation(n.id, {160, 320, 1.5});
        EXPECT_DOUBLE_EQ(rebuilt.model->placements.at(0).origin.z,
                         original.placements.at(0).origin.z + 4000);
    }
}
TEST(Network3D, EndElbowOutletAndVerticalDropConnectAtTerminalInsertionAndNeck) {
    DsdApplication app;
    app.register_network(network3d());
    const auto &model = *app.registered_network_record("NET-001").model;
    const auto output = app.prepare_3d_export({"NET-001"});
    for (const auto *node : model.system->preorder_traversal()) {
        const auto *elbow = dynamic_cast<const RectangularElbow *>(&node->component());
        if (!elbow || elbow->purpose != ElbowPurpose::Terminal)
            continue;
        const auto it =
            std::find_if(output.solids.begin(), output.solids.end(),
                         [&](const auto &solid) { return solid.component_id == elbow->id; });
        ASSERT_NE(it, output.solids.end());
        const auto &shape = std::get<RevolvedSolid>(it->definition);
        const auto outlet =
            rotated(center(shape.profile), shape.axis_origin, shape.axis_direction, shape.angle);
        near(outlet, {8000, 0, 4600});
        const auto &duct = model.placements.at(1);
        const auto *source =
            dynamic_cast<const RectangularDuct *>(&node->parent().lock()->component());
        ASSERT_NE(source, nullptr);
        near(duct.at(*source->length), center(shape.profile));
        const auto &vertical = *node->children().front();
        near(model.placements.at(vertical.component().id).origin, outlet);
        const auto &reducer = *vertical.children().front();
        const auto &last = dynamic_cast<const RectangularReducer &>(reducer.component());
        near(model.placements.at(last.id).at(*last.length), {8000, 0, 1000});
    }
}
TEST(Network3D, TerminalBodyIsWhiteRotatedAndFiftyMillimetersDeepWhileDuctColorsRemainPerNetwork) {
    auto n = network3d();
    n.air_terminal_blocks_infos[0].raw_block.rotation = 0.37;
    DsdApplication app;
    app.register_network(n);
    app.set_geometry_output_settings(n.id, {false, L"Shared duct layer", L"", 150, 300, 1.5});
    const auto output = app.prepare_3d_export({n.id});
    std::size_t bodies = 0;
    for (const auto &solid : output.solids) {
        EXPECT_EQ(solid.layer, L"Shared duct layer");
        EXPECT_EQ(solid.network_id, n.id);
        EXPECT_EQ(solid.color, n.color_index);
        if (!solid.white)
            continue;
        ++bodies;
        EXPECT_EQ(solid.item_id, "AT-001");
        const auto &body = std::get<LoftedSolid>(solid.definition);
        near(center(body.inlet), {8000, 0, 1000});
        near(center(body.outlet), {8000, 0, 950});
        near(body.inlet[1] - body.inlet[0], {200 * std::cos(0.37), 200 * std::sin(0.37), 0});
        EXPECT_NEAR((body.outlet[1] - body.outlet[0]).length(), 600, 1e-7);
        EXPECT_NEAR((body.outlet[2] - body.outlet[1]).length(), 500, 1e-7);
        const auto &model = *app.registered_network_record(n.id).model;
        for (const auto *node : model.system->preorder_traversal()) {
            if (const auto *reducer = dynamic_cast<const RectangularReducer *>(&node->component());
                reducer && !reducer->plan_visible) {
                const auto it = std::find_if(
                    output.solids.begin(), output.solids.end(),
                    [&](const auto &value) { return value.component_id == reducer->id; });
                ASSERT_NE(it, output.solids.end());
                const auto &connection = std::get<LoftedSolid>(it->definition);
                for (std::size_t i = 0; i < 4; ++i)
                    near(connection.outlet[i], body.inlet[i]);
            }
        }
    }
    EXPECT_EQ(bodies, 1);
}
TEST(Network3D, MissingOrMalformedFaceSizeOmitsOnlyTheTerminalBody) {
    for (const auto *value : {"none", "", "0x500", "600xnan", "600x500mm", "600x500x400"}) {
        SCOPED_TRACE(value);
        auto n = network3d();
        n.air_terminal_blocks_infos[0].metadata["face_size"] = value;
        DsdApplication app;
        app.register_network(n);
        const auto output = app.prepare_3d_export({n.id});
        EXPECT_TRUE(std::none_of(output.solids.begin(), output.solids.end(),
                                 [](const auto &s) { return s.white; }));
        EXPECT_GT(output.solids.size(), 2);
    }
    auto n = network3d();
    n.air_terminal_blocks_infos[0].metadata.erase("face_size");
    DsdApplication app;
    app.register_network(n);
    EXPECT_THROW((void)app.prepare_3d_export({n.id}, {false, false, true}), std::invalid_argument);
}
TEST(Network3D, ContentFiltersIncludeHiddenVerticalDuctsAndFittings) {
    DsdApplication app;
    app.register_network(network3d());
    const auto ducts = app.prepare_3d_export({"NET-001"}, {true, false, false});
    EXPECT_EQ(ducts.solids.size(), 3);
    EXPECT_TRUE(std::all_of(ducts.solids.begin(), ducts.solids.end(), [](const auto &s) {
        return std::holds_alternative<ExtrudedSolid>(s.definition);
    }));
    const auto fittings = app.prepare_3d_export({"NET-001"}, {false, true, false});
    EXPECT_EQ(fittings.solids.size(), 2);
    const auto terminals = app.prepare_3d_export({"NET-001"}, {false, false, true});
    ASSERT_EQ(terminals.solids.size(), 1);
    EXPECT_TRUE(terminals.solids[0].white);
    EXPECT_THROW((void)app.prepare_3d_export({"NET-001"}, {false, false, false}),
                 std::invalid_argument);
}
TEST(Network3D, OffsetElbowsConnectToInclinedDuctAtBothEnds) {
    for (const double rise : {800.0, -800.0, 2000.0}) {
        auto n = network3d(rise);
        DsdApplication app;
        app.register_network(n);
        const auto &model = *app.registered_network_record(n.id).model;
        const auto output = app.prepare_3d_export({n.id});
        for (const auto *node : model.system->preorder_traversal()) {
            const auto *elbow = dynamic_cast<const RectangularElbow *>(&node->component());
            if (!elbow || elbow->purpose == ElbowPurpose::Terminal)
                continue;
            const auto it =
                std::find_if(output.solids.begin(), output.solids.end(),
                             [&](const auto &s) { return s.component_id == elbow->id; });
            ASSERT_NE(it, output.solids.end());
            const auto &shape = std::get<RevolvedSolid>(it->definition);
            const auto outlet = rotated(center(shape.profile), shape.axis_origin,
                                        shape.axis_direction, shape.angle);
            ASSERT_EQ(node->children().size(), 1);
            near(outlet, model.placements.at(node->children()[0]->component().id).origin);
            const auto parent = node->parent().lock();
            const auto &duct = dynamic_cast<const RectangularDuct &>(parent->component());
            near(center(shape.profile), model.placements.at(duct.id).at(*duct.length));
        }
    }
}
TEST(Network3D, HorizontalElbowsConnectAtTheirTrueTangentPointsForEitherTurnDirection) {
    for (double side : {-1.0, 1.0}) {
        auto n = network3d();
        n.lines[1] = path("B", {{4000, 0}, {4000, side * 4000}});
        n.segmented_lines_infos[1].raw_line = {{4000, 0}, {4000, side * 4000}};
        n.air_terminal_blocks_infos[0].raw_block = block("T", L"Terminal", {4000, side * 4000});
        DsdApplication app;
        app.register_network(n);
        const auto &model = *app.registered_network_record(n.id).model;
        const auto result = app.prepare_3d_export({n.id});
        std::size_t checked = 0;
        for (const auto *node : model.system->preorder_traversal()) {
            const auto *elbow = dynamic_cast<const RectangularElbow *>(&node->component());
            if (!elbow || elbow->orientation != ElbowOrientation::Horizontal)
                continue;
            ++checked;
            const auto it =
                std::find_if(result.solids.begin(), result.solids.end(),
                             [&](const auto &s) { return s.component_id == elbow->id; });
            ASSERT_NE(it, result.solids.end());
            const auto &shape = std::get<RevolvedSolid>(it->definition);
            const auto outlet = rotated(center(shape.profile), shape.axis_origin,
                                        shape.axis_direction, shape.angle);
            const auto parent = node->parent().lock();
            const auto &duct = dynamic_cast<const RectangularDuct &>(parent->component());
            near(center(shape.profile), model.placements.at(duct.id).at(*duct.length));
            near(outlet, model.placements.at(node->children().front()->component().id).origin);
        }
        EXPECT_EQ(checked, 1);
    }
}
TEST(Network3D, FailedModelConstructionDuringRegistrationPreservesTheExistingSnapshot) {
    DsdApplication app;
    app.register_network(network3d());
    const auto previous = app.registered_network_record("NET-001").model;
    auto invalid = network3d(400);
    for (auto &segment : invalid.segmented_lines_infos)
        segment.metadata["height"] = "400";
    ASSERT_TRUE(app.analyze_network(invalid).ok());
    EXPECT_THROW(app.register_network(invalid), std::invalid_argument);
    EXPECT_EQ(app.registered_network_record("NET-001").model, previous);
    EXPECT_EQ(app.registered_network("NET-001").segmented_lines_infos[1].metadata.at("elevation"),
              "5000.000000");
}
TEST(Network3D, InlineTakeoffAndDropAreIncludedAndAssignedToTheirTerminal) {
    auto n = network3d();
    n.air_terminal_blocks_infos.push_back({"AT-002",
                                           block("INLINE", L"Different terminal", {4000, 0}),
                                           {{"flow", "0"},
                                            {"width", "250"},
                                            {"height", "100"},
                                            {"face_size", "500x500"},
                                            {"elevation", "1500"}}});
    DsdApplication app;
    app.register_network(n);
    const auto output = app.prepare_3d_export({n.id});
    const auto &model = *app.registered_network_record(n.id).model;
    for (const auto *node : model.system->preorder_traversal()) {
        const auto *shoe = dynamic_cast<const RectangularShoeTakeoff *>(&node->component());
        if (!shoe || shoe->orientation != TakeoffOrientation::Downward)
            continue;
        const auto it = std::find_if(output.solids.begin(), output.solids.end(),
                                     [&](const auto &s) { return s.component_id == shoe->id; });
        ASSERT_NE(it, output.solids.end());
        EXPECT_EQ(it->item_id, "AT-002");
        const auto &f = model.placements.at(shoe->id);
        near(f.origin, {4000, 0, 4900});
        near(f.at(*shoe->takeoff_length),
             model.placements.at(node->children().front()->component().id).origin);
    }
}
TEST(Network3D, BatchFailureReturnsNoPartialExportAndDoesNotModifyRegisteredModels) {
    DsdApplication app;
    app.register_network(network3d());
    auto second = network3d();
    second.id = "NET-002";
    second.name = L"Other network";
    second.color_index = 51;
    app.register_network(second);
    const auto original = app.registered_network_record("NET-001").model;
    app.update_source_consistency(second.id, {"missing"});
    EXPECT_THROW((void)app.prepare_3d_export({"NET-001", "NET-002"}), std::invalid_argument);
    EXPECT_EQ(app.registered_network_record("NET-001").model, original);
    EXPECT_FALSE(app.registered_network_record("NET-001").generation);
    app.update_source_consistency(second.id, {});
    const auto result = app.prepare_3d_export({"NET-001", "NET-002"});
    EXPECT_TRUE(std::any_of(result.solids.begin(), result.solids.end(), [](const auto &s) {
        return s.network_id == "NET-002" && s.color == 51;
    }));
    EXPECT_THROW((void)app.prepare_3d_export({"NET-001", "NET-001"}), std::invalid_argument);
    EXPECT_THROW((void)app.prepare_3d_export({}), std::invalid_argument);
}
TEST(Network3D, FittingSettingsRebuildAtomicallyAndRemoving2DLeavesTheModelAvailable) {
    DsdApplication app;
    app.register_network(network3d(450));
    const auto first = app.registered_network_record("NET-001").model;
    app.set_geometry_output_settings("NET-001", {false, L"M-HVAC-DUCT", L"", 150, 350, 1});
    const auto changed = app.registered_network_record("NET-001").model;
    EXPECT_NE(first, changed);
    EXPECT_DOUBLE_EQ(changed->system->config().fittings.reducer_length, 350);
    app.commit_network_generation(app.prepare_network_generation("NET-001", {150, 350, 1}));
    app.clear_network_generation("NET-001");
    EXPECT_EQ(app.registered_network_record("NET-001").model, changed);
    EXPECT_NO_THROW((void)app.prepare_3d_export({"NET-001"}));
    EXPECT_THROW(
        app.set_geometry_output_settings("NET-001", {false, L"M-HVAC-DUCT", L"", 150, 350, 20}),
        std::invalid_argument);
    EXPECT_EQ(app.registered_network_record("NET-001").model, changed);
}
TEST(Network3D, NewFittingSettingsRejectAnEarlierPrepared2DResult) {
    DsdApplication app;
    app.register_network(network3d());
    auto earlier = app.prepare_network_generation("NET-001", {150, 300, 1.5});
    app.set_geometry_output_settings("NET-001", {false, L"M-HVAC-DUCT", L"", 150, 350, 1.5});
    const auto current = app.registered_network_record("NET-001").model;
    EXPECT_THROW(app.commit_network_generation(std::move(earlier)), std::invalid_argument);
    EXPECT_EQ(app.registered_network_record("NET-001").model, current);
    EXPECT_FALSE(app.registered_network_record("NET-001").generation);
}
TEST(Network3D, RegistrationModelSurvivesPersistenceWithoutAny3DOutputRecords) {
    DsdApplication app;
    app.register_network(network3d(800));
    persistence::NetworkRecord record;
    record.registered = app.registered_network_record("NET-001");
    const auto data = persistence::NetworkRecordCodec::encode_network(record);
    auto decoded = persistence::NetworkRecordCodec::decode_network(data);
    ASSERT_TRUE(decoded.registered.model);
    EXPECT_FALSE(decoded.registered.generation);
    EXPECT_TRUE(decoded.entities.empty());
    EXPECT_EQ(decoded.registered.model->placements.size(),
              record.registered.model->placements.size());
    for (const auto &[id, placement] : record.registered.model->placements)
        EXPECT_EQ(decoded.registered.model->placements.at(id).origin, placement.origin);
    DsdApplication reopened;
    reopened.restore_networks({std::move(decoded.registered)});
    EXPECT_EQ(reopened.prepare_3d_export({"NET-001"}).solids.size(),
              app.prepare_3d_export({"NET-001"}).solids.size());
}
} // namespace
} // namespace dsd::application::test
