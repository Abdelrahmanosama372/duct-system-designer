#include "application/licensing/license_server_client.hpp"
#include "license_test_support.hpp"
#include <gtest/gtest.h>
using namespace dsd::licensing_tests;

TEST(LicenseManager, FirstRegistrationStoresPendingAuthorization) {
    Harness h;
    EXPECT_EQ(h.manager.authorization().state, LicenseState::Initializing);
    h.server.result = response("pending", "2026-12-21T12:00:00.000Z");
    EXPECT_EQ(h.manager.authorize_startup(h.machine).state, LicenseState::Pending);
    EXPECT_EQ(h.server.registrations, 1);
    EXPECT_EQ(h.server.validations, 0);
    EXPECT_EQ(h.store.saves, 1);
    EXPECT_EQ(h.store.value->last_server_time, h.now);
}

TEST(LicenseManager, ExistingServerRegistrationMayAlreadyBeApproved) {
    Harness h;
    EXPECT_EQ(h.manager.authorize_startup(h.machine).state, LicenseState::Authorized);
    EXPECT_EQ(h.server.registrations, 1);
}

TEST(LicenseManager, PendingStartupAlwaysValidatesEvenWithinTrial) {
    Harness h;
    h.local("pending", "2026-12-20T11:00:00.000Z", "2026-12-21T11:00:00.000Z");
    h.server.result = response("pending", "2026-12-21T11:00:00.000Z");
    EXPECT_EQ(h.manager.authorize_startup(h.machine).state, LicenseState::Pending);
    EXPECT_EQ(h.server.validations, 1);
    EXPECT_EQ(h.server.validated_id, "DSD-TEST-001");
}

TEST(LicenseManager, PendingTransitionsToApproved) {
    Harness h;
    h.local("pending", "2026-12-20T11:00:00.000Z", "2026-12-21T11:00:00.000Z");
    EXPECT_EQ(h.manager.authorize_startup(h.machine).state, LicenseState::Authorized);
    EXPECT_EQ(h.server.validations, 1);
    EXPECT_EQ(h.store.saves, 1);
}

TEST(LicenseManager, ExpiredPendingStillAllowsServerApproval) {
    Harness h;
    h.local("pending", "2026-12-18T12:00:00.000Z", "2026-12-19T12:00:00.000Z");
    EXPECT_EQ(h.manager.authorize_startup(h.machine).state, LicenseState::Authorized);
    EXPECT_EQ(h.server.validations, 1);
}

TEST(LicenseManager, ExpiredPendingIsBlockedAfterServerDenial) {
    Harness h;
    h.local("pending", "2026-12-18T12:00:00.000Z", "2026-12-19T12:00:00.000Z");
    h.server.result = {false, "pending_expired", "approval_required"};
    EXPECT_EQ(h.manager.authorize_startup(h.machine).reason, LicenseBlockReason::ServerDenied);
    EXPECT_EQ(h.server.validations, 1);
    EXPECT_EQ(h.store.saves, 0);
}

TEST(LicenseManager, PendingCannotStartWhenServerUnavailable) {
    Harness h;
    h.local("pending", "2026-12-20T11:00:00.000Z", "2026-12-21T11:00:00.000Z");
    h.server.unavailable = true;
    EXPECT_EQ(h.manager.authorize_startup(h.machine).reason, LicenseBlockReason::CommunicationFailure);
    EXPECT_FALSE(h.manager.authorization().allowed());
}

TEST(LicenseManager, ApprovedBeforeRenewalMakesNoHttpRequest) {
    Harness h;
    h.local("approved", "2026-12-18T12:00:00.000Z");
    h.server.unavailable = true;
    EXPECT_TRUE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.server.validations, 0);
    EXPECT_EQ(h.server.registrations, 0);
    EXPECT_EQ(h.store.saves, 0);
}

TEST(LicenseManager, RenewalIsRequiredAtExactSevenDayBoundaryIncludingPermanentLicense) {
    Harness h;
    h.local("approved", "2026-12-13T12:00:00.000Z");
    EXPECT_EQ(h.manager.authorize_startup(h.machine).state, LicenseState::Authorized);
    EXPECT_EQ(h.server.validations, 1);
    ASSERT_TRUE(h.store.value);
    EXPECT_EQ(h.store.value->last_server_time, h.now);
}

TEST(LicenseManager, RenewalNotRequiredOneMillisecondBeforeBoundary) {
    Harness h;
    h.local("approved", "2026-12-13T12:00:00.001Z");
    EXPECT_TRUE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.server.validations, 0);
}

TEST(LicenseManager, FailedRequiredRenewalHasNoOfflineGrace) {
    Harness h;
    h.local("approved", "2026-12-13T12:00:00.000Z");
    h.server.unavailable = true;
    EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.server.validations, 1);
    EXPECT_EQ(h.store.saves, 0);
}

TEST(LicenseManager, ApprovedCalendarExpirationBlocksBeforeAnyRequest) {
    Harness h;
    h.local("approved", "2026-12-18T12:00:00.000Z", "2026-12-20T12:00:00.000Z");
    EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.server.validations, 0);
    EXPECT_EQ(h.server.registrations, 0);
}

TEST(LicenseManager, EveryExplicitDenialBlocksStartup) {
    for (const auto &denial :
         {"revoked", "expired", "pending_expired", "machine_mismatch", "license_not_found", "invalid_registration"}) {
        Harness h;
        h.server.result = {false, std::string(denial) == "license_not_found" ? "" : denial, denial};
        EXPECT_EQ(h.manager.authorize_startup(h.machine).reason, LicenseBlockReason::ServerDenied);
    }
}

TEST(LicenseManager, CorruptLocalTokenDoesNotRegisterOrDeleteStoredLicense) {
    Harness h;
    h.store.value = StoredLicense{"corrupted", h.now};
    EXPECT_EQ(h.manager.authorize_startup(h.machine).reason, LicenseBlockReason::InvalidLocalLicense);
    EXPECT_EQ(h.server.registrations, 0);
    EXPECT_EQ(h.server.validations, 0);
    EXPECT_EQ(h.store.value->signed_license, "corrupted");
}

TEST(LicenseManager, WrongMachineLocalTokenCannotRegisterAgain) {
    Harness h;
    h.local("approved", "2026-12-18T12:00:00.000Z");
    h.machine.fingerprint.assign(64, 'B');
    EXPECT_EQ(h.manager.authorize_startup(h.machine).state, LicenseState::Blocked);
    EXPECT_EQ(h.server.registrations, 0);
    EXPECT_EQ(h.server.validations, 0);
}

TEST(LicenseManager, UnreadableLocalStorageBlocksInsteadOfRegistering) {
    Harness h;
    h.store.fail_load = true;
    EXPECT_EQ(h.manager.authorize_startup(h.machine).reason, LicenseBlockReason::StorageFailure);
    EXPECT_EQ(h.server.registrations, 0);
}

TEST(LicenseManager, PersistenceFailureBlocksStartup) {
    Harness h;
    h.store.fail_save = true;
    EXPECT_EQ(h.manager.authorize_startup(h.machine).reason, LicenseBlockReason::StorageFailure);
}

TEST(LicenseManager, InvalidNewSignatureBlocksRequiredRenewal) {
    Harness h;
    h.local("approved", "2026-12-13T12:00:00.000Z");
    h.server.result.signed_license.back() = 'w'; // A different canonical signature byte.
    EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.store.saves, 0);
}

TEST(LicenseManager, PendingTrialCannotBeExtendedByAnotherPendingResponse) {
    Harness h;
    h.local("pending", "2026-12-20T11:00:00.000Z", "2026-12-21T11:00:00.000Z");
    h.server.result = response("pending", "2026-12-21T12:00:00.000Z");
    EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.store.saves, 0);
}

TEST(LicenseManager, ExpiredPendingResponseCannotAuthorize) {
    Harness h;
    h.server.result = response("pending", "2026-12-20T12:00:00.000Z");
    EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
}

TEST(LicenseManager, ResponseMustAgreeWithSignedStatusIdAndServerTime) {
    for (int field = 0; field < 3; ++field) {
        Harness h;
        if (field == 0)
            h.server.result.status = "pending";
        if (field == 1)
            h.server.result.license_id = "OTHER-ID";
        if (field == 2)
            h.server.result.server_time = h.now + std::chrono::seconds(1);
        EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
        EXPECT_EQ(h.store.saves, 0);
    }
}

TEST(LicenseManager, NoAuthorizationChecksOrRequestsDuringActiveSession) {
    Harness h;
    h.local("approved", "2026-12-18T12:00:00.000Z", "2026-12-21T12:00:00.000Z");
    EXPECT_TRUE(h.manager.authorize_startup(h.machine).allowed());
    h.now += std::chrono::days(30);
    h.server.unavailable = true;
    h.store.fail_load = true;
    EXPECT_TRUE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.store.loads, 1);
    EXPECT_EQ(h.server.validations, 0);
    EXPECT_EQ(h.server.registrations, 0);
}

TEST(LicenseManager, BlockedStartupDecisionAlsoRemainsCached) {
    Harness h;
    h.server.unavailable = true;
    EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
    h.server.unavailable = false;
    EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.server.registrations, 1);
}

TEST(LicenseManager, RequiredRenewalCannotReuseTheOldSignedToken) {
    Harness h;
    h.local("approved", "2026-12-13T12:00:00.000Z");
    h.server.result.signed_license = h.store.value->signed_license;
    h.server.result.server_time = h.store.value->last_server_time;
    EXPECT_FALSE(h.manager.authorize_startup(h.machine).allowed());
    EXPECT_EQ(h.store.saves, 0);
}

TEST(LicenseManager, PreservesSafeProtocolFailureStageAndDoesNotSaveOrAuthorize) {
    Harness h;
    LicenseServerClient client(
        default_license_configuration(),
        [](std::string_view, std::string_view) { return "<html>private-response-data</html>"; },
        [] { return "request-1"; });
    LicenseManager manager(h.store, client, h.verifier, [&] { return h.now; });
    const auto result = manager.authorize_startup(h.machine);
    EXPECT_EQ(result.reason, LicenseBlockReason::InvalidServerResponse);
    EXPECT_EQ(result.diagnostic, LicenseDiagnostic::ResponseJson);
    EXPECT_FALSE(result.allowed());
    EXPECT_EQ(h.store.saves, 0);
    EXPECT_EQ(manager.authorize_startup(h.machine).diagnostic, result.diagnostic);
}

TEST(LicenseManager, PreservesSignatureFailureAndDistinguishesMetadataMismatchAndServerError) {
    {
        Harness h;
        h.server.result.signed_license.back() = 'w';
        const auto result = h.manager.authorize_startup(h.machine);
        EXPECT_EQ(result.diagnostic, LicenseDiagnostic::TokenSignature);
        EXPECT_FALSE(result.allowed());
        EXPECT_EQ(h.store.saves, 0);
    }
    {
        Harness h;
        h.server.result.status = "pending";
        const auto result = h.manager.authorize_startup(h.machine);
        EXPECT_EQ(result.diagnostic, LicenseDiagnostic::ResponseTokenMismatch);
        EXPECT_FALSE(result.allowed());
        EXPECT_EQ(h.store.saves, 0);
    }
    {
        Harness h;
        h.server.result = {false, "", "private-server-error"};
        const auto result = h.manager.authorize_startup(h.machine);
        EXPECT_EQ(result.diagnostic, LicenseDiagnostic::ServerRejection);
        EXPECT_FALSE(result.allowed());
        EXPECT_EQ(h.store.saves, 0);
    }
}
