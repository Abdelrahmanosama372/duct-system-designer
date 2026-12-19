#include "windows/machine_identity_provider.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
// Windows types must precede the dependent SDK headers.
#include <windows.h>

#include <gtest/gtest.h>
#include <objbase.h>

// Opt-in integration test: requires real local Windows identifiers. Never print them.
TEST(MachineIdentityIntegration, CollectsAndHashesFromAnExistingStaApartment) {
    const auto status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ASSERT_TRUE(SUCCEEDED(status));

    struct ApartmentCleanup {
        ~ApartmentCleanup() {
            CoUninitialize();
        }
    } cleanup;

    const auto identity = dsd::windows::collect_machine_identity();
    EXPECT_FALSE(identity.windows_username.empty());
    EXPECT_FALSE(identity.computer_name.empty());
    const auto fingerprint = dsd::windows::generate_machine_fingerprint(identity);
    EXPECT_EQ(fingerprint.value.size(), 64u);
    EXPECT_EQ(fingerprint.version, 1u);
    // Collection must not change or uninitialize the caller's apartment.
    const auto still_sta = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    EXPECT_EQ(still_sta, S_FALSE);
    if (SUCCEEDED(still_sta))
        CoUninitialize();
}
