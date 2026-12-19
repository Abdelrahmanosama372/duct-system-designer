#include "application/section_generation.hpp"
#include "application/multi_level_model_inputs.hpp"
#include <cwctype>
#include <type_traits>

namespace dsd::application {
bool SectionRegionState::needs_regeneration() const {
    const auto near = [](double a, double b) { return std::abs(a - b) <= 1e-6; };
    const auto same = [&](geometry::Point3D a, geometry::Point3D b) {
        return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z);
    };
    return !same(generated_.first, current_.first) || !same(generated_.second, current_.second) ||
           !near(generated_.depth, current_.depth) || generated_.reverse != current_.reverse;
}

std::wstring normalize_section_name(std::wstring name) {
    while (!name.empty() && std::iswspace(name.front()))
        name.erase(name.begin());
    while (!name.empty() && std::iswspace(name.back()))
        name.pop_back();
    if (name.empty() || name.size() > 80 || name.back() == L'.' ||
        name.find_first_of(L"<>:\"/\\|?*") != std::wstring::npos ||
        std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < 32; }))
        throw std::invalid_argument("Enter a valid section name without file path characters or a trailing dot.");
    auto device = name.substr(0, name.find(L'.'));
    while (!device.empty() && (device.back() == L' ' || device.back() == L'.'))
        device.pop_back();
    for (auto &c : device)
        c = static_cast<wchar_t>(std::towupper(c));
    if (device == L"CON" || device == L"PRN" || device == L"AUX" || device == L"NUL" ||
        (device.size() == 4 && (device.starts_with(L"COM") || device.starts_with(L"LPT")) &&
         (device[3] >= L'1' && device[3] <= L'9')))
        throw std::invalid_argument("That section name is reserved by Windows.");
    return name;
}

SectionPlan plan_section(const SectionDefinition &definition, const std::vector<LevelBoundary> &boundaries,
                         const std::vector<BuildingLevel> &levels) {
    geometry::SectionVolume unlimited{definition.first, definition.second, definition.depth, definition.reverse};
    const auto midpoint = unlimited.to_world({unlimited.width() / 2, 0, -unlimited.depth() / 2});
    std::optional<LevelBoundary> current;
    for (const auto &boundary : boundaries) {
        if (!contains_xy(boundary, {midpoint.x, midpoint.y}, 1e-6))
            continue;
        if (current)
            throw std::invalid_argument("Section rectangle belongs to overlapping building levels.");
        current = boundary;
    }
    if (!current)
        return {unlimited, {}, {}};
    std::optional<BuildingLevel> above;
    for (const auto &level : levels)
        if (level.elevation_mm > current->level.elevation_mm && (!above || level.elevation_mm < above->elevation_mm))
            above = level;
    return {geometry::SectionVolume{definition.first, definition.second, definition.depth, definition.reverse,
                                    current->level.elevation_mm,
                                    above ? std::optional<double>(above->elevation_mm) : std::nullopt},
            current, above};
}

std::vector<Model3DSolid> prepare_section_solids(const RegisteredNetwork &record, const SectionPlan &plan) {
    geometry::Vector3D offset{};
    const auto &network = record.network;
    if (plan.level) {
        const auto &level = plan.level->level;
        if (network.multi_level) {
            const auto participating =
                std::find_if(network.multi_level->levels.begin(), network.multi_level->levels.end(),
                             [&](const auto &item) { return item.level_id == level.id && !item.item_ids.empty(); });
            if (participating == network.multi_level->levels.end())
                return {};
            // Shared models align floors to the root. Return XY to this floor's
            // actual drawing position; Z already includes its absolute elevation.
            const auto inputs = resolve_multi_level_model_inputs(network);
            const auto translation = inputs.levels.at(level.id).translation;
            offset = {-translation.x, -translation.y, 0};
        } else if (network.single_level) {
            if (network.single_level->id != level.id)
                return {};
        } else {
            // Older records have floor-relative models without a saved assignment.
            if (!network.root || network.root->vertices.empty() ||
                !contains_xy(*plan.level, network.root->vertices.front(), network.options.connection_tolerance_mm))
                return {};
            offset.z = level.elevation_mm;
        }
    }
    auto solids = Network3DGenerator{}.generate(record, {});
    for (auto &solid : solids) {
        solid.white = false; // Sections consistently use the network's color, including terminals.
        std::visit(
            [&](auto &shape) {
                using T = std::decay_t<decltype(shape)>;
                if constexpr (std::is_same_v<T, geometry::ExtrudedSolid>) {
                    for (auto &point : shape.profile)
                        point = point + offset;
                } else if constexpr (std::is_same_v<T, geometry::RevolvedSolid>) {
                    for (auto &point : shape.profile)
                        point = point + offset;
                    shape.axis_origin = shape.axis_origin + offset;
                } else {
                    for (auto &point : shape.inlet)
                        point = point + offset;
                    for (auto &point : shape.outlet)
                        point = point + offset;
                }
            },
            solid.definition);
    }
    return solids;
}
} // namespace dsd::application
