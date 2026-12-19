#include "application/licensing/machine_identity.hpp"
#include <gtest/gtest.h>
#include <iterator>
#include <stdexcept>

using namespace dsd::application::licensing;

namespace {
MachineIdentity example() {
    return {L"01234567-89ab-cdef-0123-456789abcdef", L"11223344-5566-7788-99aa-bbccddeeff00", 0x12AB};
}
} // namespace

TEST(MachineIdentity, NormalizesMachineGuidUsingAsciiRules) {
    EXPECT_EQ(normalize_machine_guid(L" \t{01234567-89ab-cdef-0123-456789abcdef}\r\n"),
              "0123456789ABCDEF0123456789ABCDEF");
    EXPECT_EQ(normalize_machine_guid(L"0123456789ABCDEF0123456789ABCDEF"), "0123456789ABCDEF0123456789ABCDEF");
}

TEST(MachineIdentity, NormalizesSmbiosUuidUsingAsciiRules) {
    EXPECT_EQ(normalize_system_uuid(L"\v\f{11223344-5566-7788-99aa-bbccddeeff00} \t"),
              "112233445566778899AABBCCDDEEFF00");
    EXPECT_EQ(normalize_system_uuid(L"112233445566778899AABBCCDDEEFF00"), "112233445566778899AABBCCDDEEFF00");
}

TEST(MachineIdentity, RejectsInvalidGuidAndUuidIncludingSentinels) {
    const std::wstring invalid[] = {
        L"",
        L" \t\n",
        L"{}--",
        L"0123456789ABCDEF0123456789ABCDE",
        L"0123456789ABCDEF0123456789ABCDEF0",
        L"G123456789ABCDEF0123456789ABCDEF",
        L"0123456789ABCDEF 0123456789ABCDEF",
        L"00000000-0000-0000-0000-000000000000",
        L"{ffffffff-ffff-ffff-ffff-ffffffffffff}",
        L"\u00A00123456789ABCDEF0123456789ABCDEF", // Non-ASCII space is not locale-dependent whitespace.
        L"\uFF10123456789ABCDEF0123456789ABCDEF",  // Non-ASCII digit.
        std::wstring(L"0123456789ABCDEF\0"
                     L"0123456789ABCDEF",
                     33)};
    for (std::size_t i = 0; i < std::size(invalid); ++i) {
        SCOPED_TRACE(i); // Do not emit raw identifiers even on test failures.
        EXPECT_THROW(normalize_machine_guid(invalid[i]), std::invalid_argument);
        EXPECT_THROW(normalize_system_uuid(invalid[i]), std::invalid_argument);
    }
}

TEST(MachineIdentity, FormatsVolumeSerialWithEightUppercaseHexDigits) {
    EXPECT_EQ(format_system_volume_serial(1), "00000001");
    EXPECT_EQ(format_system_volume_serial(0x12AB), "000012AB");
    EXPECT_EQ(format_system_volume_serial(0x89ABCDEF), "89ABCDEF");
}

TEST(MachineIdentity, RejectsZeroAndAllFVolumeSerial) {
    EXPECT_THROW(format_system_volume_serial(0), std::invalid_argument);
    EXPECT_THROW(format_system_volume_serial(UINT32_MAX), std::invalid_argument);
}

TEST(MachineIdentity, CanonicalV1IsExactUtf8WithoutBomUsingLfAndNoTrailingNewline) {
    const auto canonical = canonical_machine_identity(example());
    EXPECT_EQ(canonical, "DSD-MACHINE-V1\n"
                         "MACHINE_GUID=0123456789ABCDEF0123456789ABCDEF\n"
                         "SYSTEM_UUID=112233445566778899AABBCCDDEEFF00\n"
                         "VOLUME_SERIAL=000012AB");
    ASSERT_FALSE(canonical.empty());
    EXPECT_NE(canonical.back(), '\n');
    EXPECT_EQ(canonical.find('\r'), std::string::npos);
    EXPECT_FALSE(canonical.starts_with("\xEF\xBB\xBF"));
    for (unsigned char byte : canonical)
        EXPECT_LT(byte, 128); // ASCII bytes are their exact UTF-8 encoding.
}

TEST(MachineIdentity, CanonicalizationIsIndependentOfInputCaseAndSeparators) {
    auto normalized = example();
    normalized.machine_guid = L"0123456789ABCDEF0123456789ABCDEF";
    normalized.system_uuid = L"112233445566778899AABBCCDDEEFF00";
    EXPECT_EQ(canonical_machine_identity(example()), canonical_machine_identity(normalized));
}

TEST(MachineIdentity, EveryFieldIsMandatoryForCanonicalization) {
    auto identity = example();
    identity.machine_guid.clear();
    EXPECT_THROW(canonical_machine_identity(identity), std::invalid_argument);
    identity = example();
    identity.system_uuid.clear();
    EXPECT_THROW(canonical_machine_identity(identity), std::invalid_argument);
    identity = example();
    identity.system_volume_serial = 0;
    EXPECT_THROW(canonical_machine_identity(identity), std::invalid_argument);
}

TEST(MachineIdentity, NormalizesMetadataWithoutChangingCaseOrUnicode) {
    EXPECT_EQ(normalize_windows_username(L" \tUs\u00E9r \r\n"), L"Us\u00E9r");
    EXPECT_EQ(normalize_computer_name(L" \vDSD-Workstation\f "), L"DSD-Workstation");
    EXPECT_EQ(normalize_windows_username(L"\u0645\u062D\u0645\u062F"), L"\u0645\u062D\u0645\u062F");
}

TEST(MachineIdentity, RejectsEmptyWhitespaceAndEmbeddedNulMetadata) {
    const std::wstring invalid[] = {L"", L" \t\r\n\v\f", std::wstring(L"a\0b", 3)};
    for (std::size_t i = 0; i < std::size(invalid); ++i) {
        SCOPED_TRACE(i);
        EXPECT_THROW(normalize_windows_username(invalid[i]), std::invalid_argument);
        EXPECT_THROW(normalize_computer_name(invalid[i]), std::invalid_argument);
    }
}

TEST(MachineIdentity, MetadataCannotChangeCanonicalIdentity) {
    const auto canonical = canonical_machine_identity(example());
    auto identity = example();
    identity.windows_username = L"First User";
    EXPECT_EQ(canonical_machine_identity(identity), canonical);
    identity.computer_name = L"FIRST-COMPUTER";
    EXPECT_EQ(canonical_machine_identity(identity), canonical);
    identity.windows_username = L"Different \u00E9 User";
    identity.computer_name = L"OTHER-COMPUTER";
    EXPECT_EQ(canonical_machine_identity(identity), canonical);
}
