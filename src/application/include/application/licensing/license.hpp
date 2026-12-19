#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace dsd::application::licensing {
using LicenseTime = std::chrono::sys_time<std::chrono::milliseconds>;
LicenseTime parse_license_time(std::string_view text);
LicenseTime license_now();

enum class LicenseState { Initializing, Unregistered, Pending, Authorized, Blocked };
enum class LicenseBlockReason {
    None,
    IdentityFailure,
    InvalidLocalLicense,
    StorageFailure,
    CommunicationFailure,
    ServerDenied,
    InvalidServerResponse,
    Expired,
    InternalFailure
};

// Fixed diagnostic categories only: never include response bodies or identifiers.
enum class LicenseDiagnostic {
    None,
    ResponseJson,
    ResponseFields,
    ResponseRequestId,
    ResponseStatus,
    ResponseRenewalInterval,
    ServerRejection,
    TokenStructure,
    TokenHeader,
    TokenSignature,
    TokenClaims,
    TokenTimestamps,
    ResponseTokenMismatch
};

struct StartupAuthorization {
    LicenseState state = LicenseState::Initializing;
    LicenseBlockReason reason = LicenseBlockReason::None;
    LicenseDiagnostic diagnostic = LicenseDiagnostic::None;

    bool allowed() const {
        return state == LicenseState::Pending || state == LicenseState::Authorized;
    }
};

struct LicenseConfiguration {
    std::string server_url;
    std::string public_key_pem;
    std::string application_version;
    std::string issuer;
    std::string audience;
    std::string key_id;
};

// One build-time configuration location. No signing key or device secret.
LicenseConfiguration default_license_configuration();

struct LicenseMachine {
    std::string fingerprint;
    std::string windows_username; // UTF-8 informational metadata, excluded from fingerprint.
    std::string computer_name;
};

struct LicenseClaims {
    std::string license_id;
    LicenseState state;
    LicenseTime issued_at;
    std::optional<LicenseTime> expires_at;
    int renewal_interval_days;
};

struct StoredLicense {
    std::string signed_license;
    LicenseTime last_server_time;
};

struct LicenseServerResponse {
    bool success = false;
    std::string status;
    std::string error;
    std::string license_id;
    std::string signed_license;
    std::optional<LicenseTime> server_time;
    int renewal_interval_days = 0;
};

class LicenseStore {
public:
    virtual ~LicenseStore() = default;
    // nullopt means genuinely absent. Corrupt/unreadable storage must throw.
    virtual std::optional<StoredLicense> load() = 0;
    virtual void save(const StoredLicense &license) = 0;
};

class LicenseServer {
public:
    virtual ~LicenseServer() = default;
    virtual LicenseServerResponse register_machine(const LicenseMachine &machine) = 0;
    virtual LicenseServerResponse validate(const std::string &license_id, const std::string &fingerprint) = 0;
};

class LicenseCommunicationError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class LicenseProtocolError : public std::runtime_error {
public:
    LicenseDiagnostic diagnostic = LicenseDiagnostic::None;

    using std::runtime_error::runtime_error;

    LicenseProtocolError(const char *message, LicenseDiagnostic detail)
        : std::runtime_error(message), diagnostic(detail) {
    }
};

class LicenseTokenError : public std::invalid_argument {
public:
    LicenseDiagnostic diagnostic;

    explicit LicenseTokenError(LicenseDiagnostic detail)
        : std::invalid_argument("License token signature, structure, or claims are invalid."), diagnostic(detail) {
    }
};
} // namespace dsd::application::licensing
