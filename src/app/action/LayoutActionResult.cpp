#include "LayoutActionResult.h"

#include <iterator>

#include <magic_enum/magic_enum.hpp>

#include "LayoutActionErrorText.h"
#include "../locale/Localization.h"
#include "../workspace/CatalogCheck.h"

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

LayoutActionResult LayoutActionResult::Failure(LayoutActionStatus status, const std::string& detail,
                                               const std::string& diagnostic) {
    LayoutActionResult result;
    result.status = status;
    result.messageKey = kStatusTraits[workspace::EnumIndex(status)].messageKey;
    result.detail = detail;
    result.diagnostic = diagnostic;
    return result;
}

} // namespace rs::app
