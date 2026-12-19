#include "windows/machine_identity_provider.hpp"
#include <gtest/gtest.h>
#include <stdexcept>

using namespace dsd::application::licensing;

namespace {
MachineIdentity example() {
    return {L"01234567-89ab-cdef-0123-456789abcdef", L"11223344-5566-7788-99aa-bbccddeeff00", 0x12AB};
}
} // namespace

TEST(MachineFingerprint, MatchesIndependentSha256KnownAnswerAndUppercaseFormat) {
    const auto fingerprint = dsd::windows::generate_machine_fingerprint(example());
    EXPECT_EQ(fingerprint.version, 1u);
    EXPECT_EQ(fingerprint.value, "C3B57C7534F8B89325350770A3ABFAC430018FE05D3321FDEF843EBCBABB4E6E");
    ASSERT_EQ(fingerprint.value.size(), 64u);
    for (char c : fingerprint.value)
        EXPECT_TRUE((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'));
}

TEST(MachineFingerprint, IsDeterministicForIdenticalAndEquivalentInputs) {
    const auto first = dsd::windows::generate_machine_fingerprint(example());
    EXPECT_EQ(first.value, dsd::windows::generate_machine_fingerprint(example()).value);
    auto normalized = example();
    normalized.machine_guid = L"0123456789ABCDEF0123456789ABCDEF";
    normalized.system_uuid = L"112233445566778899AABBCCDDEEFF00";
    EXPECT_EQ(first.value, dsd::windows::generate_machine_fingerprint(normalized).value);
}

TEST(MachineFingerprint, ChangesWhenAnySingleIdentifierChanges) {
    const auto baseline = dsd::windows::generate_machine_fingerprint(example()).value;
    for (int field = 0; field < 3; ++field) {
        auto changed = example();
        if (field == 0)
            changed.machine_guid[0] = L'1';
        if (field == 1)
            changed.system_uuid[0] = L'2';
        if (field == 2)
            ++changed.system_volume_serial;
        EXPECT_NE(baseline, dsd::windows::generate_machine_fingerprint(changed).value);
    }
}

TEST(MachineFingerprint, RejectsEveryInvalidMandatoryFieldBeforeHashing) {
    for (int field = 0; field < 3; ++field) {
        auto invalid = example();
        if (field == 0)
            invalid.machine_guid = L"FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF";
        if (field == 1)
            invalid.system_uuid = L"00000000000000000000000000000000";
        if (field == 2)
            invalid.system_volume_serial = UINT32_MAX;
        EXPECT_THROW(dsd::windows::generate_machine_fingerprint(invalid), std::invalid_argument);
    }
}

TEST(MachineFingerprint, UsernameAndComputerNameDoNotAffectFingerprint) {
    const auto baseline = dsd::windows::generate_machine_fingerprint(example()).value;
    auto identity = example();
    identity.windows_username = L"First User";
    EXPECT_EQ(dsd::windows::generate_machine_fingerprint(identity).value, baseline);
    identity.computer_name = L"FIRST-COMPUTER";
    EXPECT_EQ(dsd::windows::generate_machine_fingerprint(identity).value, baseline);
    identity.windows_username = L"Different \u00E9 User";
    identity.computer_name = L"OTHER-COMPUTER";
    EXPECT_EQ(dsd::windows::generate_machine_fingerprint(identity).value, baseline);
}
