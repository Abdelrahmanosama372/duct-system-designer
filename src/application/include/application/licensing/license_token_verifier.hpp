#pragma once
#include "application/licensing/license.hpp"

namespace dsd::application::licensing {
// Platform adapter performs established RS256 verification; tests inject a fixture verifier.
using Rs256SignatureVerifier = std::function<bool(std::string_view, std::span<const std::uint8_t>)>;

class LicenseTokenVerifier {
    LicenseConfiguration configuration_;
    Rs256SignatureVerifier verify_signature_;

public:
    LicenseTokenVerifier(LicenseConfiguration configuration, Rs256SignatureVerifier verify_signature);
    // Only an authenticated pending token may defer expiry, so the server can approve it.
    // Approved expiry is always enforced. No decoded payload is used before verification.
    LicenseClaims verify(std::string_view token, std::string_view fingerprint, LicenseTime now,
                         bool defer_pending_expiration = false) const;
};
} // namespace dsd::application::licensing
