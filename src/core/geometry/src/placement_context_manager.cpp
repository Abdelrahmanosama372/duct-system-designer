#include "geometry/placement_context_manager.hpp"
#include "geometry/rectangular_geometry_builder.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>

namespace dsd::geometry {
namespace {

struct Axis {
    double x;
    double y;
    double length;
};

Axis axis(const Line &line) {
    const double dx = line.end.x - line.start.x, dy = line.end.y - line.start.y;
    const double length = std::hypot(dx, dy);
    if (!std::isfinite(length) || length <= PLACEMENT_EPS_MM) {
        throw PlacementError("Source line has no usable XY length");
    }
    return {dx / length, dy / length, length};
}

Point along(const Line &line, double distance) {
    const auto direction = axis(line);
    return {line.start.x + distance * direction.x, line.start.y + distance * direction.y};
}

double width_of(const ductsystem::RectangularSheetMetalComponent &c) {
    if (!c.width || !std::isfinite(*c.width) || *c.width <= 0) {
        throw PlacementError("Placement requires sized component " + std::to_string(c.id));
    }
    return *c.width;
}

} // namespace

PlacementContextManager::PlacementContextManager(ductsystem::DuctFittingTree &tree, SourceGeometryRepository source,
                                                 std::map<int, PlacementContext> overrides,
                                                 std::map<int, std::string> source_labels)
    : tree_(tree), source_(std::move(source)), overrides_(std::move(overrides)),
      source_labels_(std::move(source_labels)) {
}

void PlacementContextManager::set_fitting_layouts(const GeometryRepresentations &layouts) {
    layouts_ = layouts;
}

ductsystem::SheetMetalNode &PlacementContextManager::node_for(const ductsystem::SheetMetalComponent &component) const {
    for (auto *node : tree_.preorder_traversal()) {
        if (&node->component() == &component)
            return *node;
    }
    throw PlacementError("Component is not in this tree");
}

const Line &PlacementContextManager::source(const ductsystem::SheetMetalNode &node) const {
    if (!dynamic_cast<const ductsystem::RectangularDuct *>(&node.component())) {
        throw PlacementError("A source line is required for a duct node");
    }
    return source_.get_line(node.component().id);
}

std::shared_ptr<const ductsystem::SheetMetalNode>
PlacementContextManager::upstream(const ductsystem::SheetMetalNode &node) const {
    auto current = node.parent().lock();
    while (current) {
        if (dynamic_cast<const ductsystem::RectangularDuct *>(&current->component()))
            return current;
        current = current->parent().lock();
    }
    throw PlacementError("Fitting has no upstream duct");
}

double PlacementContextManager::extension(const ductsystem::SheetMetalNode &node) const {
    const bool capped = std::any_of(node.children().begin(), node.children().end(), [](const auto &child) {
        return dynamic_cast<const ductsystem::RectangularEndcap *>(&child->component()) != nullptr;
    });
    if (!capped)
        return 0;
    double largest = 0;
    for (const auto &child : node.children()) {
        if (const auto *shoe = dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&child->component())) {
            largest = std::max(largest, width_of(*shoe));
        }
    }
    return 2 * largest;
}

PlacementContext PlacementContextManager::find_context(const ductsystem::SheetMetalComponent &component) const {
    auto &node = node_for(component);
    if (const auto found = overrides_.find(component.id); found != overrides_.end())
        return found->second;
    if (dynamic_cast<const ductsystem::RectangularDuct *>(&component))
        return duct_context(node);
    const auto parent = upstream(node);
    const auto &line = source(*parent);
    const auto direction = axis(line);
    double angle = std::atan2(direction.y, direction.x);
    Point origin;
    if (dynamic_cast<const ductsystem::RectangularElbow *>(&component)) {
        origin = along(line, direction.length);
    } else if (const auto *reducer = dynamic_cast<const ductsystem::RectangularReducer *>(&component)) {
        // At a takeoff junction, base the clearance on the side branch, not
        // the main duct feeding the reducer. Takeoff width is sized from its branch.
        double branch_width = 0;
        for (const auto &sibling : parent->children()) {
            const auto *takeoff = dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&sibling->component());
            if (takeoff && takeoff->orientation == ductsystem::TakeoffOrientation::Horizontal &&
                takeoff->branch_duct_id)
                branch_width = std::max(branch_width, width_of(*takeoff));
        }
        // A reducer between inline ducts has no side branch; preserve its inlet-width rule.
        if (branch_width == 0)
            branch_width = width_of(dynamic_cast<const ductsystem::RectangularDuct &>(parent->component()));
        double factor = 1.5;
        if (layouts_.contains(component.id)) {
            if (node.children().size() != 1 ||
                !dynamic_cast<const ductsystem::RectangularDuct *>(&node.children().front()->component()))
                throw PlacementError("Reducer requires its sole downstream duct child");
            if (!reducer->length || !std::isfinite(*reducer->length) || *reducer->length <= 0)
                throw PlacementError("Reducer requires a positive finite length");
            const auto &downstream = *node.children().front();
            const auto &downstream_line = source(downstream);
            const auto downstream_axis = axis(downstream_line);
            const double end = duct_end(downstream, downstream_line);
            // Fitting geometry is available on the second pass. Include outlet
            // setbacks and try each factor in order, without changing reducer length.
            for (int step = 15; step >= 10; --step) {
                factor = step / 10.0;
                const auto inlet = along(line, direction.length + factor * branch_width);
                const Point outlet{inlet.x + *reducer->length * direction.x, inlet.y + *reducer->length * direction.y};
                const double start = (outlet.x - downstream_line.start.x) * downstream_axis.x +
                                     (outlet.y - downstream_line.start.y) * downstream_axis.y;
                if (end - start > PLACEMENT_EPS_MM)
                    break;
            }
        }
        origin = along(line, direction.length + factor * branch_width);
    } else if (const auto *shoe = dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&component)) {
        if (node.children().size() != 1 || !shoe->branch_duct_id ||
            node.children().front()->component().id != *shoe->branch_duct_id) {
            throw PlacementError("Shoe requires its sole branch duct child");
        }
        const auto &duct = dynamic_cast<const ductsystem::RectangularDuct &>(parent->component());
        const auto &branch = source(*node.children().front());
        const auto branch_direction = axis(branch);
        origin = along(branch, width_of(duct) / 2);
        angle = std::atan2(branch_direction.y, branch_direction.x);
    } else if (dynamic_cast<const ductsystem::RectangularEndcap *>(&component)) {
        origin = along(line, direction.length + extension(*parent));
    } else {
        throw PlacementError("Unsupported fitting");
    }
    return {Transform2D{origin, angle}};
}

std::pair<double, double> PlacementContextManager::skeleton_interval(const ductsystem::SheetMetalNode &fitting,
                                                                     const ductsystem::SheetMetalNode &duct,
                                                                     const char *connection) const {
    const auto &line = source(duct);
    const auto found = layouts_.find(fitting.component().id);
    if (found == layouts_.end()) {
        throw PlacementError("Construct fitting geometry before connecting ducts");
    }
    const auto direction = axis(line);
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();
    for (const auto &segment : found->second.layout_skeleton) {
        const auto on_axis = [&](const Point &p) {
            return std::abs((p.x - line.start.x) * direction.y - (p.y - line.start.y) * direction.x) <=
                   PLACEMENT_EPS_MM;
        };
        if (on_axis(segment.start) && on_axis(segment.end)) {
            for (const auto &p : {segment.start, segment.end}) {
                const double distance = (p.x - line.start.x) * direction.x + (p.y - line.start.y) * direction.y;
                low = std::min(low, distance);
                high = std::max(high, distance);
            }
        }
    }
    if (!std::isfinite(low) || !std::isfinite(high)) {
        const auto label = source_labels_.find(duct.component().id);
        const auto &component = fitting.component();
        const char *kind = dynamic_cast<const ductsystem::RectangularElbow *>(&component)         ? "elbow"
                           : dynamic_cast<const ductsystem::RectangularReducer *>(&component)     ? "reducer"
                           : dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&component) ? "shoe takeoff"
                           : dynamic_cast<const ductsystem::RectangularEndcap *>(&component)      ? "endcap"
                                                                                                  : "fitting";
        std::ostringstream message;
        message.imbue(std::locale::classic());
        message << (label != source_labels_.end() ? label->second
                                                  : "Duct component " + std::to_string(duct.component().id))
                << ": Fitting has no skeleton along source duct" << " (" << connection << " connection; " << kind
                << " component " << component.id << std::fixed << std::setprecision(3) << "; source XY: ("
                << line.start.x << ", " << line.start.y << ") -> (" << line.end.x << ", " << line.end.y << ") mm"
                << "; source length: " << direction.length << " mm" << "; alignment tolerance: " << PLACEMENT_EPS_MM
                << " mm" << "; skeleton segments: " << found->second.layout_skeleton.size();
        // Diagnostics only: choose the segment closest to passing the existing
        // both-endpoints-on-axis check. Do not change placement or its tolerance.
        const Line *closest = nullptr;
        double closest_start = 0, closest_end = 0;
        double closest_deviation = std::numeric_limits<double>::infinity();
        for (const auto &segment : found->second.layout_skeleton) {
            const auto offset = [&](const Point &p) {
                return std::abs((p.x - line.start.x) * direction.y - (p.y - line.start.y) * direction.x);
            };
            const double start_offset = offset(segment.start), end_offset = offset(segment.end);
            if (!std::isfinite(start_offset) || !std::isfinite(end_offset))
                continue;
            const double deviation = std::max(start_offset, end_offset);
            if (deviation < closest_deviation) {
                closest = &segment;
                closest_start = start_offset;
                closest_end = end_offset;
                closest_deviation = deviation;
            }
        }
        if (closest) {
            message << "; closest skeleton XY: (" << closest->start.x << ", " << closest->start.y << ") -> ("
                    << closest->end.x << ", " << closest->end.y << ") mm"
                    << "; perpendicular endpoint offsets: " << closest_start << ", " << closest_end
                    << " mm (both must be <= " << PLACEMENT_EPS_MM << " mm)";
        } else {
            message << (found->second.layout_skeleton.empty() ? "; fitting skeleton is empty"
                                                              : "; no skeleton segment has finite endpoint offsets");
        }
        message << ")";
        throw PlacementError(message.str(), "fitting.skeleton.misaligned",
                             label != source_labels_.end() ? label->second : std::string{},
                             {{"source_length_mm", direction.length},
                              {"fitting_component_id", static_cast<double>(component.id)},
                              {"alignment_tolerance_mm", PLACEMENT_EPS_MM}});
    }
    return {low, high};
}

double PlacementContextManager::duct_end(const ductsystem::SheetMetalNode &node, const Line &line) const {
    double end = axis(line).length + extension(node);
    for (const auto &child : node.children()) {
        if (dynamic_cast<const ductsystem::RectangularElbow *>(&child->component())) {
            end = std::min(end, skeleton_interval(*child, node, "outlet").first);
        } else if (dynamic_cast<const ductsystem::RectangularReducer *>(&child->component())) {
            end = skeleton_interval(*child, node, "outlet").first;
        }
    }
    return end;
}

PlacementContext PlacementContextManager::duct_context(const ductsystem::SheetMetalNode &node) const {
    const auto &line = source(node);
    const auto direction = axis(line);
    double start = 0;
    if (const auto parent = node.parent().lock();
        parent && !dynamic_cast<const ductsystem::RectangularDuct *>(&parent->component())) {
        start = skeleton_interval(*parent, node, "inlet").second;
    }
    const double end = duct_end(node, line);
    if (!std::isfinite(end - start) || end - start <= PLACEMENT_EPS_MM) {
        const auto label = source_labels_.find(node.component().id);
        std::ostringstream message;
        message.imbue(std::locale::classic());
        message << (label != source_labels_.end() ? label->second
                                                  : "Duct component " + std::to_string(node.component().id))
                << ": fittings leave no positive straight duct length" << std::fixed << std::setprecision(1)
                << " (source length: " << direction.length << " mm; inlet setback: " << start
                << " mm; outlet setback: " << direction.length - end << " mm; remaining: " << end - start << " mm)";
        throw PlacementError(message.str(), "duct.straight_length.insufficient",
                             label != source_labels_.end() ? label->second : std::string{},
                             {{"source_length_mm", direction.length},
                              {"inlet_setback_mm", start},
                              {"outlet_setback_mm", direction.length - end},
                              {"remaining_length_mm", end - start}});
    }
    return {Transform2D{along(line, start), std::atan2(direction.y, direction.x)}, ViewType::Plan, 0, end - start};
}

} // namespace dsd::geometry
