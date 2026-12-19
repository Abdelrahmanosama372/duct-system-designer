#include "windows/license_services.hpp"
#include <cstdlib>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace dsd::application::licensing;

TEST(LicenseServerLive, PingActualConfiguredDeployment) {
    const auto id = dsd::windows::new_license_request_id();
    const auto request = nlohmann::json{{"protocol_version", 1}, {"action", "ping"}, {"request_id", id}}.dump();
    const auto response =
        nlohmann::json::parse(dsd::windows::post_license_json(default_license_configuration().server_url, request));
    EXPECT_EQ(response.at("success"), true);
    EXPECT_EQ(response.at("status"), "online");
    EXPECT_EQ(response.at("protocol_version"), 1);
    EXPECT_EQ(response.at("request_id"), id);
    EXPECT_NO_THROW(parse_license_time(response.at("server_time").get<std::string>()));
}

TEST(LicenseServerLive, ActualMachineStartupRegistrationOrValidation) {
    // WARNING: opt-in creates/reuses a pending record for THIS Windows machine,
    // persists its real signed token, and consumes the same original 24-hour trial.
    const auto enabled = std::getenv("DSD_RUN_LIVE_LICENSE_REGISTRATION");
    if (!enabled || std::string_view(enabled) != "1")
        GTEST_SKIP() << "Set DSD_RUN_LIVE_LICENSE_REGISTRATION=1 to authorize actual-machine registration/validation.";
    EXPECT_TRUE(dsd::windows::authorize_dsd_startup().allowed());
}
