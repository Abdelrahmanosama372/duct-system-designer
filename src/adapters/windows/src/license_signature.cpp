#include "license_windows_detail.hpp"
#include "windows/license_services.hpp"
#include <array>
#include <bcrypt.h>
#include <memory>
#include <vector>
#include <wincrypt.h>

namespace dsd::windows {
namespace {
void check_cng(NTSTATUS status) {
    if (status < 0)
        throw std::runtime_error("Windows license cryptography operation failed.");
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

struct Key {
    BCRYPT_KEY_HANDLE handle = nullptr;

    ~Key() {
        if (handle)
            BCryptDestroyKey(handle);
    }
};

struct LocalMemory {
    void *value = nullptr;

    ~LocalMemory() {
        if (value)
            LocalFree(value);
    }
};
} // namespace

application::licensing::Rs256SignatureVerifier make_license_signature_verifier(std::string public_key_pem) {
    // Import once. The captured key is public, not a per-device credential.
    DWORD size = 0;
    detail::check_win32(CryptStringToBinaryA(public_key_pem.c_str(), static_cast<DWORD>(public_key_pem.size()),
                                             CRYPT_STRING_BASE64HEADER, nullptr, &size, nullptr, nullptr),
                        "Decode public key size");
    std::vector<BYTE> der(size);
    detail::check_win32(CryptStringToBinaryA(public_key_pem.c_str(), static_cast<DWORD>(public_key_pem.size()),
                                             CRYPT_STRING_BASE64HEADER, der.data(), &size, nullptr, nullptr),
                        "Decode public key");
    LocalMemory decoded;
    DWORD decoded_size = 0;
    detail::check_win32(CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, der.data(), size,
                                            CRYPT_DECODE_ALLOC_FLAG, nullptr, &decoded.value, &decoded_size),
                        "Decode public key information");
    auto key = std::make_shared<Key>();
    detail::check_win32(CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING,
                                                    static_cast<PCERT_PUBLIC_KEY_INFO>(decoded.value), 0, nullptr,
                                                    &key->handle),
                        "Import license public key");
    std::array<wchar_t, 32> algorithm_name{};
    ULONG returned = 0, bits = 0;
    check_cng(BCryptGetProperty(key->handle, BCRYPT_ALGORITHM_NAME, reinterpret_cast<PUCHAR>(algorithm_name.data()),
                                static_cast<ULONG>(sizeof(algorithm_name)), &returned, 0));
    if (std::wstring_view(algorithm_name.data()) != BCRYPT_RSA_ALGORITHM)
        throw std::runtime_error("License public key is not RSA.");
    check_cng(
        BCryptGetProperty(key->handle, BCRYPT_KEY_LENGTH, reinterpret_cast<PUCHAR>(&bits), sizeof(bits), &returned, 0));
    if (bits < 2048)
        throw std::runtime_error("License RSA public key is too small.");
    return [key, bits](std::string_view input, std::span<const std::uint8_t> signature) {
        if (signature.size() != bits / 8 || input.size() > 16384)
            return false;
        Algorithm algorithm;
        check_cng(BCryptOpenAlgorithmProvider(&algorithm.handle, BCRYPT_SHA256_ALGORITHM, nullptr, 0));
        ULONG object_size = 0, returned_size = 0;
        check_cng(BCryptGetProperty(algorithm.handle, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&object_size),
                                    sizeof(object_size), &returned_size, 0));
        std::vector<UCHAR> storage(object_size);
        Hash hash;
        check_cng(BCryptCreateHash(algorithm.handle, &hash.handle, storage.data(), object_size, nullptr, 0, 0));
        check_cng(BCryptHashData(hash.handle, reinterpret_cast<PUCHAR>(const_cast<char *>(input.data())),
                                 static_cast<ULONG>(input.size()), 0));
        std::array<UCHAR, 32> digest{};
        check_cng(BCryptFinishHash(hash.handle, digest.data(), static_cast<ULONG>(digest.size()), 0));
        BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
        const auto result = BCryptVerifySignature(
            key->handle, &padding, digest.data(), static_cast<ULONG>(digest.size()),
            const_cast<PUCHAR>(signature.data()), static_cast<ULONG>(signature.size()), BCRYPT_PAD_PKCS1);
        return result >= 0;
    };
}
} // namespace dsd::windows
