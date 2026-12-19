#include "license_test_support.hpp"
#include <gtest/gtest.h>
using namespace dsd::licensing_tests;

TEST(LicenseToken, AcceptsPermanentApprovedTokenAndSignedPendingStatus) {
    Harness h;
    const auto approved = h.verifier.verify(token(payload()), fingerprint, h.now);
    EXPECT_EQ(approved.state, LicenseState::Authorized);
    EXPECT_FALSE(approved.expires_at);
    const auto pending = h.verifier.verify(
        token(payload("pending", "2026-12-20T12:00:00.000Z", "2026-12-21T12:00:00.000Z")), fingerprint, h.now);
    EXPECT_EQ(pending.state, LicenseState::Pending);
}

TEST(LicenseToken, RejectsInvalidSignatureBeforeDecodingPayload) {
    bool called = false;
    LicenseTokenVerifier verifier(default_license_configuration(),
                                  [&](std::string_view, std::span<const std::uint8_t>) {
                                      called = true;
                                      return false;
                                  });
    const auto bad_payload = base64url(R"({"alg":"RS256","typ":"JWT","kid":"dsd-key-001"})") + ".!!!!.Qg";
    EXPECT_THROW(verifier.verify(bad_payload, fingerprint, license_now()), std::invalid_argument);
    EXPECT_TRUE(called);
}

TEST(LicenseToken, RejectsWrongMachineIssuerAudienceSchemaTypeIntervalAndUnsignedStatus) {
    Harness h;
    for (const auto &field : {"machine_fingerprint", "issuer", "audience", "schema_version", "license_type",
                              "renewal_interval_days", "registration_status"}) {
        auto p = payload();
        if (std::string(field) == "schema_version")
            p[field] = 1;
        else if (std::string(field) == "renewal_interval_days")
            p[field] = 8;
        else
            p[field] = "wrong";
        EXPECT_THROW(h.verifier.verify(token(p), fingerprint, h.now), std::invalid_argument);
    }
    auto p = payload();
    p.erase("registration_status");
    EXPECT_THROW(h.verifier.verify(token(p), fingerprint, h.now), std::invalid_argument);
}

TEST(LicenseToken, ChecksHeaderAlgorithmTypeKeyIdAndUnsupportedExtensions) {
    Harness h;
    for (const auto &field : {"alg", "typ", "kid", "crit"}) {
        nlohmann::json header{{"alg", "RS256"}, {"typ", "JWT"}, {"kid", "dsd-key-001"}};
        header[field] = "wrong";
        auto text = base64url(header.dump()) + "." + base64url(payload().dump()) + ".Qg";
        EXPECT_THROW(h.verifier.verify(text, fingerprint, h.now), std::invalid_argument);
    }
}

TEST(LicenseToken, ChecksExpirationIssuedAtAndPendingLifetime) {
    Harness h;
    EXPECT_THROW(h.verifier.verify(token(payload("approved", "2026-12-18T12:00:00.000Z", "2026-12-20T12:00:00.000Z")),
                                   fingerprint, h.now),
                 std::invalid_argument);
    EXPECT_THROW(h.verifier.verify(token(payload("approved", "2026-12-21T12:00:00.000Z")), fingerprint, h.now),
                 std::invalid_argument);
    EXPECT_THROW(h.verifier.verify(token(payload("pending")), fingerprint, h.now), std::invalid_argument);
    EXPECT_THROW(h.verifier.verify(token(payload("pending", "2026-12-20T12:00:00.000Z", "2026-12-22T12:00:00.000Z")),
                                   fingerprint, h.now),
                 std::invalid_argument);
}

TEST(LicenseToken, OnlyPendingExpirationCanBeDeferredForLocalValidation) {
    Harness h;
    const auto pending = token(payload("pending", "2026-12-18T12:00:00.000Z", "2026-12-19T12:00:00.000Z"));
    EXPECT_THROW(h.verifier.verify(pending, fingerprint, h.now), std::invalid_argument);
    EXPECT_EQ(h.verifier.verify(pending, fingerprint, h.now, true).state, LicenseState::Pending);
    const auto approved = token(payload("approved", "2026-12-18T12:00:00.000Z", "2026-12-19T12:00:00.000Z"));
    EXPECT_THROW(h.verifier.verify(approved, fingerprint, h.now, true), std::invalid_argument);
}

TEST(LicenseToken, RejectsMalformedStructurePaddingNoncanonicalEncodingAndDuplicateFields) {
    Harness h;
    for (const auto &text : {"", "a.b", "a.b.c.d", "=.e30.Qg", "e30=.e30.Qg", "e30.e30.Qh", "e30.!.Qg"})
        EXPECT_THROW(h.verifier.verify(text, fingerprint, h.now), std::invalid_argument);
    const auto duplicate_header = base64url(R"({"alg":"RS256","alg":"RS256","typ":"JWT","kid":"dsd-key-001"})");
    EXPECT_THROW(h.verifier.verify(duplicate_header + "." + base64url(payload().dump()) + ".Qg", fingerprint, h.now),
                 std::invalid_argument);
    auto text = payload().dump();
    text.insert(1, "\"schema_version\":2,");
    EXPECT_THROW(h.verifier.verify(base64url(R"({"alg":"RS256","typ":"JWT","kid":"dsd-key-001"})") + "." +
                                       base64url(text) + ".Qg",
                                   fingerprint, h.now),
                 std::invalid_argument);
}

TEST(LicenseTime, ParsesExactServerUtcFormatIncludingMilliseconds) {
    const auto first = parse_license_time("2026-12-20T12:00:00.000Z");
    EXPECT_EQ(parse_license_time("2026-12-20T12:00:00.001Z") - first, std::chrono::milliseconds(1));
    EXPECT_EQ(parse_license_time("2026-12-21T12:00:00.000Z") - first, std::chrono::hours(24));
    EXPECT_NO_THROW(parse_license_time("2024-02-29T23:59:59.999Z"));
}

TEST(LicenseTime, RejectsMalformedOrImpossibleTimestamps) {
    for (const auto &text :
         {"2026-02-29T12:00:00.000Z", "2026-12-20T24:00:00.000Z", "2026-12-20T12:00:60.000Z", "2026-12-20T12:00:00Z",
          "2026-12-20T12:00:00.000+00:00", "2026-13-20T12:00:00.000Z", "2026-12-20T12:00:00.00xZ"})
        EXPECT_THROW(parse_license_time(text), std::invalid_argument);
}

TEST(LicenseToken, ReportsSafeValidationStageWithoutTokenContents) {
    Harness h;
    auto wrong_claims = payload();
    wrong_claims["issuer"] = "private-token-data";
    const auto wrong_header = base64url(R"({"alg":"RS256","typ":"JWT","kid":"private-token-data"})") + "." +
                              base64url(payload().dump()) + ".Qg";
    auto wrong_signature = token(payload());
    wrong_signature.back() = 'w';
    const std::vector<std::pair<std::string, LicenseDiagnostic>> cases{
        {"private-token-data", LicenseDiagnostic::TokenStructure},
        {wrong_header, LicenseDiagnostic::TokenHeader},
        {wrong_signature, LicenseDiagnostic::TokenSignature},
        {token(wrong_claims), LicenseDiagnostic::TokenClaims},
        {token(payload("approved", "2026-12-21T12:00:00.000Z")), LicenseDiagnostic::TokenTimestamps}};
    for (const auto &[text, expected] : cases) {
        try {
            (void)h.verifier.verify(text, fingerprint, h.now);
            FAIL() << "Invalid token was accepted";
        } catch (const LicenseTokenError &error) {
            EXPECT_EQ(error.diagnostic, expected);
            EXPECT_EQ(std::string(error.what()).find("private-token-data"), std::string::npos);
        }
    }
}
