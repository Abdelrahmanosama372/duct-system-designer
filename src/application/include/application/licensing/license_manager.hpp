#pragma once
#include "application/licensing/license_token_verifier.hpp"

namespace dsd::application::licensing {
class LicenseManager {
    LicenseStore &store_;
    LicenseServer &server_;
    const LicenseTokenVerifier &verifier_;
    std::function<LicenseTime()> clock_;
    StartupAuthorization authorization_;
    bool attempted_ = false;

public:
    LicenseManager(LicenseStore &store, LicenseServer &server, const LicenseTokenVerifier &verifier,
                   std::function<LicenseTime()> clock = license_now);
    // Once per manager/session. Subsequent calls return the cached decision without I/O.
    StartupAuthorization authorize_startup(const LicenseMachine &machine) noexcept;

    StartupAuthorization authorization() const {
        return authorization_;
    }
};
} // namespace dsd::application::licensing
