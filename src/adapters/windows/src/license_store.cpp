#include "application/licensing/detail/json.hpp"
#include "license_windows_detail.hpp"
#include "windows/license_services.hpp"
#include <limits>
#include <nlohmann/json.hpp>
#include <shlobj.h>
#include <vector>

namespace dsd::windows {
namespace {
struct File {
    HANDLE value = INVALID_HANDLE_VALUE;

    ~File() {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }

    void close() {
        const auto handle = value;
        value = INVALID_HANDLE_VALUE;
        detail::check_win32(CloseHandle(handle), "Close license file");
    }
};

struct TemporaryFile {
    std::filesystem::path path;

    ~TemporaryFile() {
        if (!path.empty())
            DeleteFileW(path.c_str());
    }
};

std::filesystem::path default_path() {
    PWSTR raw = nullptr;
    const auto status = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw);

    struct Cleanup {
        PWSTR p;

        ~Cleanup() {
            CoTaskMemFree(p);
        }
    } cleanup{raw};

    if (FAILED(status) || !raw)
        throw std::runtime_error("Cannot locate user LocalAppData for licensing.");
    return std::filesystem::path(raw) / L"DuctSystemDesigner" / L"Licensing" / L"license.json";
}
} // namespace

WindowsLicenseStore::WindowsLicenseStore() : path_(default_path()) {
}

WindowsLicenseStore::WindowsLicenseStore(std::filesystem::path path) : path_(std::move(path)) {
}

std::optional<application::licensing::StoredLicense> WindowsLicenseStore::load() {
    File file;
    file.value = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file.value == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            return std::nullopt;
        throw std::runtime_error("Cannot read local license file.");
    }
    LARGE_INTEGER size{};
    detail::check_win32(GetFileSizeEx(file.value, &size), "Read license size");
    if (size.QuadPart <= 0 || size.QuadPart > 65536)
        throw std::runtime_error("Invalid local license file size.");
    std::string text(static_cast<std::size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    detail::check_win32(ReadFile(file.value, text.data(), static_cast<DWORD>(text.size()), &read, nullptr),
                        "Read local license");
    if (read != text.size())
        throw std::runtime_error("Incomplete local license file.");
    try {
        using namespace application::licensing;
        const auto json = application::licensing::detail::parse_json(text);
        if (application::licensing::detail::integer_field(json, "storage_version") != 1)
            throw std::invalid_argument("Invalid license storage version.");
        const auto &timestamp = json.at("last_server_time_ms");
        if (!timestamp.is_number_integer() || timestamp < 0 || timestamp > std::numeric_limits<std::int64_t>::max())
            throw std::invalid_argument("Invalid stored server time.");
        return StoredLicense{application::licensing::detail::string_field(json, "signed_license", 16384),
                             LicenseTime(std::chrono::milliseconds(timestamp.get<std::int64_t>()))};
    } catch (...) {
        throw std::runtime_error("Local license storage is malformed.");
    }
}

void WindowsLicenseStore::save(const application::licensing::StoredLicense &license) {
    if (license.signed_license.empty() || license.signed_license.size() > 16384)
        throw std::invalid_argument("Invalid license token for storage.");
    const nlohmann::json json{{"storage_version", 1},
                              {"signed_license", license.signed_license},
                              {"last_server_time_ms", license.last_server_time.time_since_epoch().count()}};
    const auto text = json.dump();
    std::filesystem::create_directories(path_.parent_path());
    TemporaryFile temporary{path_.parent_path() / (L"license-" + detail::utf16(new_license_request_id()) + L".tmp")};
    File file;
    file.value = CreateFileW(temporary.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
    detail::check_win32(file.value != INVALID_HANDLE_VALUE, "Create temporary license file");
    DWORD written = 0;
    detail::check_win32(WriteFile(file.value, text.data(), static_cast<DWORD>(text.size()), &written, nullptr),
                        "Write local license");
    if (written != text.size())
        throw std::runtime_error("Incomplete license write.");
    detail::check_win32(FlushFileBuffers(file.value), "Flush local license");
    file.close();
    detail::check_win32(
        MoveFileExW(temporary.path.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH),
        "Replace local license atomically");
    temporary.path.clear();
}
} // namespace dsd::windows
