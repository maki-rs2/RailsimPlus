#pragma once

#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/Types.h>

namespace rs::app {
class Localization;
}

namespace rs::app::rmlui {

class RmlUiLocalizedText {
public:
    void RegisterModel(Rml::DataModelConstructor& constructor);
    // 呼び出し側が所有し、データモデルより長く生きること。
    void Attach(const Localization& localization);
    void Refresh();

private:
    const Localization* localization_ = nullptr;
    Rml::String lang_;
    Rml::DataModelHandle modelHandle_;
};

} // namespace rs::app::rmlui
