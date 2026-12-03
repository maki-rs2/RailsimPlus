#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace rs::platform_file { struct AtomicFileWriteResult; }
namespace rs::platform_text { struct EncodingFailure; }

namespace rs::app {
class Localization;

struct ErrorDetail {
    std::string operationKey;
    std::string target;
    std::uint32_t code = 0;
    std::string context;
    std::string inspectionKey;
    // エラーコードを返さない API では、失敗した処理の段階を理由として示す。
    std::string reasonKey;
};

std::string FormatErrorDetail(const ErrorDetail& detail, const Localization& localization);
ErrorDetail FileWriteErrorDetail(const rs::platform_file::AtomicFileWriteResult& result);
std::string DiagnosticValue(std::string_view value);
ErrorDetail EncodingErrorDetail(const rs::platform_text::EncodingFailure& failure, std::string context);

}  // namespace rs::app
