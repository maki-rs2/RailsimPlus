#include "RmlUiTemplateSaveView.h"
#include "../locale/Localization.h"

#include <string>
#include <vector>
#include <utility>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataStructHandle.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/ID.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Traits.h>

#include "RmlUiConfirmDialog.h"
#include "RmlUiContextMenu.h"
#include "RmlUiDataEventArgs.h"
#include "RmlUiPluginBrowserView.h"
#include "RmlUiTrainTabView.h"
#include "../plugin_browser/PluginBrowserService.h"
#include "../../plugins/load/PluginDefinitionLookup.h"
#include "../../world/scene/SceneRegistry.h"
#include "../action/TemplateAction.h"
#include "../plugin_session/TemplateSaver.h"
#include "../../editor/tool/Editor.h"
#include "../workspace/TemplateSaveTargetCatalog.h"

namespace rs::app::rmlui {
using namespace workspace;

namespace {
using SaveFunction = void (*)(ToastQueue&, const template_action::TemplateSaveRefs&, std::string_view, std::string_view);
// kTemplateSaveTargetsと同じ並び(TemplateSaveTargetの宣言順)。
constexpr SaveFunction kSaveFunctions[] = {
    template_action::SaveLayingTemplate,
    template_action::SaveFormationTemplate,
    template_action::SaveSceneryTemplate,
};
static_assert(std::size(kSaveFunctions) == kTemplateSaveTargetCount);
} // namespace

RmlUiTemplateSaveView::RmlUiTemplateSaveView(ToastQueue& queue)
    : queue_(queue) {}

void RmlUiTemplateSaveView::Attach(rs::editor::Editor& editor, PluginSelector& selector,
                                   const std::vector<std::string>& pluginRoots, rs::world::SceneRegistry& registry) {
    editor_ = &editor;
    selector_ = &selector;
    pluginRoots_ = &pluginRoots;
    sceneRegistry_ = &registry;
}

void RmlUiTemplateSaveView::RegisterModel(Rml::DataModelConstructor& constructor, Rml::Context& context,
                                         std::function<void()> showBrowser) {
    context_ = &context;
    showBrowser_ = std::move(showBrowser);
    Rml::StructHandle<RmlUiTemplateSaveView> model = constructor.RegisterStruct<RmlUiTemplateSaveView>();
    model.RegisterMember("target", &RmlUiTemplateSaveView::EditingTargetKey);
    model.RegisterMember("targetId", &RmlUiTemplateSaveView::EditingTargetId);
    model.RegisterMember("draft", &RmlUiTemplateSaveView::EditingDraft);
    constructor.Bind("templateSave", this);
    constructor.BindEventCallback("template_save_edit", [this](Rml::DataModelHandle, Rml::Event& event,
        const Rml::VariantList&) { OnEdit(event); });
    constructor.BindEventCallback("begin_template_save", [this](Rml::DataModelHandle, Rml::Event&,
        const Rml::VariantList& arguments) {
        const Rml::String key = FirstEventArgument<Rml::String>(arguments, {});
        for (const TemplateSaveTargetTraits& row : kTemplateSaveTargets) {
            if (key == row.key) {
                Begin(row.target, std::string(row.fixedTargetId.value_or("")));
                return;
            }
        }
    });
    modelHandle_ = constructor.GetModelHandle();
}

void RmlUiTemplateSaveView::RegisterPopups(RmlUiContextMenu& menu, RmlUiConfirmDialog& dialog) {
    for (const TemplateSaveTargetTraits& row : kTemplateSaveTargets) {
        if (row.contextMenu) menu.RegisterProvider(*row.contextMenu, this);
    }
    dialog_ = &dialog;
}

void RmlUiTemplateSaveView::AttachBrowser(plugin_browser::PluginBrowserService& service,
    RmlUiPluginBrowserView& browser, RmlUiTrainTabView& trainTab) {
    browserService_ = &service;
    browser_ = &browser;
    trainTab_ = &trainTab;
}

void RmlUiTemplateSaveView::Begin(TemplateSaveTarget target, const std::string& targetId) {
    if (browserService_ == nullptr || browser_ == nullptr) return;
    const TemplateSaveTargetTraits& row = GetTemplateSaveTarget(target);
    plugin_browser::BrowserKind kind = row.browserKinds.front();
    // 複数の保存先がある場合は、選択中の個体を含むページへ移す。混在時は表の順を優先する。
    for (const plugin_browser::BrowserKind candidate : row.browserKinds) {
        bool found = false;
        if (row.browserKinds.size() > 1 && editor_ != nullptr && sceneRegistry_ != nullptr) {
            for (const rs::world::Guid& id : editor_->SelectedSceneEntities()) {
                const rs::world::SceneEntity* entity = sceneRegistry_->FindEntity(id);
                if (entity == nullptr) continue;
                const rs::legacy_pi::ParsedDefinitionResult parsed = rs::legacy_plugin::LoadPluginDefinition(entity->folderUtf8);
                found = parsed.ok && parsed.def.header.type == plugin_browser::GetBrowserKind(candidate).pluginType;
                if (found) break;
            }
        }
        if (found) { kind = candidate; break; }
    }
    browserService_->State().SetProfile(row.browserProfile);
    browser_->BeginTemplateDraft(kind);
    if (row.openTrainBrowser && trainTab_ != nullptr) trainTab_->OpenBrowser();
    if (showBrowser_) showBrowser_();
    // 名前入力を始める時点の保存先の一覧。保存先のルートが無いときは空(保存の側が通知する)。
    const std::string root = pluginRoots_ != nullptr && !pluginRoots_->empty() ? pluginRoots_->front() : std::string();
    presentation_.Begin(target, targetId, {{}, ListTemplateSaveNames(root, target)});
    pendingFocus_ = true;
    modelHandle_.DirtyVariable("templateSave");
}

void RmlUiTemplateSaveView::Refresh() {
    if (!presentation_.IsEditing()) return;
    const TemplateSaveTargetTraits& row = GetTemplateSaveTarget(*presentation_.Target());
    if (row.closeWhileEditing != nullptr && editor_ != nullptr && row.closeWhileEditing(editor_->HasSelectedSceneEntity())) {
        CloseTransient();
        return;
    }
    if (!pendingFocus_ || context_ == nullptr) return;
    Rml::ElementDocument* const document = context_->GetDocument(0);
    if (document == nullptr) return;
    Rml::ElementFormControlInput* const input =
        rmlui_dynamic_cast<Rml::ElementFormControlInput*>(document->QuerySelector(row.inputSelector));
    if (input == nullptr || !input->IsVisible(true)) return;
    pendingFocus_ = false;
    input->SetValue(presentation_.Draft());
    input->Focus();
    input->Select();
}

void RmlUiTemplateSaveView::SetActive(std::optional<WorkMode> mode) {
    activeMode_ = mode;
    if (presentation_.IsEditing() && GetTemplateSaveTarget(*presentation_.Target()).mode != mode) CloseTransient();
}

std::string RmlUiTemplateSaveView::EditingTargetKey() {
    return presentation_.IsEditing() ? GetTemplateSaveTarget(*presentation_.Target()).key : "";
}

std::string RmlUiTemplateSaveView::EditingTargetId() {
    return presentation_.IsEditing() ? presentation_.TargetId() : "";
}

std::string RmlUiTemplateSaveView::EditingDraft() {
    return presentation_.Draft();
}

bool RmlUiTemplateSaveView::CloseTransient() {
    if (!presentation_.IsEditing()) return false;
    presentation_.Cancel();
    if (browser_ != nullptr) browser_->EndTemplateDraft();
    pendingFocus_ = false;
    modelHandle_.DirtyVariable("templateSave");
    return true;
}

void RmlUiTemplateSaveView::OnEdit(Rml::Event& event) {
    if (!presentation_.IsEditing()) return;
    event.StopPropagation();
    if (event.GetId() == Rml::EventId::Blur) {
        CloseTransient();
        return;
    }
    if (event.GetId() == Rml::EventId::Keydown) {
        if (event.GetParameter<int>("key_identifier", 0) == static_cast<int>(Rml::Input::KI_ESCAPE)) {
            CloseTransient();
            event.GetCurrentElement()->Blur();
        }
        return;
    }
    Rml::ElementFormControlInput* const input =
        rmlui_dynamic_cast<Rml::ElementFormControlInput*>(event.GetCurrentElement());
    if (input == nullptr) return;
    presentation_.SetDraft(input->GetValue());
    if (!event.GetParameter<bool>("linebreak", false)) return;
    const std::optional<TemplateSaveRequest> request = presentation_.Commit();
    if (presentation_.IsEditing()) return;
    pendingFocus_ = false;
    if (browser_ != nullptr) browser_->EndTemplateDraft();
    // 確認を開く前に入力を終え、blurで同じ操作が確定されるのを防ぐ。
    input->Blur();
    modelHandle_.DirtyVariable("templateSave");
    if (request) Run(*request);
    else if (presentation_.IsOverwritePending()) OpenOverwrite();
}

void RmlUiTemplateSaveView::OpenOverwrite() {
    if (dialog_ == nullptr) return;
    ConfirmDialogContent content;
    content.message = presentation_.OverwriteMessage(*localization_);
    content.confirmLabel = localization_->Text("layout.document.overwrite");
    content.onConfirm = [this]() {
        const std::optional<TemplateSaveRequest> request = presentation_.ConfirmOverwrite();
        if (request) Run(*request);
    };
    content.onCancel = [this]() { presentation_.Cancel(); };
    dialog_->Open(std::move(content));
}

void RmlUiTemplateSaveView::Run(const TemplateSaveRequest& request) {
    if (editor_ == nullptr || selector_ == nullptr || pluginRoots_ == nullptr) return;
    const template_action::TemplateSaveRefs refs{*editor_, *selector_, *pluginRoots_, sceneRegistry_, *localization_};
    kSaveFunctions[EnumIndex(request.target_)](queue_, refs, request.targetId_, request.name_);
    if (browser_ != nullptr) browser_->ShowSavedTemplate(request.name_);
    if (browserService_ != nullptr) browserService_->Templates().Reload();
}

bool RmlUiTemplateSaveView::TargetExists(ContextMenuKind kind, const std::string& targetId) const {
    const TemplateSaveTargetTraits* const row = FindTemplateSaveTarget(kind);
    return row != nullptr && activeMode_ == row->mode && (!row->fixedTargetId || *row->fixedTargetId == targetId);
}

bool RmlUiTemplateSaveView::IsItemEnabled(ContextMenuKind kind, std::string_view,
                                        const std::string& targetId) const {
    return TargetExists(kind, targetId);
}

void RmlUiTemplateSaveView::OnItemChosen(ContextMenuKind kind, std::string_view itemId, const std::string& targetId) {
    const TemplateSaveTargetTraits* const row = FindTemplateSaveTarget(kind);
    if (itemId == kAddToTemplateItem.id && row != nullptr) Begin(row->target, targetId);
}
} // namespace rs::app::rmlui
