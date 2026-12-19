#pragma once
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace dsd::application::licensing::detail {
inline nlohmann::json parse_json(std::string_view text) {
    std::vector<std::set<std::string>> keys;
    auto callback = [&](int depth, nlohmann::json::parse_event_t event, nlohmann::json &value) {
        if (depth > 8)
            throw std::invalid_argument("License JSON nesting exceeds the limit.");
        if (event == nlohmann::json::parse_event_t::object_start)
            keys.emplace_back();
        if (event == nlohmann::json::parse_event_t::key && !keys.back().insert(value.get<std::string>()).second)
            throw std::invalid_argument("License JSON contains duplicate fields.");
        if (event == nlohmann::json::parse_event_t::object_end)
            keys.pop_back();
        return true;
    };
    auto value = nlohmann::json::parse(text, callback);
    if (!value.is_object())
        throw std::invalid_argument("License JSON must be an object.");
    return value;
}

inline std::string string_field(const nlohmann::json &value, const char *name, std::size_t limit = 256) {
    const auto &field = value.at(name);
    if (!field.is_string())
        throw std::invalid_argument("Invalid license string field.");
    auto text = field.get<std::string>();
    if (text.empty() || text.size() > limit || text.find('\0') != std::string::npos)
        throw std::invalid_argument("Invalid license string length or NUL.");
    return text;
}

inline int integer_field(const nlohmann::json &value, const char *name) {
    const auto &field = value.at(name);
    if (!field.is_number_integer() || field < 0 || field > 100000)
        throw std::invalid_argument("Invalid license integer field.");
    return field.get<int>();
}
} // namespace dsd::application::licensing::detail
