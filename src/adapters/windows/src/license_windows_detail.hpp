#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <stdexcept>
#include <string>
#include <string_view>

namespace dsd::windows::detail {
inline void check_win32(BOOL success, const char *operation) {
    if (!success)
        throw std::runtime_error(std::string(operation) + " failed (Windows code " + std::to_string(GetLastError()) +
                                 ").");
}

inline std::wstring utf16(std::string_view text) {
    if (text.empty())
        return {};
    const int length =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    check_win32(length != 0, "MultiByteToWideChar");
    std::wstring result(length, L'\0');
    check_win32(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                                    result.data(), length) == length,
                "MultiByteToWideChar");
    return result;
}

inline std::string utf8(std::wstring_view text) {
    if (text.empty())
        return {};
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    check_win32(length != 0, "WideCharToMultiByte");
    std::string result(length, '\0');
    check_win32(WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                                    result.data(), length, nullptr, nullptr) == length,
                "WideCharToMultiByte");
    return result;
}
} // namespace dsd::windows::detail
