#pragma once

#include <string>
#include <functional>
#include <vector>

#include <RmlUi/Core/DataModelHandle.h>

#include "../workspace/ContextMenuCatalog.h"
#include "../workspace/TemplateSavePresentation.h"
#include "../workspace/WorkspaceShell.h"

namespace Rml { class Context; class Event; }
namespace rs::editor { class Editor; }
namespace rs::world { class SceneRegistry; }
namespace rs::app::plugin_browser { class PluginBrowserService; }
namespace rs::app { class Localization;
class PluginSelector;
class ToastQueue;
}

namespace rs::app::rmlui {
class RmlUiContextMenu;
class RmlUiConfirmDialog;
class RmlUiPluginBrowserView;
class RmlUiTrainTabView;

class RmlUiTemplateSaveView : public workspace::IContextMenuProvider {
public:
    void AttachLocalization(const Localization& localization) { localization_ = &localization; }
    explicit RmlUiTemplateSaveView(ToastQueue& queue);
    // 保存が使う参照。呼び出し側が所有し、このビューより長く生きること。pluginRootsは登録順で、先頭の下へ保存する。
    void Attach(rs::editor::Editor& editor, PluginSelector& selector, const std::vector<std::string>& pluginRoots,
                rs::world::SceneRegistry& registry);
    void RegisterModel(Rml::DataModelConstructor& constructor, Rml::Context& context, std::function<void()> showBrowser);
    void RegisterPopups(RmlUiContextMenu& menu, RmlUiConfirmDialog& dialog);
    void AttachBrowser(plugin_browser::PluginBrowserService& service, RmlUiPluginBrowserView& browser,
                       RmlUiTrainTabView& trainTab);
    void Begin(workspace::TemplateSaveTarget target, const std::string& targetId);
    void Refresh();
    void SetActive(std::optional<workspace::WorkMode> mode);
    bool CloseTransient();
    void OnEdit(Rml::Event& event);

    bool TargetExists(workspace::ContextMenuKind kind, const std::string& targetId) const override;
    bool IsItemEnabled(workspace::ContextMenuKind kind, std::string_view itemId,
                       const std::string& targetId) const override;
    void OnItemChosen(workspace::ContextMenuKind kind, std::string_view itemId,
                      const std::string& targetId) override;

private:
    const Localization* localization_ = nullptr;
    std::string EditingTargetKey();
    std::string EditingTargetId();
    std::string EditingDraft();
    void Run(const workspace::TemplateSaveRequest& request);
    void OpenOverwrite();
    ToastQueue& queue_;
    rs::editor::Editor* editor_ = nullptr;
    PluginSelector* selector_ = nullptr;
    rs::world::SceneRegistry* sceneRegistry_ = nullptr;
    const std::vector<std::string>* pluginRoots_ = nullptr;
    workspace::TemplateSavePresentation presentation_;
    Rml::DataModelHandle modelHandle_;
    Rml::Context* context_ = nullptr;
    RmlUiConfirmDialog* dialog_ = nullptr;
    plugin_browser::PluginBrowserService* browserService_ = nullptr;
    RmlUiPluginBrowserView* browser_ = nullptr;
    RmlUiTrainTabView* trainTab_ = nullptr;
    std::function<void()> showBrowser_;
    bool pendingFocus_ = false;
    std::optional<workspace::WorkMode> activeMode_;
};
} // namespace rs::app::rmlui
