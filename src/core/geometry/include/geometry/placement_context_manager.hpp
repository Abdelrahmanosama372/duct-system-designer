#pragma once

#include "ductsystem/duct_fitting_tree.hpp"
#include "geometry/geometric_representation.hpp"
#include "geometry/placement_context.hpp"
#include "geometry/source_geometry_repository.hpp"
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace dsd::geometry {

class PlacementError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;

    PlacementError(std::string message, std::string diagnostic_code, std::string source_id,
                   std::map<std::string, double> context = {})
        : std::invalid_argument(std::move(message)), code(std::move(diagnostic_code)), item_id(std::move(source_id)),
          details(std::move(context)) {
    }

    std::string code = "fitting.placement.failed";
    std::string item_id;
    std::map<std::string, double> details;
};

// All failures are collected before any duct lengths are modified.
class PlacementFailures : public PlacementError {
public:
    explicit PlacementFailures(std::vector<PlacementError> failures)
        : PlacementError(failures.empty() ? "Duct placement failed" : failures.front().what()),
          issues(std::move(failures)) {
    }

    std::vector<PlacementError> issues;
};

class PlacementContextManager {
public:
    PlacementContextManager(ductsystem::DuctFittingTree &tree, SourceGeometryRepository source,
                            std::map<int, PlacementContext> overrides = {},
                            std::map<int, std::string> source_labels = {});

    [[nodiscard]] ductsystem::DuctFittingTree &tree() const {
        return tree_;
    }

    void set_fitting_layouts(const GeometryRepresentations &layouts);
    [[nodiscard]] PlacementContext find_context(const ductsystem::SheetMetalComponent &component) const;

private:
    ductsystem::DuctFittingTree &tree_;
    const SourceGeometryRepository source_;
    GeometryRepresentations layouts_;
    const std::map<int, PlacementContext> overrides_;
    const std::map<int, std::string> source_labels_;

    ductsystem::SheetMetalNode &node_for(const ductsystem::SheetMetalComponent &component) const;
    const Line &source(const ductsystem::SheetMetalNode &node) const;
    std::shared_ptr<const ductsystem::SheetMetalNode> upstream(const ductsystem::SheetMetalNode &node) const;
    double extension(const ductsystem::SheetMetalNode &node) const;
    std::pair<double, double> skeleton_interval(const ductsystem::SheetMetalNode &fitting,
                                                const ductsystem::SheetMetalNode &duct, const char *connection) const;
    double duct_end(const ductsystem::SheetMetalNode &node, const Line &line) const;
    PlacementContext duct_context(const ductsystem::SheetMetalNode &node) const;
};

} // namespace dsd::geometry
