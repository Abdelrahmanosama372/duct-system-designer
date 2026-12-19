#pragma once

#include "application/licensing/machine_fingerprint.hpp"
#include "application/licensing/machine_identity.hpp"

namespace dsd::windows {
// Ordinary user, local Windows APIs only. No ObjectARX or UI dependencies.
// Also collects normalized username and computer-name metadata; never log these.
// Throws std::runtime_error on OS failure, std::invalid_argument on invalid identity.
// Collection is synchronous; WMI runs in a private MTA thread. Call after normal
// host initialization, never from DllMain/loader-lock callbacks. Prefer a caller
// background task: WMI connection can take up to 2 minutes plus query timeouts.
application::licensing::MachineIdentity collect_machine_identity();

// Uses Windows CNG SHA-256; accepts synthetic inputs for hardware-independent tests.
application::licensing::MachineFingerprint
generate_machine_fingerprint(const application::licensing::MachineIdentity &identity);
application::licensing::MachineFingerprint collect_machine_fingerprint();
} // namespace dsd::windows
