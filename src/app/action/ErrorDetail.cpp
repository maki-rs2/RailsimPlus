#include "ErrorDetail.h"

#include <format>
#include <iterator>
#include <system_error>

#include <magic_enum/magic_enum.hpp>

#include "../locale/Localization.h"
#include "../workspace/CatalogCheck.h"
#include "../../platform/file/AtomicFileWrite.h"
#include "../../platform/file/ErrorCode.h"
#include "../../platform/text/Encoding.h"

namespace rs::app {

std::string FormatErrorDetail(const ErrorDetail& detail, const Localization& localization) {
    if (!detail.inspectionKey.empty()) {
        std::string text = localization.Text(detail.inspectionKey);
        if (!detail.context.empty()) text += "(" + detail.context + ")";
        return text;
    }
    const std::string_view reasonKey = detail.reasonKey.empty()
        ? rs::platform_file::ErrorReasonKey(detail.code) : std::string_view(detail.reasonKey);
    const std::string code = rs::platform_file::FormatHResult(detail.code);
    const std::string operation = localization.Text(detail.operationKey);
    const std::string reason = reasonKey.empty() ? std::string{} : localization.Text(reasonKey);
    std::string target = detail.target;
    if (!detail.context.empty()) {
        if (!target.empty()) target += ", ";
        target += detail.context;
    }
    return ExpandLocalizedText(localization.Text(reasonKey.empty() ? "error.detail.api" : "error.detail.api_reason"),
        {{"{operation}", operation}, {"{reason}", reason}, {"{code}", code}, {"{target}", target}});
}

ErrorDetail FileWriteErrorDetail(const rs::platform_file::AtomicFileWriteResult& result) {
    using Operation = rs::platform_file::FileWriteOperation;
    struct OperationRow { Operation operation; const char* key; };
    constexpr OperationRow kOperations[] = {
        {Operation::None, "error.operation.file"}, {Operation::DirectoryCreate, "error.operation.directory"},
        {Operation::Open, "error.operation.open"}, {Operation::Write, "error.operation.write"},
        {Operation::Close, "error.operation.close"}, {Operation::Replace, "error.operation.replace"}};
    static_assert(std::size(kOperations) == magic_enum::enum_count<Operation>());
    static_assert(workspace::IsCatalogInEnumOrder(kOperations, &OperationRow::operation));
    const std::string path = rs::platform_text::WideToUtf8(result.path.wstring());
    // OS のエラーは末尾のコードで表せるので、それ以外のカテゴリのときだけ名前と値を添える。
    std::string context;
    if (result.error.category() != std::system_category())
        context = "category=" + std::string(result.error.category().name()) + ", value=" + std::to_string(result.error.value()) + ", ";
    if (!result.temporaryPath.empty())
        context += "temporary=" + rs::platform_text::WideToUtf8(result.temporaryPath.wstring()) + ", ";
    context += "bytes=" + std::to_string(result.bytes);
    return {kOperations[static_cast<std::size_t>(result.operation)].key, path,
            rs::platform_file::HResultFromErrorCode(result.error), context, {}};
}

std::string DiagnosticValue(std::string_view value) {
    std::string escaped;
    for (const unsigned char character : value) {
        if (character < 0x20 || character == 0x7F) escaped += std::format("\\x{:02X}", character);
        else escaped.push_back(static_cast<char>(character));
    }
    return escaped;
}

ErrorDetail EncodingErrorDetail(const rs::platform_text::EncodingFailure& failure, std::string context) {
    return {"error.operation.encoding", failure.api, failure.code,
            "cp=" + std::to_string(failure.codePage) + ", stage=" + failure.stage + ", " + context, {}};
}

} // namespace rs::app
