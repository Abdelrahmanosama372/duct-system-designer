#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "geometry/placement_context_manager.hpp"
#include "geometry/rectangular_geometry_builder.hpp"
#include "multi_level_assembly.hpp"
#include <numbers>
#include <set>

namespace dsd::application::detail {
namespace {
using namespace ductsystem;
using geometry::ComponentPlacement3D;

class RiserConnector {
    MultiLevelAssembly &a;
    geometry::RectangularGeometricRepresentationBuilder builder;
    std::set<std::size_t> changed;
    std::map<std::size_t, double> source_lengths;
    std::map<std::size_t, std::pair<double, double>> consumed_lengths;

    RectangularDuct &duct(std::size_t i) {
        return dynamic_cast<RectangularDuct &>(a.ducts[i]->component());
    }

    bool vertical(std::size_t i) const {
        return std::holds_alternative<VerticalDuctAxis>(a.inputs.topology.ducts[i].axis);
    }

    void trim(std::size_t i, double start, double end) {
        auto &c = duct(i);
        auto &frame = a.model.placements.at(c.id);
        const double original = source_lengths.try_emplace(i, *c.length).first->second;
        const auto consumed = consumed_lengths[i];
        if (*c.length - start - end <= geometry::PLACEMENT_EPS_MM)
            throw geometry::PlacementError(a.inputs.topology.ducts[i].id +
                                               ": riser fittings leave no usable duct length",
                                           "riser.straight_length.insufficient", a.inputs.topology.ducts[i].id,
                                           {{"source_length_mm", original},
                                            {"inlet_setback_mm", consumed.first + start},
                                            {"outlet_setback_mm", consumed.second + end},
                                            {"remaining_length_mm", *c.length - start - end}});
        consumed_lengths[i] = {consumed.first + start, consumed.second + end};
        c.length = *c.length - start - end;
        frame.origin = frame.at(start);
        c.elevation->inlet_cod_mm = frame.origin.z;
        c.elevation->outlet_cod_mm = frame.at(*c.length).z;
        changed.insert(i);
    }

    geometry::PlacementContext context(std::size_t horizontal, const ComponentPlacement3D &frame, double yaw) const {
        const auto &axis = std::get<HorizontalDuctAxis>(a.inputs.topology.ducts[horizontal].axis);
        const auto offset = a.inputs.levels.at(axis.level_id).translation;
        return {geometry::Transform2D{{frame.origin.x - offset.x, frame.origin.y - offset.y}, yaw},
                geometry::ViewType::Plan,
                frame.origin.z,
                {}};
    }

    std::shared_ptr<SheetMetalNode> own(std::unique_ptr<RectangularSheetMetalComponent> c,
                                        const ComponentPlacement3D &frame, std::size_t owner) {
        a.model.placements.emplace(c->id, frame);
        a.model.item_components[a.inputs.topology.ducts[owner].id].push_back(c->id);
        return std::make_shared<SheetMetalNode>(std::move(c));
    }

    void join(std::size_t parent, std::size_t child) {
        const bool pv = vertical(parent), cv = vertical(child);
        if (!pv && !cv)
            return; // Already connected by the floor builder.
        auto predecessor = a.ducts[parent];
        auto &up = duct(parent);
        auto &down = duct(child);
        const auto &fittings = a.config->fittings;
        const auto &parent_info = a.inputs.topology.ducts[parent];
        auto outlet_width = up.width, outlet_height = up.height;
        auto frame = a.model.placements.at(down.id);
        const double yaw = std::atan2(frame.longitudinal_axis.y, frame.longitudinal_axis.x);
        if (pv && cv) {
            // All spans of one rectangular shaft retain the same cross-section axes.
            frame = a.model.placements.at(up.id);
            frame.origin = frame.at(*up.length);
            a.model.placements.at(down.id) = frame;
        } else if (pv && parent_info.children.size() > 1) {
            // A continuing riser feeds the horizontal floor branch through a takeoff.
            auto shoe = std::make_unique<RectangularShoeTakeoff>(a.next_id++, down.flow, down.pressure_level,
                                                                 down.material, TakeoffSide::Left, down.width,
                                                                 down.height, down.id, fittings.takeoff_length);
            const auto shaft = a.model.placements.at(up.id);
            const double along_width = std::abs(frame.longitudinal_axis.x * shaft.width_axis.x +
                                                frame.longitudinal_axis.y * shaft.width_axis.y);
            const double reach = along_width > 0.707 ? *up.width / 2 : *up.height / 2;
            frame.origin = frame.at(reach);
            shoe->elevation = ElevationProfile{frame.origin.z, frame.origin.z};
            auto node = own(std::move(shoe), frame, child);
            auto &component = dynamic_cast<RectangularShoeTakeoff &>(node->component());
            a.model.plan_geometry.emplace(component.id,
                                          builder.build_shoetakeoff(component, context(child, frame, yaw)));
            predecessor->add_child(node);
            predecessor = node;
            trim(child, reach + fittings.takeoff_length, 0);
        } else if (pv != cv) {
            double twist = 0;
            if (pv) {
                const auto shaft = a.model.placements.at(up.id);
                const auto desired = ComponentPlacement3D::from_angles({}, yaw, -std::numbers::pi / 2);
                const auto dot = [](auto x, auto y) { return x.x * y.x + x.y * y.y + x.z * y.z; };
                const double cosine = dot(desired.width_axis, shaft.width_axis);
                if (std::abs(cosine) < 1e-8)
                    std::swap(outlet_width, outlet_height);
                else if (std::abs(cosine) < 1 - 1e-8)
                    twist = std::atan2(dot(desired.width_axis, shaft.height_axis), cosine);
            }
            const double radius = (fittings.elbow_inside_radius_ratio + 0.5) * *outlet_height;
            ComponentPlacement3D elbow_frame;
            double elbow_yaw;
            if (cv) {
                const auto supplying = a.model.placements.at(up.id);
                elbow_yaw = std::atan2(supplying.longitudinal_axis.y, supplying.longitudinal_axis.x);
                elbow_frame = supplying;
                elbow_frame.origin = supplying.at(*up.length - radius);
            } else {
                elbow_yaw = yaw;
                elbow_frame = ComponentPlacement3D::from_angles(frame.origin + geometry::Vector3D{0, 0, radius}, yaw,
                                                                -std::numbers::pi / 2);
            }
            const double twist_length = std::abs(twist) > 1e-8 ? fittings.reducer_length : 0;
            if (twist_length > 0) {
                const auto shaft = a.model.placements.at(up.id);
                auto start = shaft;
                start.origin = shaft.at(*up.length - radius - twist_length);
                auto transition = std::make_unique<RectangularReducer>(
                    a.next_id++, down.flow, up.pressure_level, up.material, up.width, up.height, up.width, up.height,
                    outlet_width, outlet_height, twist_length);
                transition->outlet_rotation = twist;
                transition->elevation = ElevationProfile{start.origin.z, start.at(twist_length).z,
                                                         -std::numbers::pi / 2, -std::numbers::pi / 2};
                auto node = own(std::move(transition), start, child);
                predecessor->add_child(node);
                predecessor = node;
            }
            auto elbow = std::make_unique<RectangularElbow>(a.next_id++, down.flow, up.pressure_level, up.material,
                                                            std::numbers::pi / 2, outlet_width, outlet_height,
                                                            cv ? ElbowOrientation::Downward : ElbowOrientation::Upward);
            elbow->elevation =
                ElevationProfile{elbow_frame.origin.z, cv ? elbow_frame.origin.z - radius : frame.origin.z,
                                 cv ? 0 : -std::numbers::pi / 2, cv ? -std::numbers::pi / 2 : 0};
            auto node = own(std::move(elbow), elbow_frame, child);
            auto &component = dynamic_cast<RectangularElbow &>(node->component());
            a.model.plan_geometry.emplace(
                component.id, builder.build_elbow(component, context(cv ? parent : child, elbow_frame, elbow_yaw)));
            predecessor->add_child(node);
            predecessor = node;
            trim(parent, 0, radius + twist_length);
            trim(child, radius, 0);
        }
        const bool takeoff = pv && !cv && parent_info.children.size() > 1;
        if (!takeoff && (outlet_width != down.width || outlet_height != down.height)) {
            auto start = a.model.placements.at(down.id);
            auto reducer = std::make_unique<RectangularReducer>(
                a.next_id++, down.flow, down.pressure_level, down.material, outlet_width, outlet_height, outlet_width,
                outlet_height, down.width, down.height, fittings.reducer_length);
            reducer->elevation = ElevationProfile{start.origin.z, start.at(fittings.reducer_length).z,
                                                  cv ? -std::numbers::pi / 2 : 0, cv ? -std::numbers::pi / 2 : 0};
            auto node = own(std::move(reducer), start, child);
            if (!cv) {
                auto &component = dynamic_cast<RectangularReducer &>(node->component());
                a.model.plan_geometry.emplace(component.id,
                                              builder.build_reducer(component, context(child, start, yaw)));
            }
            predecessor->add_child(node);
            predecessor = node;
            trim(child, fittings.reducer_length, 0);
        }
        predecessor->add_child(a.ducts[child]);
    }

public:
    explicit RiserConnector(MultiLevelAssembly &assembly)
        : a(assembly), builder(a.config->fittings, a.config->system_type) {
    }

    void connect() {
        for (std::size_t i = 0; i < a.inputs.topology.ducts.size(); ++i)
            for (auto child : a.inputs.topology.ducts[i].children)
                join(i, child);
        for (auto index : changed) {
            if (vertical(index))
                continue;
            const auto &c = duct(index);
            const auto &frame = a.model.placements.at(c.id);
            const double yaw = std::atan2(frame.longitudinal_axis.y, frame.longitudinal_axis.x);
            auto placement = context(index, frame, yaw);
            placement.length = c.length;
            a.model.plan_geometry.insert_or_assign(c.id, builder.build_duct(c, placement));
        }
    }
};
} // namespace

void connect_multi_level_risers(MultiLevelAssembly &assembly) {
    RiserConnector{assembly}.connect();
}
} // namespace dsd::application::detail
