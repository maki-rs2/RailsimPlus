#include "TemplateWriteText.h"

#include "../../platform/text/Encoding.h"
#include <algorithm>
#include <array>

namespace rs::legacy_layout {

TemplateValidationFailure ValidateTemplateString(const std::string& utf8, const std::string& field,
                                                   std::optional<std::size_t> element) {
    TemplateValidationFailure failure;
    failure.field = field;
    failure.value = utf8;
    failure.element = element;
    for (std::size_t index = 0; index < utf8.size(); ++index) {
        const unsigned char character = static_cast<unsigned char>(utf8[index]);
        const std::array<std::pair<bool, TemplateValidationReason>, 3> checks{{
            {character == '"', TemplateValidationReason::DoubleQuote},
            {character < 0x20, TemplateValidationReason::ControlCharacter},
            {character == 0x7F, TemplateValidationReason::DelCharacter}}};
        for (const auto& [matches, reason] : checks) {
            if (!matches) continue;
            failure.reason = reason;
            failure.position = index;
            failure.character = character;
            return failure;
        }
    }
    // 変換できない文字は '?' に化けるため、往復して同じ文字列に戻るかで見分ける。
    const std::string encoded = rs::platform_text::Utf8ToCp932(utf8, &failure.encoding);
    if (failure.encoding.code == 0)
        failure.roundTrip = rs::platform_text::Cp932ToUtf8(encoded, &failure.encoding);
    if (failure.encoding.code != 0) {
        failure.reason = TemplateValidationReason::EncodingFailure;
    } else if (failure.roundTrip != utf8) {
        failure.reason = TemplateValidationReason::Cp932Mismatch;
        const auto mismatch = std::mismatch(utf8.begin(), utf8.end(), failure.roundTrip.begin(), failure.roundTrip.end());
        failure.position = static_cast<std::size_t>(mismatch.first - utf8.begin());
    }
    return failure;
}

TemplateValidationFailure ValidateTemplateName(const std::string& utf8) {
    TemplateValidationFailure failure;
    failure.field = "Name";
    failure.value = utf8;
    if (utf8.empty()) {
        failure.reason = TemplateValidationReason::EmptyName;
        return failure;
    }
    const std::array<std::pair<char, TemplateValidationReason>, 2> endings{{
        {' ', TemplateValidationReason::TrailingSpace}, {'.', TemplateValidationReason::TrailingDot}}};
    for (const auto& [character, reason] : endings) {
        if (utf8.back() != character) continue;
        failure.reason = reason;
        failure.position = utf8.size() - 1;
        failure.character = static_cast<unsigned char>(character);
        return failure;
    }
    const std::size_t position = utf8.find_first_of("\\/:*?\"<>|");
    if (position != std::string::npos) {
        failure.reason = TemplateValidationReason::ForbiddenCharacter;
        failure.position = position;
        failure.character = static_cast<unsigned char>(utf8[position]);
        return failure;
    }
    return ValidateTemplateString(utf8, "Name");
}

bool CheckTemplateField(TemplateWriteResult& result, const std::string& value, const std::string& field,
                        std::optional<std::size_t> element) {
    result.validation = ValidateTemplateString(value, field, element);
    if (result.validation.reason == TemplateValidationReason::None) return true;
    result.badField = field;
    return false;
}

bool IsWritableTemplateString(const std::string& utf8) {
    return ValidateTemplateString(utf8, {}).reason == TemplateValidationReason::None;
}

std::string QuoteTemplateString(const std::string& utf8) {
    return "\"" + utf8 + "\"";
}

}  // namespace rs::legacy_layout
