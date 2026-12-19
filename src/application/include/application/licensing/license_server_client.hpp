#pragma once
#include "application/licensing/license.hpp"

namespace dsd::application::licensing {
using LicenseHttpPost = std::function<std::string(std::string_view url, std::string_view json)>;
using LicenseRequestId = std::function<std::string()>;

class LicenseServerClient final : public LicenseServer {
    LicenseConfiguration configuration_;
    LicenseHttpPost post_;
    LicenseRequestId request_id_;
    LicenseServerResponse request(std::string action, std::string license_id, const LicenseMachine &machine);

public:
    LicenseServerClient(LicenseConfiguration configuration, LicenseHttpPost post, LicenseRequestId request_id);
    LicenseServerResponse register_machine(const LicenseMachine &machine) override;
    LicenseServerResponse validate(const std::string &license_id, const std::string &fingerprint) override;
};
} // namespace dsd::application::licensing
