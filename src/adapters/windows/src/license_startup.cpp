#include "application/licensing/license_server_client.hpp"
#include "license_windows_detail.hpp"
#include "windows/license_services.hpp"
#include "windows/machine_identity_provider.hpp"

namespace dsd::windows {
application::licensing::StartupAuthorization authorize_dsd_startup() noexcept {
    using namespace application::licensing;
    LicenseMachine machine;
    try {
        const auto identity = collect_machine_identity();
        machine = {generate_machine_fingerprint(identity).value, detail::utf8(identity.windows_username),
                   detail::utf8(identity.computer_name)};
    } catch (...) {
        return {LicenseState::Blocked, LicenseBlockReason::IdentityFailure};
    }
    try {
        const auto configuration = default_license_configuration();
        LicenseTokenVerifier verifier(configuration, make_license_signature_verifier(configuration.public_key_pem));
        WindowsLicenseStore store;
        LicenseServerClient server(configuration, post_license_json, new_license_request_id);
        LicenseManager manager(store, server, verifier);
        return manager.authorize_startup(machine);
    } catch (...) {
        return {LicenseState::Blocked, LicenseBlockReason::InternalFailure};
    }
}
} // namespace dsd::windows
