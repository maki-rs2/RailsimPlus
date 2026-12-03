#include "LayoutActionResult.h"

#include <iterator>
#include <typeinfo>

#include <magic_enum/magic_enum.hpp>

#include "LayoutActionErrorText.h"
#include "../locale/Localization.h"
#include "../workspace/CatalogCheck.h"
#include "../../platform/file/AtomicFileWrite.h"
#include "../../platform/file/ErrorCode.h"
#include "../../platform/text/Encoding.h"

namespace rs::app {
namespace {

struct StatusTraits {
    LayoutActionStatus status;
    const char* messageKey;
    ErrorSeverity severity;
    bool showDetail;
};

constexpr StatusTraits kStatusTraits[] = {
    {LayoutActionStatus::Ok, "", ErrorSeverity::Recoverable, true},
    {LayoutActionStatus::FileNotFound, "action.layout.file_not_found", ErrorSeverity::Recoverable, true},
    {LayoutActionStatus::FileWriteFailed, "action.layout.file_write_failed", ErrorSeverity::Recoverable, true},
    {LayoutActionStatus::InvalidFormat, "action.layout.invalid_format", ErrorSeverity::Recoverable, true},
    {LayoutActionStatus::ImportFailed, "action.layout.import_failed", ErrorSeverity::Recoverable, true},
    {LayoutActionStatus::ClassifierMissing, "action.layout.classifier_missing", ErrorSeverity::Critical, true},
    {LayoutActionStatus::Unexpected, "action.layout.unexpected", ErrorSeverity::Critical, true},
    {LayoutActionStatus::Busy, "action.layout.busy", ErrorSeverity::Recoverable, false},
};

static_assert(std::size(kStatusTraits) == magic_enum::enum_count<LayoutActionStatus>());
static_assert(workspace::IsCatalogInEnumOrder(kStatusTraits, &StatusTraits::status));

} // namespace

ErrorSeverity SeverityOf(LayoutActionStatus status) {
    return kStatusTraits[workspace::EnumIndex(status)].severity;
}

std::string LayoutActionErrorMessage(const LayoutActionResult& result, const Localization& localization) {
    const StatusTraits& traits = kStatusTraits[workspace::EnumIndex(result.status)];
    std::string message = localization.Text(result.messageKey);
    if (traits.showDetail && !result.detail.empty()) message += "\n" + result.detail;
    // 不具合報告に必要な識別子は重大な失敗のときだけ併記する。
    if (traits.severity != ErrorSeverity::Critical) return message;
    return message + " (" + std::string(magic_enum::enum_name(result.status)) + ")";
}

std::string LayoutActionErrorDetail(const LayoutActionResult& result, const Localization& localization) {
    if (!result.failure.operationKey.empty() || !result.failure.inspectionKey.empty())
        return FormatErrorDetail(result.failure, localization);
    const std::string context = "path=" + result.failure.target + ", stage=" + result.stage +
        ", type=" + result.exceptionType + ", field=" + result.jsonField +
        ", id=" + std::to_string(result.jsonExceptionId) + ", message=" + DiagnosticValue(result.diagnostic);
    return FormatErrorDetail({{}, {}, 0, context,
        result.jsonExceptionId == 316 ? "error.layout.invalid_utf8" : "error.layout.exception"}, localization);
}

LayoutActionResult LayoutActionResult::Failure(LayoutActionStatus status, const std::string& detail,
                                               const std::string& diagnostic) {
    LayoutActionResult result;
    result.status = status;
    result.messageKey = kStatusTraits[workspace::EnumIndex(status)].messageKey;
    result.detail = detail;
    result.diagnostic = diagnostic;
    return result;
}

LayoutActionResult LayoutActionResult::FileFailure(const rs::platform_file::AtomicFileWriteResult& write) {
    LayoutActionResult result = Failure(LayoutActionStatus::FileWriteFailed,
        rs::platform_text::WideToUtf8(write.path.wstring()), write.Diagnostic());
    result.failure = FileWriteErrorDetail(write);
    return result;
}

LayoutActionResult LayoutActionResult::ExceptionFailure(const std::string& path, const std::string& stage,
                                                        const std::exception& exception) {
    LayoutActionResult result = Failure(LayoutActionStatus::Unexpected, exception.what(), exception.what());
    result.failure.target = path;
    result.stage = stage;
    result.exceptionType = typeid(exception).name();
    return result;
}

} // namespace rs::app
