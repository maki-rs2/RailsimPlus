// 列車一覧とブラウザのページ切替。
#pragma once

#include <memory>

#include <RmlUi/Core/DataModelHandle.h>

#include "../plugin_browser/BrowserProfileCatalog.h"

namespace rs::app::plugin_browser {
class PluginBrowserService;
}
namespace rs::app {
struct FormationRefs;
}

namespace rs::app::rmlui {

struct TrainTabModel;

class RmlUiTrainTabView {
public:
    RmlUiTrainTabView();
    ~RmlUiTrainTabView();
    RmlUiTrainTabView(const RmlUiTrainTabView&) = delete;
    RmlUiTrainTabView& operator=(const RmlUiTrainTabView&) = delete;

    void Attach(const FormationRefs& refs);
    void AttachBrowser(plugin_browser::PluginBrowserService& browser);
    void Refresh(plugin_browser::BrowserProfile profile);
    void RegisterModel(Rml::DataModelConstructor& constructor);
    void OpenBrowser() { SetPage("browser"); }

private:
    void SetPage(const char* page);

    std::unique_ptr<FormationRefs> refs_;
    Rml::DataModelHandle modelHandle_;
    std::unique_ptr<TrainTabModel> model_;
    plugin_browser::BrowserProfile profile_ = plugin_browser::BrowserProfile::None;
    plugin_browser::PluginBrowserService* browser_ = nullptr;
};

} // namespace rs::app::rmlui
