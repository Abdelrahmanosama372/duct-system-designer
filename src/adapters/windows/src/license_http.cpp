#include "license_windows_detail.hpp"
#include "windows/license_services.hpp"
#include <array>
#include <chrono>
#include <objbase.h>
#include <vector>
#include <winhttp.h>

namespace dsd::windows {
namespace {
struct HttpHandle {
    HINTERNET value = nullptr;

    explicit HttpHandle(HINTERNET handle) : value(handle) {
        if (!value)
            throw application::licensing::LicenseCommunicationError("Cannot create licensing HTTP handle.");
    }

    ~HttpHandle() {
        WinHttpCloseHandle(value);
    }
};

void check_http(BOOL success) {
    if (!success)
        throw application::licensing::LicenseCommunicationError("Licensing HTTPS communication failed.");
}

struct Url {
    std::wstring host, path;
    INTERNET_PORT port;
};

Url parse_url(std::wstring &text, bool initial) {
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    parts.dwUserNameLength = parts.dwPasswordLength = static_cast<DWORD>(-1);
    check_http(WinHttpCrackUrl(text.c_str(), static_cast<DWORD>(text.size()), 0, &parts));
    Url result{{parts.lpszHostName, parts.dwHostNameLength}, {parts.lpszUrlPath, parts.dwUrlPathLength}, parts.nPort};
    if (parts.dwExtraInfoLength)
        result.path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (parts.nScheme != INTERNET_SCHEME_HTTPS || result.port != INTERNET_DEFAULT_HTTPS_PORT ||
        parts.dwUserNameLength || parts.dwPasswordLength || result.path.find(L'#') != result.path.npos ||
        (result.host != L"script.google.com" && (initial || result.host != L"script.googleusercontent.com")) ||
        (initial && (!result.path.starts_with(L"/macros/s/") || !result.path.ends_with(L"/exec"))))
        throw application::licensing::LicenseCommunicationError("Invalid licensing URL or redirect destination.");
    return result;
}

std::wstring location(HINTERNET request) {
    DWORD bytes = 0;
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &bytes,
                            WINHTTP_NO_HEADER_INDEX) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes > 16384)
        throw application::licensing::LicenseCommunicationError("Invalid licensing redirect.");
    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    check_http(WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, buffer.data(), &bytes,
                                   WINHTTP_NO_HEADER_INDEX));
    return buffer.data();
}
} // namespace

std::string post_license_json(std::string_view url, std::string_view json) {
    using namespace std::chrono;
    if (json.size() > 16384)
        throw application::licensing::LicenseCommunicationError("Licensing request exceeds size limit.");
    HttpHandle session(WinHttpOpen(L"DuctSystemDesigner/0.15.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    check_http(WinHttpSetTimeouts(session.value, 5000, 10000, 15000, 45000));
    auto current = detail::utf16(url);
    bool post = true;
    const auto deadline = steady_clock::now() + seconds(90);
    for (int redirect = 0; redirect <= 4; ++redirect) {
        if (steady_clock::now() >= deadline)
            throw application::licensing::LicenseCommunicationError("Licensing request timed out.");
        const auto target = parse_url(current, redirect == 0);
        HttpHandle connection(WinHttpConnect(session.value, target.host.c_str(), target.port, 0));
        HttpHandle request(WinHttpOpenRequest(connection.value, post ? L"POST" : L"GET", target.path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        check_http(WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)));
        DWORD autologon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
        check_http(WinHttpSetOption(request.value, WINHTTP_OPTION_AUTOLOGON_POLICY, &autologon, sizeof(autologon)));
        const auto headers = L"Content-Type: application/json; charset=utf-8\r\nAccept: application/json\r\n";
        check_http(WinHttpSendRequest(request.value, headers, static_cast<DWORD>(-1),
                                      post ? const_cast<char *>(json.data()) : WINHTTP_NO_REQUEST_DATA,
                                      post ? static_cast<DWORD>(json.size()) : 0,
                                      post ? static_cast<DWORD>(json.size()) : 0, 0));
        check_http(WinHttpReceiveResponse(request.value, nullptr));
        DWORD status = 0, bytes = sizeof(status);
        check_http(WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                       WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX));
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            if (redirect == 4)
                throw application::licensing::LicenseCommunicationError("Too many licensing redirects.");
            auto next = location(request.value);
            const auto destination = parse_url(next, false);
            // Apps Script ContentService uses 302/303 to a one-time response URL: GET it,
            // never repost machine metadata to googleusercontent or authentication sites.
            if (status == 301 || status == 302 || status == 303)
                post = false;
            if (post && destination.host != L"script.google.com")
                throw application::licensing::LicenseCommunicationError("Unsafe licensing POST redirect.");
            current = std::move(next);
            continue;
        }
        if (status != 200)
            throw application::licensing::LicenseCommunicationError(
                "Licensing server returned a non-success HTTP status.");
        std::string result;
        std::array<char, 4096> chunk{};
        for (;;) {
            if (steady_clock::now() >= deadline)
                throw application::licensing::LicenseCommunicationError("Licensing response timed out.");
            DWORD received = 0;
            check_http(WinHttpReadData(request.value, chunk.data(), static_cast<DWORD>(chunk.size()), &received));
            if (!received)
                return result;
            if (result.size() + received > 65536)
                throw application::licensing::LicenseCommunicationError("Licensing response exceeds size limit.");
            result.append(chunk.data(), received);
        }
    }
    throw application::licensing::LicenseCommunicationError("Licensing redirect failure.");
}

std::string new_license_request_id() {
    GUID id{};
    if (FAILED(CoCreateGuid(&id)))
        throw std::runtime_error("Cannot generate licensing request ID.");
    std::array<wchar_t, 40> text{};
    if (!StringFromGUID2(id, text.data(), static_cast<int>(text.size())))
        throw std::runtime_error("Cannot format licensing request ID.");
    return detail::utf8(text.data());
}
} // namespace dsd::windows
