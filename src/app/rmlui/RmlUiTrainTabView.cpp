#include "RmlUiTrainTabView.h"

#include <optional>

#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Types.h>

#include "RmlUiDataEventArgs.h"
#include "RmlUiUpdateVariable.h"
#include "../action/FormationAction.h"
#include "../plugin_browser/PluginBrowserService.h"
#include "../../world/alignment/GuidJson.h"

namespace rs::app::rmlui {
namespace {
constexpr const char* kPageKey = "trainTabPage";
constexpr const char* kPageList = "list";
constexpr const char* kPageBrowser = "browser";

} // namespace

struct TrainTabModel {
    Rml::String page = kPageList;
};

RmlUiTrainTabView::RmlUiTrainTabView() : model_(std::make_unique<TrainTabModel>()) {}
RmlUiTrainTabView::~RmlUiTrainTabView() = default;

void RmlUiTrainTabView::Attach(const FormationRefs& refs) {
    refs_ = std::make_unique<FormationRefs>(refs);
}

void RmlUiTrainTabView::AttachBrowser(plugin_browser::PluginBrowserService& browser) {
    browser_ = &browser;
}

void RmlUiTrainTabView::Refresh(plugin_browser::BrowserProfile profile) {
    if (profile != profile_ && profile == plugin_browser::BrowserProfile::Train) SetPage(kPageList);
    profile_ = profile;
}

void RmlUiTrainTabView::SetPage(const char* page) {
    const Rml::String nextPage(page);
    if (browser_ != nullptr && nextPage == kPageBrowser) browser_->Templates().Reload();
    UpdateVariable(modelHandle_, kPageKey, model_->page, nextPage);
}

void RmlUiTrainTabView::RegisterModel(Rml::DataModelConstructor& constructor) {
    constructor.Bind(kPageKey, &model_->page);

    constructor.BindEventCallback(
        "formation_card_click", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments) {
            if (!refs_) return;
            const int index = EventArgumentAt<int>(arguments, 0, -1);
            if (index >= 0) FormationAction(*refs_).SelectFormation(static_cast<std::size_t>(index));
        });
    constructor.BindEventCallback(
        "formation_card_edit", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments) {
            if (!refs_) return;
            const int index = EventArgumentAt<int>(arguments, 0, -1);
            const bool placed = EventArgumentAt<bool>(arguments, 1, false);
            const Rml::String cardId = EventArgumentAt<Rml::String>(arguments, 2, Rml::String());
            if (placed) {
                const std::optional<rs::world::Guid> guid = rs::world::GuidFromHex(cardId);
                if (guid.has_value()) FormationAction(*refs_).FollowFormation(*guid);
                return;
            }
            if (index < 0) return;
            FormationAction(*refs_).SelectFormation(static_cast<std::size_t>(index));
            SetPage(kPageBrowser);
        });
    constructor.BindEventCallback(
        "train_tab_add_formation", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
            if (!refs_) return;
            FormationAction(*refs_).AddFormation();
            SetPage(kPageBrowser);
        });
    constructor.BindEventCallback(
        "train_tab_open_browser", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
            SetPage(kPageBrowser);
        });
    constructor.BindEventCallback(
        "train_tab_back", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
            SetPage(kPageList);
        });
    modelHandle_ = constructor.GetModelHandle();
}

} // namespace rs::app::rmlui
