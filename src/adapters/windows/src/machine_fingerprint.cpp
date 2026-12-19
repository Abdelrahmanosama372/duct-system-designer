#include "windows/machine_identity_provider.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
// Windows types must precede the dependent SDK headers.
#include <windows.h>

#include <array>
#include <bcrypt.h>
#include <stdexcept>
#include <vector>

namespace dsd::windows {
namespace {
void check(NTSTATUS status, const char *operation) {
    if (status < 0)
        throw std::runtime_error(std::string(operation) + " failed (NTSTATUS " +
                                 std::to_string(static_cast<unsigned long>(status)) + ").");
}

struct Algorithm {
    BCRYPT_ALG_HANDLE handle = nullptr;

    ~Algorithm() {
        if (handle)
            BCryptCloseAlgorithmProvider(handle, 0);
    }
};

struct Hash {
    BCRYPT_HASH_HANDLE handle = nullptr;

    ~Hash() {
        if (handle)
            BCryptDestroyHash(handle);
    }
};

ULONG property(BCRYPT_ALG_HANDLE algorithm, LPCWSTR name) {
    ULONG value = 0, bytes = 0;
    check(BCryptGetProperty(algorithm, name, reinterpret_cast<PUCHAR>(&value), sizeof(value), &bytes, 0),
          "BCryptGetProperty");
    if (bytes != sizeof(value))
        throw std::runtime_error("CNG returned an invalid property size.");
    return value;
}
} // namespace

application::licensing::MachineFingerprint
generate_machine_fingerprint(const application::licensing::MachineIdentity &identity) {
    auto canonical = application::licensing::canonical_machine_identity(identity);
    Algorithm algorithm;
    check(BCryptOpenAlgorithmProvider(&algorithm.handle, BCRYPT_SHA256_ALGORITHM, nullptr, 0),
          "BCryptOpenAlgorithmProvider(SHA-256)");
    const auto object_size = property(algorithm.handle, BCRYPT_OBJECT_LENGTH);
    if (property(algorithm.handle, BCRYPT_HASH_LENGTH) != 32)
        throw std::runtime_error("CNG SHA-256 returned an unexpected digest size.");
    // Storage outlives the hash handle, which is destroyed before the algorithm.
    std::vector<UCHAR> storage(object_size);
    Hash hash;
    check(BCryptCreateHash(algorithm.handle, &hash.handle, storage.data(), object_size, nullptr, 0, 0),
          "BCryptCreateHash");
    check(BCryptHashData(hash.handle, reinterpret_cast<PUCHAR>(canonical.data()), static_cast<ULONG>(canonical.size()),
                         0),
          "BCryptHashData");
    std::array<UCHAR, 32> digest{};
    check(BCryptFinishHash(hash.handle, digest.data(), static_cast<ULONG>(digest.size()), 0), "BCryptFinishHash");
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    result.reserve(64);
    for (auto byte : digest) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return {result, 1};
}
} // namespace dsd::windows
