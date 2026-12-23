#include "ductsystem/visitors/geometry_constructor.hpp"

namespace dsd::ductsystem {

GeometryConstructorVisitor::GeometryConstructorVisitor(geometry::PlacementContextManager &manager,
                                                       geometry::RectangularGeometricRepresentationBuilder &builder)
    : context_manager_(manager), builder_(builder) {
}

void GeometryConstructorVisitor::construct() {
    const auto nodes = context_manager_.tree().preorder_traversal();
    representations_.clear();
    context_manager_.set_fitting_layouts({});
    for (auto *node : nodes) {
        const auto *rectangular = dynamic_cast<const RectangularSheetMetalComponent *>(&node->component());
        if (rectangular && !rectangular->plan_visible) {
            representations_.emplace(rectangular->id, geometry::GeometricRepresentation{rectangular->id, {}, {}});
            continue;
        }
        if (!dynamic_cast<RectangularDuct *>(&node->component()))
            node->component().accept(*this);
    }
    // Reposition reducers after all outlet fitting footprints are known. Work
    // downstream first so consecutive reducers use the final downstream layout.
    for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
        if (auto *reducer = dynamic_cast<RectangularReducer *>(&(*it)->component())) {
            if (!reducer->plan_visible)
                continue;
            context_manager_.set_fitting_layouts(representations_);
            visit_rectangular_reducer(*reducer);
        }
    }
    context_manager_.set_fitting_layouts(representations_);
    std::map<int, geometry::PlacementContext> contexts;
    std::vector<geometry::PlacementError> failures;
    // Check every duct connection against the completed fitting layouts. These
    // read-only checks are independent; no duct length is changed on failure.
    for (auto *node : nodes) {
        if (dynamic_cast<RectangularDuct *>(&node->component())) {
            if (!dynamic_cast<const RectangularSheetMetalComponent &>(node->component()).plan_visible)
                continue;
            try {
                contexts.emplace(node->component().id, context_manager_.find_context(node->component()));
            } catch (const geometry::PlacementError &error) {
                failures.push_back(error);
            }
        }
    }
    if (!failures.empty())
        throw geometry::PlacementFailures(std::move(failures));
    for (auto *node : nodes) {
        if (auto *component = dynamic_cast<RectangularDuct *>(&node->component())) {
            if (!component->plan_visible)
                continue;
            duct(*component, contexts.at(component->id));
        }
    }
}

void GeometryConstructorVisitor::duct(RectangularDuct &component, const geometry::PlacementContext &context) {
    if (!context.length) {
        throw geometry::GeometryConstructionError("Duct placement requires a final length");
    }
    auto sized = component;
    sized.length = context.length;
    auto representation = builder_.build_duct(sized, context);
    component.length = context.length;
    representations_.insert_or_assign(component.id, std::move(representation));
}

void GeometryConstructorVisitor::visit_rectangular_duct(RectangularDuct &component) {
    duct(component, context_manager_.find_context(component));
}

void GeometryConstructorVisitor::visit_rectangular_elbow(RectangularElbow &component) {
    representations_.insert_or_assign(component.id,
                                      builder_.build_elbow(component, context_manager_.find_context(component)));
}

void GeometryConstructorVisitor::visit_rectangular_shoetakeoff(RectangularShoeTakeoff &component) {
    representations_.insert_or_assign(component.id,
                                      builder_.build_shoetakeoff(component, context_manager_.find_context(component)));
}

void GeometryConstructorVisitor::visit_rectangular_reducer(RectangularReducer &component) {
    representations_.insert_or_assign(component.id,
                                      builder_.build_reducer(component, context_manager_.find_context(component)));
}

void GeometryConstructorVisitor::visit_rectangular_endcap(RectangularEndcap &component) {
    representations_.insert_or_assign(component.id,
                                      builder_.build_endcap(component, context_manager_.find_context(component)));
}

} // namespace dsd::ductsystem
