#include "windows/machine_identity_provider.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
// Windows types must precede the dependent SDK headers.
#include <windows.h>

#include <future>
#include <lmcons.h>
#include <stdexcept>
#include <utility>
#include <vector>
#include <wbemidl.h>
#include <wrl/client.h>

namespace dsd::windows {
namespace {
using Microsoft::WRL::ComPtr;

[[noreturn]] void failure(const char *operation, unsigned long code) {
    // Include API and status only: identifiers must never enter diagnostics.
    throw std::runtime_error(std::string(operation) + " failed (Windows/HRESULT code " + std::to_string(code) + ").");
}

void check_hresult(HRESULT result, const char *operation) {
    if (FAILED(result))
        failure(operation, static_cast<unsigned long>(result));
}

struct RegistryKey {
    HKEY handle = nullptr;

    ~RegistryKey() {
        if (handle)
            RegCloseKey(handle);
    }
};

struct ComApartment {
    ComApartment() {
        check_hresult(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "CoInitializeEx for SMBIOS UUID");
    }

    ~ComApartment() {
        CoUninitialize();
    }
};

struct BString {
    BSTR value;

    explicit BString(const wchar_t *text) : value(SysAllocString(text)) {
        if (!value)
            throw std::runtime_error("WMI string allocation failed.");
    }

    ~BString() {
        SysFreeString(value);
    }
};

struct Variant {
    VARIANT value;

    Variant() {
        VariantInit(&value);
    }

    ~Variant() {
        VariantClear(&value);
    }
};

std::wstring machine_guid() {
    RegistryKey key;
    auto result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0,
                                KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key.handle);
    if (result != ERROR_SUCCESS)
        failure("RegOpenKeyExW(MachineGuid)", result);
    DWORD type = 0, bytes = 0;
    result = RegQueryValueExW(key.handle, L"MachineGuid", nullptr, &type, nullptr, &bytes);
    if (result != ERROR_SUCCESS)
        failure("RegQueryValueExW(MachineGuid size)", result);
    if (type != REG_SZ || bytes < sizeof(wchar_t) || bytes % sizeof(wchar_t) != 0 || bytes > 4096)
        throw std::runtime_error("MachineGuid registry value has invalid type or size.");
    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t));
    result =
        RegQueryValueExW(key.handle, L"MachineGuid", nullptr, &type, reinterpret_cast<LPBYTE>(buffer.data()), &bytes);
    if (result != ERROR_SUCCESS)
        failure("RegQueryValueExW(MachineGuid)", result);
    if (type != REG_SZ || bytes < sizeof(wchar_t) || bytes % sizeof(wchar_t) != 0 ||
        bytes / sizeof(wchar_t) > buffer.size() || buffer[bytes / sizeof(wchar_t) - 1] != L'\0')
        throw std::runtime_error("MachineGuid registry value is not a terminated string.");
    // Preserve embedded NULs so validation rejects them instead of truncating.
    return {buffer.data(), bytes / sizeof(wchar_t) - 1};
}

void secure_proxy(IUnknown *proxy) {
    check_hresult(CoSetProxyBlanket(proxy, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                                    RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE),
                  "CoSetProxyBlanket for SMBIOS UUID");
}

std::wstring system_uuid() {
    ComApartment apartment;
    // Hosted plugin: never call CoInitializeSecurity, which changes process-wide
    // settings owned by AutoCAD. Apply security only to our WMI proxies.
    ComPtr<IWbemLocator> locator;
    check_hresult(
        CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(locator.GetAddressOf())),
        "CoCreateInstance(WbemLocator)");
    BString name_space(L"ROOT\\CIMV2");
    ComPtr<IWbemServices> services;
    check_hresult(locator->ConnectServer(name_space.value, nullptr, nullptr, nullptr, WBEM_FLAG_CONNECT_USE_MAX_WAIT,
                                         nullptr, nullptr, services.GetAddressOf()),
                  "WMI ConnectServer(ROOT\\CIMV2)");
    secure_proxy(services.Get());
    BString language(L"WQL");
    BString query(L"SELECT UUID FROM Win32_ComputerSystemProduct");
    ComPtr<IEnumWbemClassObject> enumerator;
    check_hresult(services->ExecQuery(language.value, query.value,
                                      WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                                      enumerator.GetAddressOf()),
                  "WMI ExecQuery(SMBIOS UUID)");
    secure_proxy(enumerator.Get());
    ComPtr<IWbemClassObject> object;
    ULONG count = 0;
    auto status = enumerator->Next(10000, 1, object.GetAddressOf(), &count);
    check_hresult(status, "WMI Next(SMBIOS UUID)");
    if (status == WBEM_S_TIMEDOUT)
        throw std::runtime_error("WMI SMBIOS UUID query timed out.");
    if (count != 1 || !object)
        throw std::runtime_error("WMI returned no SMBIOS UUID.");
    Variant uuid;
    check_hresult(object->Get(L"UUID", 0, &uuid.value, nullptr, nullptr), "WMI Get(SMBIOS UUID)");
    if (uuid.value.vt != VT_BSTR || !uuid.value.bstrVal)
        throw std::runtime_error("WMI SMBIOS UUID is missing or is not a string.");
    std::wstring value(uuid.value.bstrVal, SysStringLen(uuid.value.bstrVal));
    // Multiple product rows are ambiguous; do not silently pick one.
    ComPtr<IWbemClassObject> extra;
    count = 0;
    status = enumerator->Next(10000, 1, extra.GetAddressOf(), &count);
    check_hresult(status, "WMI Next(additional system product)");
    if (status == WBEM_S_TIMEDOUT)
        throw std::runtime_error("WMI SMBIOS UUID completion timed out.");
    if (count != 0)
        throw std::runtime_error("WMI returned multiple system products; SMBIOS UUID is ambiguous.");
    return value;
}

std::wstring windows_username() {
    std::vector<wchar_t> buffer(UNLEN + 1);
    DWORD length = static_cast<DWORD>(buffer.size());
    if (!GetUserNameW(buffer.data(), &length))
        failure("GetUserNameW", GetLastError());
    // GetUserNameW includes the terminating NUL in its returned length.
    if (length == 0 || length > buffer.size() || buffer[length - 1] != L'\0')
        throw std::runtime_error("GetUserNameW returned an invalid string length or terminator.");
    return application::licensing::normalize_windows_username({buffer.data(), length - 1});
}

std::wstring computer_name() {
    std::vector<wchar_t> buffer(MAX_COMPUTERNAME_LENGTH + 1);
    DWORD length = static_cast<DWORD>(buffer.size());
    if (!GetComputerNameW(buffer.data(), &length))
        failure("GetComputerNameW", GetLastError());
    // GetComputerNameW excludes the terminating NUL in its returned length.
    if (length >= buffer.size() || buffer[length] != L'\0')
        throw std::runtime_error("GetComputerNameW returned an invalid string length or terminator.");
    return application::licensing::normalize_computer_name({buffer.data(), length});
}

std::uint32_t system_volume_serial() {
    std::vector<wchar_t> directory(32768);
    const auto length = GetWindowsDirectoryW(directory.data(), static_cast<UINT>(directory.size()));
    if (length == 0)
        failure("GetWindowsDirectoryW", GetLastError());
    if (length >= directory.size())
        throw std::runtime_error("Windows directory path exceeds the supported buffer size.");
    // Resolve the actual volume containing Windows, including a mounted volume.
    std::vector<wchar_t> root(32768);
    if (!GetVolumePathNameW(directory.data(), root.data(), static_cast<DWORD>(root.size())))
        failure("GetVolumePathNameW(Windows directory)", GetLastError());
    DWORD serial = 0;
    if (!GetVolumeInformationW(root.data(), nullptr, 0, &serial, nullptr, nullptr, nullptr, 0))
        failure("GetVolumeInformationW(Windows system volume)", GetLastError());
    return serial;
}
} // namespace

application::licensing::MachineIdentity collect_machine_identity() {
    auto guid = machine_guid();
    // A private worker avoids RPC_E_CHANGED_MODE when the caller is in an STA.
    // get() joins the worker and propagates every COM/WMI exception to the caller.
    auto uuid = std::async(std::launch::async, system_uuid).get();
    application::licensing::MachineIdentity identity{std::move(guid), std::move(uuid), system_volume_serial()};
    identity.windows_username = windows_username();
    identity.computer_name = computer_name();
    (void)application::licensing::canonical_machine_identity(identity);
    return identity;
}

application::licensing::MachineFingerprint collect_machine_fingerprint() {
    return generate_machine_fingerprint(collect_machine_identity());
}
} // namespace dsd::windows
