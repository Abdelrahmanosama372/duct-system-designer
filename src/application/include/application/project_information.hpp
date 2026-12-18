#pragma once

#include <cmath>
#include <cwctype>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace dsd::application {

// A stable DWG boundary reference; temporary rectangle vertices stay in the UI draft.
struct BuildingLevel {
    std::string id;
    std::wstring name;
    double elevation_mm = 0;
    std::string boundary_handle;
    bool operator==(const BuildingLevel &) const = default;
};

inline void validate_building_levels(const std::vector<BuildingLevel> &levels) {
    if (levels.size() > 1000)
        throw std::invalid_argument("A project supports at most 1,000 building levels.");
    std::set<std::string> ids;
    std::set<std::wstring> names;
    for (const auto &level : levels) {
        if (!level.id.starts_with("LVL-") || level.id.size() > 64 ||
            level.id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-") !=
                std::string::npos ||
            !ids.insert(level.id).second)
            throw std::invalid_argument("Invalid or duplicate building level ID.");
        auto name = level.name;
        while (!name.empty() && std::iswspace(name.front()))
            name.erase(name.begin());
        while (!name.empty() && std::iswspace(name.back()))
            name.pop_back();
        for (auto &ch : name)
            ch = static_cast<wchar_t>(std::towupper(ch));
        if (name.empty() || name.size() > 200 || !names.insert(name).second)
            throw std::invalid_argument("Building level names must be nonempty and unique.");
        if (!std::isfinite(level.elevation_mm))
            throw std::invalid_argument("Invalid building level elevation.");
        if (level.boundary_handle.size() > 16 ||
            level.boundary_handle.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
            throw std::invalid_argument("Invalid building level boundary reference.");
    }
}

// Every field is optional; an empty string represents a blank field.
struct ProjectInformation {
    std::wstring project_name;
    std::wstring project_number;
    std::wstring building_name;
    std::wstring project_address;
    std::wstring client_name;
    std::wstring organization_name;
    std::wstring author;
    std::wstring level_name;
    std::wstring drawing_number;
    std::wstring revision;
    std::wstring additional_information;
    std::vector<BuildingLevel> building_levels;

    bool operator==(const ProjectInformation &) const = default;
};

} // namespace dsd::application
