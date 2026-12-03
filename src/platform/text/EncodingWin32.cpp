#include "Encoding.h"
#include "EncodingBackend.h"

#include <windows.h>
#include "../file/ErrorCode.h"

namespace rs::platform_text {

namespace {
constexpr UINT kCp932 = 932;

void SetFailure(EncodingFailure* failure, const char* api, UINT cp, const char* stage, DWORD code) {
    if (failure != nullptr) *failure = {api, cp, stage, rs::platform_file::HResultFromWin32(static_cast<int>(code))};
}

std::string WideToCodePage(const std::wstring& wide, UINT cp, EncodingFailure* failure) {
    if (wide.empty()) return {};
    const int n = ::WideCharToMultiByte(cp, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0,
                                  nullptr, nullptr);
    if (n <= 0) {
        SetFailure(failure, "WideCharToMultiByte", cp, "size", ::GetLastError());
        return {};
    }
    std::string out(static_cast<std::size_t>(n), '\0');
    if (::WideCharToMultiByte(cp, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n, nullptr, nullptr) <= 0) {
        SetFailure(failure, "WideCharToMultiByte", cp, "convert", ::GetLastError());
        return {};
    }
    return out;
}

std::wstring CodePageToWide(const std::string& bytes, UINT cp, EncodingFailure* failure) {
    if (bytes.empty()) return {};
    const int n = ::MultiByteToWideChar(cp, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (n <= 0) {
        SetFailure(failure, "MultiByteToWideChar", cp, "size", ::GetLastError());
        return {};
    }
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    if (::MultiByteToWideChar(cp, 0, bytes.data(), static_cast<int>(bytes.size()), out.data(), n) <= 0) {
        SetFailure(failure, "MultiByteToWideChar", cp, "convert", ::GetLastError());
        return {};
    }
    return out;
}
} // namespace

std::wstring Cp932ToWide(const std::string& sjis, EncodingFailure* failure) {
    return CodePageToWide(sjis, kCp932, failure);
}

std::string WideToCp932(const std::wstring& wide, EncodingFailure* failure) {
    return WideToCodePage(wide, kCp932, failure);
}

std::wstring Utf8ToWide(const std::string& utf8, EncodingFailure* failure) {
    return CodePageToWide(utf8, CP_UTF8, failure);
}

std::string WideToUtf8(const std::wstring& wide, EncodingFailure* failure) {
    return WideToCodePage(wide, CP_UTF8, failure);
}

} // namespace rs::platform_text
