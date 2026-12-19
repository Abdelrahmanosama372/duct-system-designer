#pragma once
#include "application/licensing/license_manager.hpp"
#include <nlohmann/json.hpp>

namespace dsd::licensing_tests {
using namespace application::licensing;
inline const std::string fingerprint(64, 'A');

inline std::string base64url(std::string_view input) {
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string result;
    unsigned accumulator = 0, bits = 0;
    for (unsigned char c : input) {
        accumulator = (accumulator << 8) | c;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            result += alphabet[(accumulator >> bits) & 63];
        }
        accumulator &= (1u << bits) - 1;
    }
    if (bits)
        result += alphabet[(accumulator << (6 - bits)) & 63];
    return result;
}

inline nlohmann::json payload(std::string status = "approved", std::string issued = "2026-12-20T12:00:00.000Z",
                              nlohmann::json expires = nullptr) {
    return {{"schema_version", 2},
            {"license_id", "DSD-TEST-001"},
            {"license_type", "private"},
            {"registration_status", status},
            {"machine_fingerprint", fingerprint},
            {"issued_at", issued},
            {"expires_at", expires},
            {"renewal_interval_days", 7},
            {"issuer", "DSD-Licensing"},
            {"audience", "DSD"}};
}

// Portable policy tests use an explicit signature test double. Real RSA verification
// is separately tested on Windows against signed fixtures and the CNG implementation.
inline std::string token(const nlohmann::json &claims) {
    return base64url(R"({"alg":"RS256","typ":"JWT","kid":"dsd-key-001"})") + "." + base64url(claims.dump()) + ".Qg";
}

inline LicenseServerResponse response(std::string status = "approved", nlohmann::json expires = nullptr) {
    return {true,
            status,
            "",
            "DSD-TEST-001",
            token(payload(status, "2026-12-20T12:00:00.000Z", expires)),
            parse_license_time("2026-12-20T12:00:00.000Z"),
            7};
}

inline Rs256SignatureVerifier signature_double() {
    return [](std::string_view, std::span<const std::uint8_t> signature) {
        return signature.size() == 1 && signature[0] == 0x42;
    };
}

struct MemoryStore : LicenseStore {
    std::optional<StoredLicense> value;
    int loads = 0, saves = 0;
    bool fail_load = false, fail_save = false;

    std::optional<StoredLicense> load() override {
        ++loads;
        if (fail_load)
            throw std::runtime_error("Injected unreadable store");
        return value;
    }

    void save(const StoredLicense &license) override {
        ++saves;
        if (fail_save)
            throw std::runtime_error("Injected failed write");
        value = license;
    }
};

struct Server : LicenseServer {
    LicenseServerResponse result = response();
    int registrations = 0, validations = 0;
    bool unavailable = false;
    std::string validated_id;

    LicenseServerResponse perform() {
        if (unavailable)
            throw LicenseCommunicationError("Injected unavailable server");
        return result;
    }

    LicenseServerResponse register_machine(const LicenseMachine &) override {
        ++registrations;
        return perform();
    }

    LicenseServerResponse validate(const std::string &id, const std::string &) override {
        ++validations;
        validated_id = id;
        return perform();
    }
};

struct Harness {
    MemoryStore store;
    Server server;
    LicenseTime now = parse_license_time("2026-12-20T12:00:00.000Z");
    LicenseTokenVerifier verifier{default_license_configuration(), signature_double()};
    LicenseManager manager{store, server, verifier, [this] { return now; }};
    LicenseMachine machine{fingerprint, "TEST_USER", "TEST_COMPUTER"};

    void local(std::string status, std::string issued, nlohmann::json expires = nullptr) {
        store.value = StoredLicense{token(payload(status, issued, expires)), parse_license_time(issued)};
    }
};
} // namespace dsd::licensing_tests
