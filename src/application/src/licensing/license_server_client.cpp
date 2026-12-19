#include "application/licensing/license_server_client.hpp"
#include "application/licensing/detail/json.hpp"

namespace dsd::application::licensing {
LicenseServerClient::LicenseServerClient(LicenseConfiguration configuration, LicenseHttpPost post,
                                         LicenseRequestId request_id)
    : configuration_(std::move(configuration)), post_(std::move(post)), request_id_(std::move(request_id)) {
    if (!post_ || !request_id_)
        throw std::invalid_argument("Missing license HTTP transport or request ID source.");
}

LicenseServerResponse LicenseServerClient::register_machine(const LicenseMachine &machine) {
    return request("register", "", machine);
}

LicenseServerResponse LicenseServerClient::validate(const std::string &license_id, const std::string &fingerprint) {
    return request("validate", license_id, {fingerprint, "", ""});
}

LicenseServerResponse LicenseServerClient::request(std::string action, std::string license_id,
                                                   const LicenseMachine &machine) {
    const auto id = request_id_();
    if (id.empty())
        throw LicenseProtocolError("Missing licensing request ID.");
    nlohmann::json body{{"protocol_version", 1},
                        {"action", action},
                        {"request_id", id},
                        {"machine_fingerprint", machine.fingerprint},
                        {"application_version", configuration_.application_version}};
    if (action == "register") {
        body["windows_username"] = machine.windows_username;
        body["computer_name"] = machine.computer_name;
    } else
        body["license_id"] = license_id;
    const auto response_text = post_(configuration_.server_url, body.dump());
    auto diagnostic = LicenseDiagnostic::ResponseJson;
    try {
        if (response_text.size() > 65536)
            throw std::invalid_argument("Oversized license response.");
        const auto response = detail::parse_json(response_text);
        diagnostic = LicenseDiagnostic::ResponseFields;
        if (!response.at("success").is_boolean())
            throw std::invalid_argument("Invalid success field.");
        LicenseServerResponse result;
        result.success = response.at("success").get<bool>();
        // Some doPost failures omit request_id. They can only block, never authorize.
        if (result.success || response.contains("request_id")) {
            diagnostic = LicenseDiagnostic::ResponseRequestId;
            if (!response.at("request_id").is_string() || response.at("request_id").get<std::string>() != id)
                throw std::invalid_argument("License request ID mismatch.");
        }
        diagnostic = LicenseDiagnostic::ResponseFields;
        if (response.contains("status"))
            result.status = detail::string_field(response, "status");
        if (!result.success) {
            result.error = detail::string_field(response, "error");
            return result; // Denials need no token, license_id, or server_time.
        }
        diagnostic = LicenseDiagnostic::ResponseStatus;
        if (result.status != "pending" && result.status != "approved")
            throw std::invalid_argument("Invalid server authorization status.");
        diagnostic = LicenseDiagnostic::ResponseFields;
        result.license_id = detail::string_field(response, "license_id", 128);
        result.signed_license = detail::string_field(response, "signed_license", 16384);
        result.server_time = parse_license_time(detail::string_field(response, "server_time"));
        diagnostic = LicenseDiagnostic::ResponseRenewalInterval;
        result.renewal_interval_days = detail::integer_field(response, "renewal_interval_days");
        if (result.renewal_interval_days != 7)
            throw std::invalid_argument("Invalid renewal interval.");
        return result;
    } catch (...) {
        throw LicenseProtocolError("Malformed or mismatched licensing server response.", diagnostic);
    }
}
} // namespace dsd::application::licensing
