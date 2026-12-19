#include "application/licensing/license_server_client.hpp"
#include "license_test_support.hpp"
#include <gtest/gtest.h>
using namespace dsd::licensing_tests;

namespace {
std::string success() {
    return nlohmann::json{{"success", true},
                          {"status", "pending"},
                          {"license_id", "DSD-TEST-001"},
                          {"signed_license", "signed-token"},
                          {"server_time", "2026-12-20T12:00:00.000Z"},
                          {"renewal_interval_days", 7},
                          {"request_id", "request-1"}}
        .dump();
}
} // namespace

TEST(LicenseServerClient, RegistrationUsesActualFieldsVersionAndUtf8Metadata) {
    nlohmann::json sent;
    std::string endpoint;
    LicenseServerClient client(
        default_license_configuration(),
        [&](std::string_view url, std::string_view body) {
            endpoint = url;
            sent = nlohmann::json::parse(body);
            return success();
        },
        [] { return "request-1"; });
    EXPECT_TRUE(client.register_machine({fingerprint, "Us\xC3\xA9r", "TEST_COMPUTER"}).success);
    EXPECT_EQ(sent["protocol_version"], 1);
    EXPECT_EQ(sent["application_version"], "0.15.0");
    EXPECT_EQ(sent["action"], "register");
    EXPECT_EQ(sent["windows_username"], "Us\xC3\xA9r");
    EXPECT_EQ(sent["computer_name"], "TEST_COMPUTER");
    EXPECT_EQ(sent["machine_fingerprint"], fingerprint);
    EXPECT_EQ(sent.size(), 7u);
    EXPECT_EQ(endpoint, default_license_configuration().server_url);
}

TEST(LicenseServerClient, ValidationOmitsInformationalMetadata) {
    nlohmann::json sent;
    LicenseServerClient client(
        default_license_configuration(),
        [&](std::string_view, std::string_view body) {
            sent = nlohmann::json::parse(body);
            return success();
        },
        [] { return "request-1"; });
    EXPECT_TRUE(client.validate("DSD-TEST-001", fingerprint).success);
    EXPECT_EQ(sent["action"], "validate");
    EXPECT_EQ(sent["license_id"], "DSD-TEST-001");
    EXPECT_FALSE(sent.contains("windows_username"));
    EXPECT_FALSE(sent.contains("computer_name"));
    EXPECT_EQ(sent.size(), 6u);
}

TEST(LicenseServerClient, ParsesErrorOnlyDenialWithoutSuccessFields) {
    LicenseServerClient client(
        default_license_configuration(),
        [](std::string_view, std::string_view) {
            return R"({"success":false,"error":"license_not_found","request_id":"request-1"})";
        },
        [] { return "request-1"; });
    const auto result = client.validate("DSD-MISSING", fingerprint);
    EXPECT_FALSE(result.success);
    EXPECT_EQ(result.error, "license_not_found");
    EXPECT_TRUE(result.status.empty());
    EXPECT_FALSE(result.server_time);
}

TEST(LicenseServerClient, ParsesStatusAndErrorDenial) {
    LicenseServerClient client(
        default_license_configuration(),
        [](std::string_view, std::string_view) {
            return R"({"success":false,"status":"machine_mismatch","error":"machine_not_authorized","request_id":"request-1"})";
        },
        [] { return "request-1"; });
    const auto result = client.validate("DSD-TEST-001", fingerprint);
    EXPECT_EQ(result.status, "machine_mismatch");
    EXPECT_EQ(result.error, "machine_not_authorized");
}

TEST(LicenseServerClient, MalformedSuccessWrongRequestIdAndDuplicateFieldsCannotAuthorize) {
    for (const auto &text : {"not-json", "{}", "[]", "{\"success\":true}", "{\"success\":true,\"success\":false}",
                             "{\"success\":false,\"error\":\"revoked\",\"request_id\":\"other\"}"}) {
        LicenseServerClient client(
            default_license_configuration(), [&](std::string_view, std::string_view) { return text; },
            [] { return "request-1"; });
        EXPECT_THROW(client.validate("DSD-TEST-001", fingerprint), LicenseProtocolError);
    }
}

TEST(LicenseServerClient, TransportFailureRemainsDistinctFromDenial) {
    LicenseServerClient client(
        default_license_configuration(),
        [](std::string_view, std::string_view) -> std::string { throw LicenseCommunicationError("Injected timeout"); },
        [] { return "request-1"; });
    EXPECT_THROW(client.validate("DSD-TEST-001", fingerprint), LicenseCommunicationError);
}

TEST(LicenseConfiguration, UsesConfiguredDeploymentAndExistingApplicationVersion) {
    const auto config = default_license_configuration();
    EXPECT_EQ(config.server_url, DSD_LICENSE_SERVER_URL);
    EXPECT_EQ(config.application_version, "0.15.0");
    EXPECT_EQ(config.issuer, "DSD-Licensing");
    EXPECT_EQ(config.audience, "DSD");
    EXPECT_EQ(config.key_id, "dsd-key-001");
}

TEST(LicenseServerClient, ReportsSafeFailureStagesWithoutResponseContent) {
    auto wrong_id = nlohmann::json::parse(success());
    wrong_id["request_id"] = "private-response-data";
    auto wrong_status = nlohmann::json::parse(success());
    wrong_status["status"] = "private-response-data";
    auto missing_token = nlohmann::json::parse(success());
    missing_token.erase("signed_license");
    auto wrong_interval = nlohmann::json::parse(success());
    wrong_interval["renewal_interval_days"] = 8;
    const std::vector<std::pair<std::string, LicenseDiagnostic>> cases{
        {"<html>private-response-data</html>", LicenseDiagnostic::ResponseJson},
        {"{}", LicenseDiagnostic::ResponseFields},
        {wrong_id.dump(), LicenseDiagnostic::ResponseRequestId},
        {wrong_status.dump(), LicenseDiagnostic::ResponseStatus},
        {missing_token.dump(), LicenseDiagnostic::ResponseFields},
        {wrong_interval.dump(), LicenseDiagnostic::ResponseRenewalInterval}};
    for (const auto &[body, expected] : cases) {
        LicenseServerClient client(
            default_license_configuration(), [&](std::string_view, std::string_view) { return body; },
            [] { return "request-1"; });
        try {
            (void)client.validate("DSD-TEST-001", fingerprint);
            FAIL() << "Invalid response was accepted";
        } catch (const LicenseProtocolError &error) {
            EXPECT_EQ(error.diagnostic, expected);
            EXPECT_EQ(std::string(error.what()).find("private-response-data"), std::string::npos);
        }
    }
}
