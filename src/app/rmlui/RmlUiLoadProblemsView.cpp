#include "RmlUiLoadProblemsView.h"

#include <utility>

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataStructHandle.h>
#include <RmlUi/Core/SystemInterface.h>
#include <RmlUi/Core/Types.h>

#include "RmlUiConfirmDialog.h"
#include "RmlUiDataEventArgs.h"
#include "RmlUiUpdateVariable.h"
#include "../action/LayoutWarningViewModel.h"
#include "../locale/Localization.h"
#include "../plugin_browser/PluginBrowserService.h"
#include "../settings/UserSettings.h"

namespace rs::app::rmlui {

// データモデルへ出す値の入れ物(定義はここだけ。変数名は下のk*Key)。
struct LoadProblemsModel {
    Rml::Vector<MissingPluginRowView> rows;
    MissingPluginTexts texts;
    int tab = 0;  // LoadProblemTab
    LoadProblemTabLabels tabs;
    Rml::Vector<LayoutWarningRow> warningRows;  // 警告のタブに出す行(不足プラグインのタブでは空)
    int badgeCount = 0;
    bool acknowledged = false;  // 確認ボタンでバッジを隠したか
    bool picking = false;
};

namespace {

// 重ね表示の名前"loadProblems"(OverlayCatalog)と同じ名前の変数は作れないので、行の配列は別の名前にする。
constexpr const char* kRowsKey = "missingPluginRows";
constexpr const char* kTextKey = "missingPluginText";
constexpr const char* kTabKey = "problemTab";
constexpr const char* kTabLabelsKey = "problemTabLabels";
constexpr const char* kWarningRowsKey = "problemWarningRows";
constexpr const char* kBadgeCountKey = "loadProblemBadgeCount";
constexpr const char* kAcknowledgedKey = "loadProblemsAcknowledged";
constexpr const char* kPickingKey = "missingPluginPicking";

}  // namespace

RmlUiLoadProblemsView::RmlUiLoadProblemsView() : model_(std::make_unique<LoadProblemsModel>()) {}
RmlUiLoadProblemsView::~RmlUiLoadProblemsView() = default;

void RmlUiLoadProblemsView::Attach(const MissingPluginRefs& refs, UserSettingsData& userSettings, ToastQueue& toasts,
                                     plugin_browser::PluginBrowserService& browser, const Localization& localization,
                                     void* ownerWindow) {
    refs_.emplace(refs);
    userSettings_ = &userSettings;
    toasts_ = &toasts;
    browser_ = &browser;
    localization_ = &localization;
    ownerWindow_ = ownerWindow;
}

void RmlUiLoadProblemsView::RegisterModel(Rml::DataModelConstructor& constructor) {
    if (Rml::StructHandle<MissingPluginRowView> handle = constructor.RegisterStruct<MissingPluginRowView>()) {
        handle.RegisterMember("name", &MissingPluginRowView::name);
        handle.RegisterMember("path", &MissingPluginRowView::path);
        handle.RegisterMember("kind", &MissingPluginRowView::kind);
        handle.RegisterMember("usage", &MissingPluginRowView::usage);
        handle.RegisterMember("removeLabel", &MissingPluginRowView::removeLabel);
        handle.RegisterMember("deletable", &MissingPluginRowView::deletable);
    }
    constructor.RegisterArray<Rml::Vector<MissingPluginRowView>>();
    if (Rml::StructHandle<MissingPluginTexts> handle = constructor.RegisterStruct<MissingPluginTexts>()) {
        handle.RegisterMember("title", &MissingPluginTexts::title);
        handle.RegisterMember("badgeTitle", &MissingPluginTexts::badgeTitle);
        handle.RegisterMember("addRoot", &MissingPluginTexts::addRoot);
        handle.RegisterMember("rescan", &MissingPluginTexts::rescan);
        handle.RegisterMember("replace", &MissingPluginTexts::replace);
        handle.RegisterMember("copy", &MissingPluginTexts::copy);
        handle.RegisterMember("confirm", &MissingPluginTexts::confirm);
    }
    if (Rml::StructHandle<LoadProblemTabLabels> handle = constructor.RegisterStruct<LoadProblemTabLabels>()) {
        handle.RegisterMember("missing", &LoadProblemTabLabels::missing);
        handle.RegisterMember("appearance", &LoadProblemTabLabels::appearance);
        handle.RegisterMember("other", &LoadProblemTabLabels::other);
        handle.RegisterMember("showMissing", &LoadProblemTabLabels::showMissing);
        handle.RegisterMember("showAppearance", &LoadProblemTabLabels::showAppearance);
        handle.RegisterMember("showOther", &LoadProblemTabLabels::showOther);
    }
    if (Rml::StructHandle<LayoutWarningRow> handle = constructor.RegisterStruct<LayoutWarningRow>()) {
        handle.RegisterMember("text", &LayoutWarningRow::text);
        handle.RegisterMember("heading", &LayoutWarningRow::heading);
    }
    constructor.RegisterArray<Rml::Vector<LayoutWarningRow>>();
    constructor.Bind(kRowsKey, &model_->rows);
    constructor.Bind(kTextKey, &model_->texts);
    constructor.Bind(kTabKey, &model_->tab);
    constructor.Bind(kTabLabelsKey, &model_->tabs);
    constructor.Bind(kWarningRowsKey, &model_->warningRows);
    constructor.Bind(kBadgeCountKey, &model_->badgeCount);
    constructor.Bind(kAcknowledgedKey, &model_->acknowledged);
    constructor.Bind(kPickingKey, &model_->picking);

    constructor.BindEventCallback("missing_replace",
                                  [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments) {
                                      OnReplace(arguments);
                                  });
    constructor.BindEventCallback("missing_delete",
                                  [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments) {
                                      OnDelete(arguments);
                                  });
    constructor.BindEventCallback("missing_rescan", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
        OnRescan();
    });

    constructor.BindEventCallback("problem_tab",
                                  [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments) {
                                      OnSelectTab(arguments);
                                  });
    constructor.BindEventCallback("problem_copy", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
        OnCopyWarnings();
    });

    modelHandle_ = constructor.GetModelHandle();
}

void RmlUiLoadProblemsView::SetWarnings(const std::vector<rs::core::LayoutWarning>& warnings) {
    warnings_ = warnings;
    warningsDirty_ = true;
    if (modelHandle_) UpdateVariable(modelHandle_, kAcknowledgedKey, model_->acknowledged, false);
}

void RmlUiLoadProblemsView::Acknowledge() {
    if (modelHandle_) UpdateVariable(modelHandle_, kAcknowledgedKey, model_->acknowledged, true);
}

std::size_t RmlUiLoadProblemsView::CollectMissingCount() {
    if (!refs_.has_value()) return 0;
    entries_ = MissingPluginAction(*refs_).Collect();
    rowsDirty_ = true;
    return MissingPluginBadgeCount(entries_);
}

void RmlUiLoadProblemsView::ShowTab(LoadProblemTab tab) {
    if (!modelHandle_) return;
    UpdateVariable(modelHandle_, kTabKey, model_->tab, static_cast<int>(tab));
    warningsDirty_ = true;
}

bool RmlUiLoadProblemsView::NothingToShow() const {
    return entries_.empty() && CountLayoutWarnings(warnings_, true) == 0 && CountLayoutWarnings(warnings_, false) == 0;
}

void RmlUiLoadProblemsView::Tick(const MissingPluginSignature& signature, double deltaSeconds,
                                   bool windowVisible) {
    if (!refs_.has_value() || !modelHandle_) return;

    // 閉じたら、次にバッジから開いたとき不足プラグインのタブから始まるよう戻す。
    if (wasWindowVisible_ && !windowVisible) ShowTab(LoadProblemTab::MissingPlugins);
    wasWindowVisible_ = windowVisible;

    if (std::optional<MissingPluginEntry> row = std::exchange(pendingDelete_, std::nullopt)) RunDelete(*row);

    // ダイアログが終わっていれば、押した時点の行を選ばれたフォルダへ差し替える(キャンセルは何もしない)。
    std::optional<std::string> picked;
    if (picker_.TryTake(picked)) {
        const std::optional<MissingPluginEntry> target = std::exchange(replaceTarget_, std::nullopt);
        if (picked.has_value() && target.has_value()) RunReplace(*target, *picked);
    }

    if (gate_.Update(signature, deltaSeconds)) {
        entries_ = MissingPluginAction(*refs_).Collect();
        rowsDirty_ = true;
    }

    const int language = static_cast<int>(localization_->CurrentLanguage());
    if (language != shownLanguage_) {
        shownLanguage_ = language;
        UpdateVariable(modelHandle_, kTextKey, model_->texts, BuildMissingPluginTexts(*localization_));
        rowsDirty_ = true;
        warningsDirty_ = true;
    }
    if (rowsDirty_ || warningsDirty_) {
        const std::size_t missingCount = MissingPluginBadgeCount(entries_);
        const std::size_t appearanceCount = CountLayoutWarnings(warnings_, true);
        if (rowsDirty_) {
            UpdateVariable(modelHandle_, kRowsKey, model_->rows,
                           Rml::Vector<MissingPluginRowView>(BuildMissingPluginRows(entries_, *localization_)));
        }
        // バッジの数は、不足プラグインと見た目に関わる警告の合計。
        UpdateVariable(modelHandle_, kBadgeCountKey, model_->badgeCount,
                       static_cast<int>(missingCount + appearanceCount));
        const std::size_t otherCount = CountLayoutWarnings(warnings_, false);
        UpdateVariable(modelHandle_, kTabLabelsKey, model_->tabs,
                       BuildLoadProblemTabLabels(missingCount, appearanceCount, otherCount, *localization_));
        // 選んでいるタブが0件で隠れたら、件数のある最初のタブへ移る。
        const std::size_t counts[] = {missingCount, appearanceCount, otherCount};
        if (counts[model_->tab] == 0) {
            for (int tab = 0; tab < 3; ++tab) {
                if (counts[tab] == 0) continue;
                UpdateVariable(modelHandle_, kTabKey, model_->tab, tab);
                warningsDirty_ = true;
                break;
            }
        }
        rowsDirty_ = false;
    }
    if (warningsDirty_) {
        warningsDirty_ = false;
        const LoadProblemTab tab = static_cast<LoadProblemTab>(model_->tab);
        Rml::Vector<LayoutWarningRow> rows;
        if (tab != LoadProblemTab::MissingPlugins) {
            rows = Rml::Vector<LayoutWarningRow>(
                BuildLayoutWarningRows(warnings_, tab == LoadProblemTab::Appearance, *localization_));
        }
        UpdateVariable(modelHandle_, kWarningRowsKey, model_->warningRows, rows);
    }

    UpdateVariable(modelHandle_, kPickingKey, model_->picking, picker_.Open());
}

void RmlUiLoadProblemsView::OnReplace(const Rml::VariantList& arguments) {
    if (!refs_.has_value() || picker_.Open()) return;
    const int index = FirstEventArgument<int>(arguments, -1);
    if (index < 0 || static_cast<std::size_t>(index) >= entries_.size()) return;
    const MissingPluginEntry& row = entries_[static_cast<std::size_t>(index)];
    const std::string startFolder =
        MissingPluginPickerStartFolder(row.site, userSettings_->pluginRoots, PluginExistsFn(PluginFolderExists));
    if (picker_.Start(ownerWindow_, localization_->Text("missing_plugin.picker_title"), startFolder)) {
        replaceTarget_ = row;
    }
}

void RmlUiLoadProblemsView::OnDelete(const Rml::VariantList& arguments) {
    const int index = FirstEventArgument<int>(arguments, -1);
    if (index < 0 || static_cast<std::size_t>(index) >= entries_.size()) return;
    // 確認の間に一覧が変わっても別の行を消さないよう、押した時点の行の写しで覚える。
    const MissingPluginEntry row = entries_[static_cast<std::size_t>(index)];
    if (confirmDialog_ == nullptr) {
        pendingDelete_ = row;
        return;
    }
    const std::string name = PluginFolderLeafName(row.folderUtf8);
    const MissingPluginDeleteConfirmation confirmation = BuildMissingPluginDeleteConfirmation(
        row.site, row.usageCount, name.empty() ? row.folderUtf8 : name, *localization_);
    confirmDialog_->Open(confirmation.message, confirmation.confirmLabel, true,
                         [this, row]() { pendingDelete_ = row; });
}

void RmlUiLoadProblemsView::OnRescan() {
    if (browser_ != nullptr) browser_->Rescan();
    gate_.Force();
}

void RmlUiLoadProblemsView::OnSelectTab(const Rml::VariantList& arguments) {
    const int tab = FirstEventArgument<int>(arguments, 0);
    if (tab < 0 || tab > static_cast<int>(LoadProblemTab::Other)) return;
    ShowTab(static_cast<LoadProblemTab>(tab));
}

void RmlUiLoadProblemsView::OnCopyWarnings() {
    const std::vector<LayoutWarningRow> rows(model_->warningRows.begin(), model_->warningRows.end());
    Rml::GetSystemInterface()->SetClipboardText(LayoutWarningClipboardText(rows));
}

void RmlUiLoadProblemsView::PostNotice(const MissingPluginNotice& notice) {
    if (toasts_ == nullptr) return;
    toasts_->Post(notice.warning ? ToastSeverity::Warning : ToastSeverity::Info, notice.text);
}

void RmlUiLoadProblemsView::RunDelete(const MissingPluginEntry& row) {
    const MissingPluginReplaceResult result = MissingPluginAction(*refs_).Delete(row);
    const MissingPluginNotice notice = BuildMissingPluginNotice(result, row.site, *localization_);
    PostNotice(notice);
    gate_.Force();
}

void RmlUiLoadProblemsView::RunReplace(const MissingPluginEntry& row, const std::string& folderUtf8) {
    const MissingPluginReplaceResult result = MissingPluginAction(*refs_).Replace(row, folderUtf8);
    const MissingPluginNotice notice = BuildMissingPluginNotice(result, std::nullopt, *localization_);
    PostNotice(notice);
    gate_.Force();
}

}  // namespace rs::app::rmlui
