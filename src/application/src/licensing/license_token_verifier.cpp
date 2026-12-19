#include "application/licensing/license_token_verifier.hpp"
#include "application/licensing/detail/json.hpp"
#include <algorithm>
#include <vector>

namespace dsd::application::licensing {
namespace {
std::vector<std::uint8_t> decode_base64url(std::string_view text) {
    if (text.empty() || text.size() % 4 == 1)
        throw std::invalid_argument("Invalid JWS base64url length.");
    std::vector<std::uint8_t> result;
    unsigned accumulator = 0, bits = 0;
    for (char c : text) {
        unsigned value;
        if (c >= 'A' && c <= 'Z')
            value = c - 'A';
        else if (c >= 'a' && c <= 'z')
            value = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            value = c - '0' + 52;
        else if (c == '-')
            value = 62;
        else if (c == '_')
            value = 63;
        else
            throw std::invalid_argument("Invalid JWS base64url character.");
        accumulator = (accumulator << 6) | value;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            result.push_back(static_cast<std::uint8_t>(accumulator >> bits));
            accumulator &= (1u << bits) - 1;
        }
    }
    if (accumulator != 0)
        throw std::invalid_argument("Noncanonical JWS base64url encoding.");
    return result;
}

std::string decode_text(std::string_view text) {
    const auto bytes = decode_base64url(text);
    return {bytes.begin(), bytes.end()};
}
} // namespace

LicenseTokenVerifier::LicenseTokenVerifier(LicenseConfiguration configuration, Rs256SignatureVerifier verify_signature)
    : configuration_(std::move(configuration)), verify_signature_(std::move(verify_signature)) {
    if (!verify_signature_)
        throw std::invalid_argument("Missing RS256 verifier.");
}

LicenseClaims LicenseTokenVerifier::verify(std::string_view token, std::string_view fingerprint, LicenseTime now,
                                           bool defer_pending_expiration) const {
    auto diagnostic = LicenseDiagnostic::TokenStructure;
    try {
        if (token.empty() || token.size() > 16384)
            throw std::invalid_argument("Invalid JWS size.");
        const auto first = token.find('.'), second = token.find('.', first == token.npos ? first : first + 1);
        if (first == token.npos || second == token.npos || token.find('.', second + 1) != token.npos)
            throw std::invalid_argument("Invalid compact JWS structure.");
        diagnostic = LicenseDiagnostic::TokenHeader;
        const auto header = detail::parse_json(decode_text(token.substr(0, first)));
        if (header.size() != 3 || detail::string_field(header, "alg") != "RS256" ||
            detail::string_field(header, "typ") != "JWT" ||
            detail::string_field(header, "kid") != configuration_.key_id)
            throw std::invalid_argument("Unsupported JWS header.");
        diagnostic = LicenseDiagnostic::TokenSignature;
        const auto signature = decode_base64url(token.substr(second + 1));
        if (!verify_signature_(token.substr(0, second), signature))
            throw std::invalid_argument("Invalid license signature.");
        // Decode and interpret claims only after signature verification succeeds.
        diagnostic = LicenseDiagnostic::TokenClaims;
        const auto payload = detail::parse_json(decode_text(token.substr(first + 1, second - first - 1)));
        if (detail::integer_field(payload, "schema_version") != 2 ||
            detail::string_field(payload, "issuer") != configuration_.issuer ||
            detail::string_field(payload, "audience") != configuration_.audience ||
            detail::string_field(payload, "machine_fingerprint") != fingerprint ||
            detail::string_field(payload, "license_type") != "private" ||
            detail::integer_field(payload, "renewal_interval_days") != 7)
            throw std::invalid_argument("Invalid signed license claims.");
        const auto status = detail::string_field(payload, "registration_status");
        if (status != "pending" && status != "approved")
            throw std::invalid_argument("Invalid signed license status.");
        diagnostic = LicenseDiagnostic::TokenTimestamps;
        LicenseClaims claims{detail::string_field(payload, "license_id", 128),
                             status == "pending" ? LicenseState::Pending : LicenseState::Authorized,
                             parse_license_time(detail::string_field(payload, "issued_at")), std::nullopt, 7};
        if (!payload.at("expires_at").is_null())
            claims.expires_at = parse_license_time(detail::string_field(payload, "expires_at"));
        if (claims.issued_at > now || (claims.expires_at && *claims.expires_at <= claims.issued_at))
            throw std::invalid_argument("Invalid signed license timestamps.");
        if (claims.state == LicenseState::Pending &&
            (!claims.expires_at || *claims.expires_at > claims.issued_at + std::chrono::hours(24)))
            throw std::invalid_argument("Pending authorization must expire within 24 hours.");
        if (claims.expires_at && now >= *claims.expires_at &&
            !(claims.state == LicenseState::Pending && defer_pending_expiration))
            throw std::invalid_argument("License has expired.");
        return claims;
    } catch (...) {
        // JSON exception messages may contain payload bytes. Never propagate those.
        throw LicenseTokenError(diagnostic);
    }
}
} // namespace dsd::application::licensing
