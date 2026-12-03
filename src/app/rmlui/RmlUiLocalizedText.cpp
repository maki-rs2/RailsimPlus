#include "RmlUiLocalizedText.h"

#include "RmlUiUpdateVariable.h"
#include "../locale/Localization.h"

namespace rs::app::rmlui {

void RmlUiLocalizedText::RegisterModel(Rml::DataModelConstructor& constructor) {
    constructor.Bind("lang", &lang_);
    constructor.RegisterTransformFunc("t", [this](const Rml::VariantList& arguments) -> Rml::Variant {
        if (arguments.size() != 2) return {};
        const Rml::String key = arguments[1].Get<Rml::String>();
        return Rml::Variant(localization_ != nullptr ? localization_->Text(key) : key);
    });
    modelHandle_ = constructor.GetModelHandle();
    Refresh();
}

void RmlUiLocalizedText::Attach(const Localization& localization) {
    localization_ = &localization;
    Refresh();
}

void RmlUiLocalizedText::Refresh() {
    if (localization_ == nullptr || !modelHandle_) return;
    UpdateVariable(modelHandle_, "lang", lang_, Rml::String(LanguageCode(localization_->CurrentLanguage())));
}

} // namespace rs::app::rmlui
