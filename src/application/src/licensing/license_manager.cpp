#include "application/licensing/license_manager.hpp"
#include <algorithm>

namespace dsd::application::licensing {
LicenseManager::LicenseManager(LicenseStore &store, LicenseServer &server, const LicenseTokenVerifier &verifier,
                               std::function<LicenseTime()> clock)
    : store_(store), server_(server), verifier_(verifier), clock_(std::move(clock)) {
}

StartupAuthorization LicenseManager::authorize_startup(const LicenseMachine &machine) noexcept {
    if (attempted_)
        return authorization_;
    attempted_ = true;
    auto block = [&](LicenseBlockReason reason, LicenseDiagnostic diagnostic = LicenseDiagnostic::None) {
        authorization_ = {LicenseState::Blocked, reason, diagnostic};
        return authorization_;
    };
    try {
        if (machine.fingerprint.size() != 64 ||
            !std::all_of(machine.fingerprint.begin(), machine.fingerprint.end(),
                         [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); }))
            return block(LicenseBlockReason::IdentityFailure);
        std::optional<StoredLicense> stored;
        try {
            stored = store_.load();
        } catch (...) {
            return block(LicenseBlockReason::StorageFailure);
        }
        std::optional<LicenseClaims> local;
        if (stored) {
            try {
                // A modified metadata timestamp can never move authorization time backwards.
                const auto now = std::max(clock_(), stored->last_server_time);
                local = verifier_.verify(stored->signed_license, machine.fingerprint, now, true);
                if (local->state == LicenseState::Authorized &&
                    now < local->issued_at + std::chrono::days(local->renewal_interval_days)) {
                    authorization_ = {LicenseState::Authorized, LicenseBlockReason::None};
                    return authorization_;
                }
            } catch (const LicenseTokenError &error) {
                return block(LicenseBlockReason::InvalidLocalLicense, error.diagnostic);
            } catch (...) {
                return block(LicenseBlockReason::InvalidLocalLicense);
            }
        } else
            authorization_.state = LicenseState::Unregistered;
        LicenseServerResponse response;
        try {
            response =
                local ? server_.validate(local->license_id, machine.fingerprint) : server_.register_machine(machine);
        } catch (const LicenseProtocolError &error) {
            return block(LicenseBlockReason::InvalidServerResponse, error.diagnostic);
        } catch (const LicenseCommunicationError &) {
            return block(LicenseBlockReason::CommunicationFailure);
        } catch (...) {
            return block(LicenseBlockReason::InvalidServerResponse);
        }
        if (!response.success) {
            const auto &s = response.status;
            const auto &e = response.error;
            if (s == "revoked" || s == "expired" || s == "pending_expired" || s == "machine_mismatch" ||
                s == "invalid_registration" || e == "license_not_found")
                return block(LicenseBlockReason::ServerDenied);
            return block(LicenseBlockReason::InvalidServerResponse, LicenseDiagnostic::ServerRejection);
        }
        LicenseClaims received;
        try {
            if (!response.server_time)
                return block(LicenseBlockReason::InvalidServerResponse, LicenseDiagnostic::ResponseFields);
            received = verifier_.verify(response.signed_license, machine.fingerprint, *response.server_time);
            const auto status = received.state == LicenseState::Pending ? "pending" : "approved";
            if (received.license_id != response.license_id || (local && received.license_id != local->license_id) ||
                response.status != status || response.renewal_interval_days != received.renewal_interval_days ||
                (local && received.issued_at < local->issued_at) ||
                (local && local->state == LicenseState::Authorized && received.issued_at == local->issued_at) ||
                *response.server_time != received.issued_at ||
                (local && local->state == LicenseState::Pending && received.state == LicenseState::Pending &&
                 received.expires_at > local->expires_at))
                return block(LicenseBlockReason::InvalidServerResponse, LicenseDiagnostic::ResponseTokenMismatch);
        } catch (const LicenseTokenError &error) {
            return block(LicenseBlockReason::InvalidServerResponse, error.diagnostic);
        } catch (...) {
            return block(LicenseBlockReason::InvalidServerResponse);
        }
        try {
            store_.save({response.signed_license, received.issued_at});
        } catch (...) {
            return block(LicenseBlockReason::StorageFailure);
        }
        authorization_ = {received.state, LicenseBlockReason::None};
        return authorization_;
    } catch (...) {
        return block(LicenseBlockReason::InternalFailure);
    }
}
} // namespace dsd::application::licensing
