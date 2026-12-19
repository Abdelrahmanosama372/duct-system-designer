#include "application/licensing/machine_identity.hpp"

#include <algorithm>
#include <stdexcept>

namespace dsd::application::licensing {
namespace {
constexpr bool ascii_space(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\n' || c == L'\r' || c == L'\f' || c == L'\v';
}

std::string normalize_identifier(std::wstring_view value, const char *error) {
    while (!value.empty() && ascii_space(value.front()))
        value.remove_prefix(1);
    while (!value.empty() && ascii_space(value.back()))
        value.remove_suffix(1);
    std::string result;
    result.reserve(32);
    for (wchar_t c : value) {
        if (c == L'{' || c == L'}' || c == L'-')
            continue;
        if (c >= L'a' && c <= L'f')
            c -= L'a' - L'A';
        if (!((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'F')) || result.size() == 32)
            throw std::invalid_argument(error);
        result.push_back(static_cast<char>(c));
    }
    if (result.size() != 32 || std::all_of(result.begin(), result.end(), [](char c) { return c == '0'; }) ||
        std::all_of(result.begin(), result.end(), [](char c) { return c == 'F'; }))
        throw std::invalid_argument(error);
    return result;
}

std::wstring normalize_metadata(std::wstring_view value, const char *error) {
    while (!value.empty() && ascii_space(value.front()))
        value.remove_prefix(1);
    while (!value.empty() && ascii_space(value.back()))
        value.remove_suffix(1);
    if (value.empty() || value.find(L'\0') != std::wstring_view::npos)
        throw std::invalid_argument(error);
    return std::wstring(value);
}
} // namespace

std::wstring normalize_windows_username(std::wstring_view value) {
    return normalize_metadata(value, "Windows username must be non-empty and contain no embedded NUL.");
}

std::wstring normalize_computer_name(std::wstring_view value) {
    return normalize_metadata(value, "Computer name must be non-empty and contain no embedded NUL.");
}

std::string normalize_machine_guid(std::wstring_view value) {
    return normalize_identifier(value,
                                "Machine GUID must contain 32 hexadecimal digits and cannot be all zero or all F.");
}

std::string normalize_system_uuid(std::wstring_view value) {
    return normalize_identifier(value,
                                "SMBIOS UUID must contain 32 hexadecimal digits and cannot be all zero or all F.");
}

std::string format_system_volume_serial(std::uint32_t value) {
    if (value == 0 || value == UINT32_MAX)
        throw std::invalid_argument("Windows system volume serial cannot be zero or FFFFFFFF.");
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result(8, '0');
    for (int i = 7; i >= 0; --i) {
        result[static_cast<std::size_t>(i)] = digits[value & 15];
        value >>= 4;
    }
    return result;
}

std::string canonical_machine_identity(const MachineIdentity &identity) {
    const auto guid = normalize_machine_guid(identity.machine_guid);
    const auto uuid = normalize_system_uuid(identity.system_uuid);
    const auto serial = format_system_volume_serial(identity.system_volume_serial);
    return "DSD-MACHINE-V1\nMACHINE_GUID=" + guid + "\nSYSTEM_UUID=" + uuid + "\nVOLUME_SERIAL=" + serial;
}
} // namespace dsd::application::licensing
