#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace dsd::application::licensing {
// Raw identifiers are transient inputs, never log or persist them here.
struct MachineIdentity {
    std::wstring machine_guid;
    std::wstring system_uuid;
    std::uint32_t system_volume_serial;
    // Informational only: excluded from canonicalization and fingerprinting.
    std::wstring windows_username = {};
    std::wstring computer_name = {};
};

std::string normalize_machine_guid(std::wstring_view value);
std::string normalize_system_uuid(std::wstring_view value);
std::string format_system_volume_serial(std::uint32_t value);

// Metadata preserves Unicode and case, trims ASCII whitespace, rejects empty/NUL values.
std::wstring normalize_windows_username(std::wstring_view value);
std::wstring normalize_computer_name(std::wstring_view value);

// Version 1: UTF-8 without BOM; LF separators, exact field order, no final LF.
// All normalized characters are ASCII, which are already valid UTF-8 bytes.
// Throws std::invalid_argument if any mandatory identifier is invalid.
std::string canonical_machine_identity(const MachineIdentity &identity);
} // namespace dsd::application::licensing
