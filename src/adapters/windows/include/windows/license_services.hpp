#pragma once
#include "application/licensing/license_manager.hpp"
#include <filesystem>

namespace dsd::windows {
// TLS verification stays enabled. Only HTTPS Google Apps Script redirects are followed.
std::string post_license_json(std::string_view url, std::string_view json);
std::string new_license_request_id();
application::licensing::Rs256SignatureVerifier make_license_signature_verifier(std::string public_key_pem);

class WindowsLicenseStore final : public application::licensing::LicenseStore {
    std::filesystem::path path_;

public:
    WindowsLicenseStore(); // %LOCALAPPDATA%\DuctSystemDesigner\Licensing\license.json
    explicit WindowsLicenseStore(std::filesystem::path path); // Isolated path for integration tests.
    std::optional<application::licensing::StoredLicense> load() override;
    void save(const application::licensing::StoredLicense &license) override;
};

// No UI or ObjectARX dependencies. Performs one complete startup decision.
application::licensing::StartupAuthorization authorize_dsd_startup() noexcept;
} // namespace dsd::windows
