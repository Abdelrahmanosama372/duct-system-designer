#include "application/licensing/license.hpp"

#ifndef DSD_LICENSE_SERVER_URL
#error "Configure DSD_LICENSE_SERVER_URL through the application CMake configuration."
#endif

namespace dsd::application::licensing {
LicenseConfiguration default_license_configuration() {
    return {DSD_LICENSE_SERVER_URL,
            R"PEM(-----BEGIN PUBLIC KEY-----
MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAwhylO9td8lu+tdWaQ3wQ
comHrzz08xxge6tsMVA2VYA23KhcfZwpDR5ULQ6jCkX7XGz8NMYPfAFgS/uD2Hl0
YwYqbzG4RKbfTa62ZGyyyEAidwDfFePajoOL1L50G7o6Y1kNr5mCkr82+ZxegwYq
sUbCr5ZR4rHjd1VhEpBeh7Ciw+Nx0MbW3EQim5sbbqbo/uj4pboQajNJeyIPVEBS
2t0Dn98oyqBZFfkJvataGZyXx1QIThJdcbVT5HJbYQH+O85NgmOUMZpUljJsmU/d
JFD6KrzZQFVAbt8WCvpZtVFJ/x01sr/TJkEbDgvEsVaEZMj/vaAQ/3ncpNYOhrP3
wQIDAQAB
-----END PUBLIC KEY-----
)PEM", "0.15.0", "DSD-Licensing", "DSD", "dsd-key-001"};
}
} // namespace dsd::application::licensing
