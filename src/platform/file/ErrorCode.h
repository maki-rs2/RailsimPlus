#pragma once

#include <cstdint>
#include <cerrno>
#include <format>
#include <string>
#include <string_view>
#include <system_error>

namespace rs::platform_file {

inline std::error_code FileStreamError() {
#ifdef _WIN32
    unsigned long code = 0;
    _get_doserrno(&code);
    return {static_cast<int>(code), std::system_category()};
#else
    return {errno, std::generic_category()};
#endif
}

// HRESULT_FROM_WIN32 と同じビット配置。公開境界へ Windows の型を持ち込まない。
constexpr std::uint32_t HResultFromWin32(int code) {
    return code <= 0 ? static_cast<std::uint32_t>(code)
                     : (static_cast<std::uint32_t>(code) & 0xFFFFU) | 0x80070000U;
}

inline std::uint32_t HResultFromErrorCode(const std::error_code& error) {
    return error.category() == std::system_category() ? HResultFromWin32(error.value())
                                                      : static_cast<std::uint32_t>(error.value());
}

inline std::string FormatHResult(std::uint32_t code) { return std::format("0x{:08X}", code); }

struct ErrorCodeReason {
    std::uint32_t code;
    std::string_view key;
};

// Win32 HRESULT・STG_E_*・DXGI_ERROR_* の値。理由の分類は呼び出し経路によらず共通。
inline constexpr ErrorCodeReason kErrorCodeReasons[] = {
    {0x8007000BU, "error.reason.invalid_executable"}, {0x800700C1U, "error.reason.invalid_executable"},
    {0x800700D8U, "error.reason.invalid_executable"},
    {0x8007000DU, "error.reason.invalid_data"},
    {0x80070005U, "error.reason.access_denied"}, {0x80030005U, "error.reason.access_denied"},
    {0x80070002U, "error.reason.file_not_found"}, {0x80030002U, "error.reason.file_not_found"},
    {0x80070003U, "error.reason.path_not_found"}, {0x80030003U, "error.reason.path_not_found"},
    {0x80070013U, "error.reason.write_protected"}, {0x80030013U, "error.reason.write_protected"},
    {0x80070027U, "error.reason.disk_full"}, {0x80070070U, "error.reason.disk_full"},
    {0x80030070U, "error.reason.disk_full"},
    {0x80070020U, "error.reason.in_use"}, {0x80030020U, "error.reason.in_use"},
    {0x80070021U, "error.reason.locked"}, {0x80030021U, "error.reason.locked"},
    {0x80070008U, "error.reason.out_of_memory"}, {0x8007000EU, "error.reason.out_of_memory"},
    {0x80030008U, "error.reason.out_of_memory"},
    {0x80070057U, "error.reason.invalid_argument"}, {0x80030057U, "error.reason.invalid_argument"},
    {0x8007007BU, "error.reason.invalid_path"}, {0x800300FCU, "error.reason.invalid_path"},
    {0x800700CEU, "error.reason.path_too_long"},
    {0x887A0005U, "error.reason.device_lost"}, {0x887A0006U, "error.reason.device_lost"},
    {0x887A0007U, "error.reason.device_lost"}, {0x887A0020U, "error.reason.device_lost"},
};

constexpr std::string_view ErrorReasonKey(std::uint32_t code) {
    for (const ErrorCodeReason& entry : kErrorCodeReasons) {
        if (entry.code == code) return entry.key;
    }
    return {};
}

}  // namespace rs::platform_file
