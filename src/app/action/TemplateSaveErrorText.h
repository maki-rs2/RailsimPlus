#pragma once

#include <iterator>
#include <format>
#include <magic_enum/magic_enum.hpp>

#include "ErrorDetail.h"
#include "../plugin_session/TemplateSaver.h"
#include "../workspace/CatalogCheck.h"

namespace rs::app {

inline std::string TemplateSaveErrorDetail(const TemplateSaveResult& result, const Localization& localization) {
    using rs::legacy_layout::TemplateValidationReason;
    const rs::legacy_layout::TemplateValidationFailure& failure = result.validation;
    const std::string kind(magic_enum::enum_name(result.kind));
    if (failure.reason != TemplateValidationReason::None) {
        struct ReasonRow { TemplateValidationReason reason; const char* nameKey; const char* fieldKey; };
        constexpr ReasonRow kReasons[] = {
            {TemplateValidationReason::None, "", ""},
            {TemplateValidationReason::EmptyName, "error.template.empty_name", "error.template.empty_name"},
            {TemplateValidationReason::TrailingSpace, "error.template.trailing_space", "error.template.trailing_space"},
            {TemplateValidationReason::TrailingDot, "error.template.trailing_dot", "error.template.trailing_dot"},
            {TemplateValidationReason::ForbiddenCharacter, "error.template.forbidden", "error.template.forbidden"},
            {TemplateValidationReason::DoubleQuote, "error.template.name_quote", "error.template.field_quote"},
            {TemplateValidationReason::ControlCharacter, "error.template.name_control", "error.template.field_control"},
            {TemplateValidationReason::DelCharacter, "error.template.name_del", "error.template.field_del"},
            {TemplateValidationReason::Cp932Mismatch, "error.template.name_cp932", "error.template.field_cp932"},
            {TemplateValidationReason::EncodingFailure, "", ""}};
        static_assert(std::size(kReasons) == magic_enum::enum_count<TemplateValidationReason>());
        static_assert(workspace::IsCatalogInEnumOrder(kReasons, &ReasonRow::reason));
        std::string context = "kind=" + kind + ", " + failure.field;
        if (failure.element) context += "[" + std::to_string(*failure.element) + "]";
        context += "=" + DiagnosticValue(failure.value) + ", character=" +
            DiagnosticValue(std::string(1, static_cast<char>(failure.character))) +
            std::format(", byte=0x{:02X}, index={}", failure.character, failure.position);
        if (!failure.roundTrip.empty()) context += ", roundTrip=" + DiagnosticValue(failure.roundTrip);
        if (failure.reason == TemplateValidationReason::EncodingFailure)
            return FormatErrorDetail(EncodingErrorDetail(failure.encoding, context), localization);
        const ReasonRow& row = kReasons[static_cast<std::size_t>(failure.reason)];
        return FormatErrorDetail({{}, {}, 0, context, failure.field == "Name" ? row.nameKey : row.fieldKey}, localization);
    }
    ErrorDetail detail = FileWriteErrorDetail(result.file);
    detail.context += ", kind=" + kind;
    return FormatErrorDetail(detail, localization);
}

}  // namespace rs::app
