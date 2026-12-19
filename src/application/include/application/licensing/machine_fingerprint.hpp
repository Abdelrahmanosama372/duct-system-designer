#pragma once

#include <cstdint>
#include <string>

namespace dsd::application::licensing {
// A fingerprint is an identifier, not a secret or proof of authentication.
struct MachineFingerprint {
    std::string value;
    std::uint32_t version;
};
} // namespace dsd::application::licensing
