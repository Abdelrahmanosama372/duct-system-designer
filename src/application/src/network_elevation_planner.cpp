#include "application/network_elevation_planner.hpp"
#include "application/network_analysis_config.hpp"
#include "application/network_input_resolver.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "geometry/placement_context_manager.hpp"
#include "sizing/equal_friction.hpp"
#include "sizing/equal_velocity.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

namespace dsd::application {
namespace {
using namespace ductsystem;
using geometry::Point;
struct Extent {
    Point start;
    double dx, dy, source_length, low, high;
    Point at(double distance) const { return {start.x + dx * distance, start.y + dy * distance}; }
    double project(const Point &p) const { return (p.x - start.x) * dx + (p.y - start.y) * dy; }
    double angle() const { return std::atan2(dy, dx); }
};
class PlanBuilder {
    DuctSystem &system_;
    NetworkTopology &topology_;
    const DuctNetwork &network_;
    NetworkAnalysisConfig assumptions_;
    NetworkElevationPlan result_;
    std::map<int, SheetMetalNode *> nodes_;
    std::map<std::string, const Metadata *> metadata_;
    std::vector<Extent> extents_;
    std::int64_t next_id_ = 0;
    int id() {
        if (next_id_ > std::numeric_limits<int>::max())
            throw std::invalid_argument("Component ID limit exceeded");
        return static_cast<int>(next_id_++);
    }
    RectangularDuct &duct(std::size_t index) const {
        return dynamic_cast<RectangularDuct &>(
            nodes_.at(topology_.ducts[index].component_id)->component());
    }
    std::shared_ptr<SheetMetalNode> node(std::unique_ptr<RectangularSheetMetalComponent> component,
                                         const std::string &owner, bool visible = true) {
        component->plan_visible = visible;
        result_.owners[component->id] = owner;
        return std::make_shared<SheetMetalNode>(std::move(component));
    }
    void context(int component, Point origin, double angle, double elevation,
                 std::optional<double> length = {}) {
        result_.contexts.insert_or_assign(
            component, geometry::PlacementContext{geometry::Transform2D{origin, angle},
                                                  geometry::ViewType::Plan, elevation, length});
    }
    void resolve_elevations() {
        NetworkInputResolver resolver;
        for (std::size_t i = 0; i < topology_.ducts.size(); ++i) {
            auto &value = duct(i);
            const double cod =
                resolver.cod_elevation(*metadata_.at(topology_.ducts[i].id), *value.height);
            value.elevation = ElevationProfile{cod, cod};
            topology_.ducts[i].cod_elevation = cod;
            topology_.ducts[i].width = value.width;
            topology_.ducts[i].height = value.height;
        }
        // Existing horizontal fittings stay at their supplying duct's elevation.
        for (const auto &[component, entry] : nodes_) {
            (void)component;
            if (dynamic_cast<RectangularDuct *>(&entry->component()))
                continue;
            auto parent = entry->parent().lock();
            while (parent && !dynamic_cast<RectangularDuct *>(&parent->component()))
                parent = parent->parent().lock();
            if (parent) {
                const auto &supplying = dynamic_cast<const RectangularDuct &>(parent->component());
                dynamic_cast<RectangularSheetMetalComponent &>(entry->component()).elevation =
                    supplying.elevation;
            }
        }
    }
    void offsets() {
        const auto &fittings = system_.config().fittings;
        auto angles = assumptions_.offset_angles_degrees;
        std::sort(angles.begin(), angles.end(), std::greater<>{});
        for (std::size_t child = 0; child < topology_.ducts.size(); ++child) {
            const auto &info = topology_.ducts[child];
            if (!info.parent)
                continue;
            const auto parent = *info.parent;
            const auto &a = duct(parent);
            const auto &b = duct(child);
            const double from = a.elevation->outlet_cod_mm, to = b.elevation->inlet_cod_mm;
            const double delta = std::abs(to - from),
                         tolerance = assumptions_.distance_tolerance_mm;
            if (delta <= tolerance)
                continue;
            const auto fail = [&](const char *message) {
                throw geometry::PlacementError(topology_.ducts[parent].id + " -> " + info.id +
                                               ": " + message);
            };
            if (a.flow > 0 && b.flow > 0 &&
                std::abs(a.flow - b.flow) >
                    assumptions_.flow_absolute_tolerance_cfm +
                        assumptions_.flow_relative_tolerance * std::max(a.flow, b.flow))
                fail("elevation transitions require matching flows");
            if (std::abs(*a.width - *b.width) > tolerance ||
                std::abs(*a.height - *b.height) > tolerance)
                fail("elevation transitions require matching final duct dimensions");
            const double rho = (fittings.elbow_inside_radius_ratio + 0.5) * *a.height;
            std::optional<double> selected;
            for (double degrees : angles) {
                const double angle = degrees * std::numbers::pi / 180;
                const double minimum =
                    2 * rho * (1 - std::cos(angle)) +
                    assumptions_.minimum_offset_straight_length_mm * std::sin(angle);
                if (delta + tolerance >= minimum) {
                    selected = angle;
                    break;
                }
            }
            if (!selected)
                fail("no supported elbow angle satisfies the actual minimum vertical displacement");
            const double angle = *selected;
            const double sine = std::sin(angle);
            const double cosine = std::abs(std::cos(angle)) < 1e-10 ? 0 : std::cos(angle);
            const double straight = (delta - 2 * rho * (1 - cosine)) / sine;
            const double bend_run = rho * sine, projected = 2 * bend_run + straight * cosine;
            auto &up = extents_[parent];
            auto &down = extents_[child];
            const bool centered = topology_.ducts[parent].children.size() == 1 &&
                                  std::abs(up.dx * down.dy - up.dy * down.dx) < 1e-8 &&
                                  up.dx * down.dx + up.dy * down.dy > 0;
            Point origin;
            if (centered) {
                up.high = std::min(up.high, up.source_length - projected / 2);
                down.low = std::max(down.low, projected / 2);
                origin = up.at(up.source_length - projected / 2);
            } else {
                origin = down.at(down.low);
                down.low += projected;
            }
            const double sign = to > from ? 1 : -1;
            const double pitch = sign * angle;
            const double first_out = from + sign * rho * (1 - cosine);
            const double second_in = first_out + sign * straight * sine;
            auto first = std::make_unique<RectangularElbow>(
                id(), b.flow, b.pressure_level, b.material, angle, b.width, b.height,
                sign > 0 ? ElbowOrientation::Upward : ElbowOrientation::Downward);
            first->elevation = ElevationProfile{from, first_out, 0, pitch};
            auto connector = std::make_unique<RectangularDuct>(
                id(), b.flow, b.pressure_level, b.material, b.width, b.height, straight);
            connector->elevation = ElevationProfile{first_out, second_in, pitch, pitch};
            auto second = std::make_unique<RectangularElbow>(
                id(), b.flow, b.pressure_level, b.material, angle, b.width, b.height,
                sign > 0 ? ElbowOrientation::Downward : ElbowOrientation::Upward);
            second->elevation = ElevationProfile{second_in, to, pitch, 0};
            const auto along = [&](double distance) {
                return Point{origin.x + down.dx * distance, origin.y + down.dy * distance};
            };
            context(first->id, origin, down.angle(), from);
            context(connector->id, along(bend_run), down.angle(), first_out, straight);
            context(second->id, along(bend_run + straight * cosine), down.angle(), second_in);
            auto start = node(std::move(first), info.id);
            auto middle = node(std::move(connector), info.id);
            auto finish = node(std::move(second), info.id);
            auto *downstream = nodes_.at(info.component_id);
            auto predecessor = downstream->parent().lock();
            predecessor->insert_between(*downstream, start);
            start->insert_between(*downstream, middle);
            middle->insert_between(*downstream, finish);
        }
    }
    void terminal_connections() {
        const auto &fittings = system_.config().fittings;
        std::unique_ptr<sizing::DuctSizer> branch_sizer;
        for (const auto &terminal : topology_.air_terminals) {
            const auto i = terminal.upstream_duct;
            const auto &parent = duct(i);
            const auto &owner = terminal.block.id;
            const auto neck_elevation =
                positive_metadata_value(terminal.block.metadata, "elevation");
            if (!neck_elevation)
                throw geometry::PlacementError(owner + ": terminal neck elevation is required");
            const double flow = positive_metadata_value(terminal.block.metadata, "flow")
                                    .value_or(terminal.at_duct_end ? parent.flow : 0);
            double branch_width = *parent.width, branch_height = *parent.height;
            if (!terminal.at_duct_end) {
                if (flow <= 0)
                    throw geometry::PlacementError(owner +
                        ": positive terminal flow is required to size the inline branch");
                try {
                    if (!branch_sizer) {
                        const auto config = network_.sizing.to_sizer_config();
                        if (network_.sizing.method == NetworkSizingMethod::EqualFriction)
                            branch_sizer = std::make_unique<sizing::EqualFrictionDuctSizer>(config);
                        else
                            branch_sizer = std::make_unique<sizing::EqualVelocityDuctSizer>(config);
                    }
                    // No preferred width: the main duct and terminal neck do not
                    // constrain automatic sizing of this individual terminal branch.
                    const auto size = branch_sizer->size_duct(sizing::SizingContext{flow});
                    branch_width = size.width;
                    branch_height = size.height;
                } catch (const std::exception& error) {
                    throw geometry::PlacementError(owner + ": inline branch sizing failed: " + error.what());
                }
            }
            const auto neck_w = positive_metadata_value(terminal.block.metadata, "width");
            const auto neck_h = positive_metadata_value(terminal.block.metadata, "height");
            const double width = neck_w && neck_h ? *neck_w : branch_width;
            const double height = neck_w && neck_h ? *neck_h : branch_height;
            const double symmetry = std::abs(width - height) <= assumptions_.distance_tolerance_mm
                                        ? std::numbers::pi / 2
                                        : std::numbers::pi;
            const double rotation =
                neck_w && neck_h ? std::remainder(extents_[i].angle() + std::numbers::pi / 2 -
                                                      terminal.block.raw_block.rotation,
                                                  symmetry)
                                 : 0;
            const bool reduce =
                std::abs(rotation) > 1e-8 ||
                std::abs(width - branch_width) > assumptions_.distance_tolerance_mm ||
                std::abs(height - branch_height) > assumptions_.distance_tolerance_mm;
            double from;
            std::shared_ptr<SheetMetalNode> fitting;
            const double cod = parent.elevation->outlet_cod_mm;
            if (terminal.at_duct_end) {
                for (const auto &child : nodes_.at(parent.id)->children())
                    if (auto *elbow = dynamic_cast<RectangularElbow *>(&child->component());
                        elbow && elbow->purpose == ElbowPurpose::Terminal) {
                        fitting = child;
                        break;
                    }
                if (!fitting)
                    throw geometry::PlacementError(owner + ": terminal elbow is missing");
                from = cod - (fittings.elbow_inside_radius_ratio + 0.5) * *parent.height;
                auto &elbow = dynamic_cast<RectangularElbow &>(fitting->component());
                elbow.elevation = ElevationProfile{cod, from, 0, -std::numbers::pi / 2};
                result_.owners[elbow.id] = owner;
            } else {
                const double at = extents_[i].project(terminal.block.raw_block.insertion);
                if (at < extents_[i].low - assumptions_.distance_tolerance_mm ||
                    at > extents_[i].high + assumptions_.distance_tolerance_mm)
                    throw geometry::PlacementError(
                        owner +
                        ": inline terminal overlaps another fitting or elevation transition");
                const double bod = cod - *parent.height / 2;
                from = bod - fittings.takeoff_length;
                auto shoe = std::make_unique<RectangularShoeTakeoff>(
                    id(), flow, parent.pressure_level, parent.material, TakeoffSide::Left,
                    branch_width, branch_height, std::nullopt, fittings.takeoff_length);
                shoe->orientation = TakeoffOrientation::Downward;
                shoe->elevation =
                    ElevationProfile{bod, from, -std::numbers::pi / 2, -std::numbers::pi / 2};
                fitting = node(std::move(shoe), owner, false);
                nodes_.at(parent.id)->add_child(fitting);
            }
            const double reducer_length = reduce ? fittings.reducer_length : 0;
            const double length = from - *neck_elevation - reducer_length;
            if (length + assumptions_.distance_tolerance_mm <
                assumptions_.minimum_offset_straight_length_mm)
                throw geometry::PlacementError(
                    owner + ": insufficient vertical space for the terminal duct and reducer");
            auto vertical = std::make_unique<RectangularDuct>(id(), flow, parent.pressure_level,
                                                              parent.material, branch_width,
                                                              branch_height, length);
            vertical->elevation = ElevationProfile{from, *neck_elevation + reducer_length,
                                                   -std::numbers::pi / 2, -std::numbers::pi / 2};
            if (auto *shoe = dynamic_cast<RectangularShoeTakeoff *>(&fitting->component()))
                shoe->branch_duct_id = vertical->id;
            auto vertical_node = node(std::move(vertical), owner, false);
            fitting->add_child(vertical_node);
            if (reduce) {
                auto reducer = std::make_unique<RectangularReducer>(
                    id(), flow, parent.pressure_level, parent.material, branch_width, branch_height,
                    branch_width, branch_height, width, height, reducer_length);
                reducer->outlet_rotation = rotation;
                reducer->elevation =
                    ElevationProfile{*neck_elevation + reducer_length, *neck_elevation,
                                     -std::numbers::pi / 2, -std::numbers::pi / 2};
                vertical_node->add_child(node(std::move(reducer), owner, false));
            }
        }
    }

  public:
    PlanBuilder(DuctSystem &system, NetworkTopology &topology, const DuctNetwork &network,
                const geometry::GeometryRepresentations &flat,
                std::map<int, geometry::PlacementContext> contexts)
        : system_(system), topology_(topology), network_(network),
          result_{std::move(contexts), {}} {
        assumptions_.validate();
        for (auto *entry : system.preorder_traversal()) {
            nodes_.emplace(entry->component().id, entry);
            next_id_ = std::max(next_id_, static_cast<std::int64_t>(entry->component().id) + 1);
        }
        for (const auto &segment : network_.segmented_lines_infos)
            metadata_.emplace(segment.id, &segment.metadata);
        for (const auto &info : topology_.ducts) {
            const auto &line = info.line;
            const double length = std::hypot(line.end.x - line.start.x, line.end.y - line.start.y);
            Extent extent{line.start,
                          (line.end.x - line.start.x) / length,
                          (line.end.y - line.start.y) / length,
                          length,
                          0,
                          length};
            const auto &axis = flat.at(info.component_id).layout_skeleton.at(0);
            extent.low = extent.project(axis.start);
            extent.high = extent.project(axis.end);
            extents_.push_back(extent);
        }
    }
    NetworkElevationPlan build() {
        resolve_elevations();
        offsets();
        terminal_connections();
        for (std::size_t i = 0; i < topology_.ducts.size(); ++i) {
            const auto &extent = extents_[i];
            const double length = extent.high - extent.low;
            if (length <= geometry::PLACEMENT_EPS_MM)
                throw geometry::PlacementError(topology_.ducts[i].id +
                                               ": fittings leave no usable horizontal duct length");
            context(duct(i).id, extent.at(extent.low), extent.angle(),
                    duct(i).elevation->inlet_cod_mm, length);
        }
        return std::move(result_);
    }
};
} // namespace
NetworkElevationPlan
NetworkElevationPlanner::plan(DuctSystem &system, NetworkTopology &topology,
                              const DuctNetwork &network,
                              const geometry::GeometryRepresentations &flat_geometry,
                              std::map<int, geometry::PlacementContext> flat_contexts) const {
    return PlanBuilder{system, topology, network, flat_geometry, std::move(flat_contexts)}.build();
}
} // namespace dsd::application
