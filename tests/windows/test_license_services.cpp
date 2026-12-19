#include "windows/license_services.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <nlohmann/json.hpp>

using namespace dsd::application::licensing;

namespace {
std::string read(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        throw std::runtime_error("Cannot read licensing test fixture.");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

struct TemporaryDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() / dsd::windows::new_license_request_id();

    TemporaryDirectory() {
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
} // namespace

TEST(LicenseCng, ValidatesRealRs256FixturesAndPermanentPendingClaims) {
    const auto root = std::filesystem::path(DSD_LICENSE_FIXTURE_DIR);
    const auto tokens = nlohmann::json::parse(read(root / "rs256_tokens.json"));
    LicenseTokenVerifier verifier(default_license_configuration(),
                                  dsd::windows::make_license_signature_verifier(read(root / "rs256_public_key.pem")));
    const auto now = parse_license_time("2026-12-20T12:00:00.000Z");
    EXPECT_EQ(verifier.verify(tokens.at("permanent").get<std::string>(), std::string(64, 'A'), now).state,
              LicenseState::Authorized);
    EXPECT_EQ(verifier.verify(tokens.at("pending").get<std::string>(), std::string(64, 'A'), now).state,
              LicenseState::Pending);
    for (const auto &name : {"wrong_machine", "wrong_issuer", "wrong_audience", "expired", "old_schema"})
        EXPECT_THROW(verifier.verify(tokens.at(name).get<std::string>(), std::string(64, 'A'), now),
                     std::invalid_argument);
    auto altered = tokens.at("permanent").get<std::string>();
    const auto signature = altered.rfind('.') + 1;
    altered[signature] = altered[signature] == 'A' ? 'B' : 'A';
    EXPECT_THROW(verifier.verify(altered, std::string(64, 'A'), now), std::invalid_argument);
}

TEST(LicenseCng, ProductionKeyImportsAndDoesNotTrustAnotherSigningKey) {
    const auto config = default_license_configuration();
    const auto tokens =
        nlohmann::json::parse(read(std::filesystem::path(DSD_LICENSE_FIXTURE_DIR) / "rs256_tokens.json"));
    LicenseTokenVerifier verifier(config, dsd::windows::make_license_signature_verifier(config.public_key_pem));
    EXPECT_THROW(verifier.verify(tokens.at("permanent").get<std::string>(), std::string(64, 'A'),
                                 parse_license_time("2026-12-20T12:00:00.000Z")),
                 std::invalid_argument);
}

TEST(LicenseStoreWindows, MissingFileDiffersFromCorruptionAndReplacementIsComplete) {
    TemporaryDirectory directory;
    const auto path = directory.path / "nested" / "license.json";
    dsd::windows::WindowsLicenseStore store(path);
    EXPECT_FALSE(store.load());
    const auto time = parse_license_time("2026-12-20T12:00:00.000Z");
    store.save({"first-signed-token", time});
    ASSERT_TRUE(store.load());
    EXPECT_EQ(store.load()->signed_license, "first-signed-token");
    store.save({"replacement-token", time + std::chrono::hours(1)});
    EXPECT_EQ(store.load()->signed_license, "replacement-token");
    EXPECT_EQ(store.load()->last_server_time, time + std::chrono::hours(1));
    std::ofstream(path, std::ios::trunc) << "{corrupt";
    EXPECT_THROW(store.load(), std::runtime_error);
    EXPECT_TRUE(std::filesystem::exists(path));
}

TEST(LicenseStoreWindows, FailedAtomicReplacementPreservesOldLicenseAndRemovesTemporaryFile) {
    TemporaryDirectory directory;
    const auto path = directory.path / "license.json";
    dsd::windows::WindowsLicenseStore store(path);
    const auto time = parse_license_time("2026-12-20T12:00:00.000Z");
    store.save({"original-token", time});

    struct HeldFile {
        HANDLE value;

        ~HeldFile() {
            if (value != INVALID_HANDLE_VALUE)
                CloseHandle(value);
        }
    } held{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                       nullptr)};

    ASSERT_NE(held.value, INVALID_HANDLE_VALUE);
    EXPECT_THROW(store.save({"replacement-token", time}), std::runtime_error);
    EXPECT_EQ(store.load()->signed_license, "original-token");
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(directory.path), std::filesystem::directory_iterator()),
              1);
}
