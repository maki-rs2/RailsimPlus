//
// WorkspaceEditorBridge.cpp
//
#include "WorkspaceEditorBridge.h"
#include "WorkspaceBridgeAttach.h"

#include <utility>

#include <RmlUi/Core/ElementDocument.h>

#include "../audio/UiSoundPlayer.h"
#include "../action/LayoutPersistenceAction.h"
#include "../action/MissingPluginRefreshGate.h"
#include "../diagnostics/SlowSectionLog.h"
#include "../action/PluginRootAction.h"
#include "../action/PointRoutineAction.h"
#include "../action/StationDiaAction.h"
#include "../action/SceneEntitySwitchAction.h"
#include "../action/SceneryPlacementAction.h"
#include "../action/FormationAction.h"
#include "../camera/CabinViewCamera.h"
#include "../action/SceneSignalAspectSource.h"
#include "../action/SceneSignalSidecarSource.h"
#include "../action/SignalBlockAction.h"
#include "../action/SignalPanelAction.h"
#include "../action/SignalPanelViewModel.h"
#include "../action/ToolCancelAction.h"
#include "../action/TrackLayingAction.h"
#include "../plugin_browser/PluginBrowserService.h"
#include "../plugin_session/LayoutSession.h"
#include "../rmlui/RmlUiIntegration.h"
#include "../settings/UserSettings.h"
#include "../workspace/WorkModeCatalog.h"
#include "../../editor/tool/Editor.h"
#include "../../world/scene/SceneRegistry.h"

namespace rs::app {

namespace {

// ビューポートのクリックによるプラグイン設定パネルの開閉と、対象の個体が無くなったときの閉じ処理。
void UpdatePluginSettingsPanelOpen(rmlui::RmlUiWorkspaceView* const view, const WorkspaceBridgeServices& services,
                                   PluginSettingsViewportLink& pluginSettingsLink) {
    // ビューポートのクリックで開く。クリックは前のフレームのTickEditorViewportが書いたもので、
    // そのフレームの描画のあとに画面状態へ渡すので、パネルは1フレーム遅れて開く。
    if (!rs::world::GuidIsNil(pluginSettingsLink.clickedEntityId)) {
        view->OpenPluginSettings(pluginSettingsLink.clickedEntityId);
        pluginSettingsLink.clickedEntityId = rs::world::NilGuid();
    } else if (pluginSettingsLink.clickedEmpty) {
        // プラグインのない場所のクリックでパネルを閉じる。
        view->ClosePluginSettings();
    }
    pluginSettingsLink.clickedEmpty = false;
    // 対象の個体が削除・Undo・Scene切替でなくなったらパネルを閉じる。
    const rs::world::Guid& openTarget = view->PluginSettingsTarget();
    if (!rs::world::GuidIsNil(openTarget) &&
        !SceneEntitySwitchAction::TargetExists(openTarget, services.sceneRegistry, services.sceneRenderer)) {
        view->ClosePluginSettings();
    }
}

// Esc(WorkspaceBack)。取り消せるツール操作があればそちらを先に取り消す。
void HandleWorkspaceBack(rmlui::RmlUiWorkspaceView* const view, rs::editor::Editor& editor, ViewMode& viewMode,
                         const WorkspaceBridgeServices& services) {
    input::EscapeHandlers handlers{};
    handlers[workspace::EnumIndex(input::EscapeTarget::SignalPlacement)] = [&] {
        return editor.CancelSpeedSignalPending();
    };
    handlers[workspace::EnumIndex(input::EscapeTarget::Tool)] = [&] {
        ToolCancelAction toolCancel(editor, viewMode);
        const workspace::BackResult result = view->Back(toolCancel.HasCancelableOperation(), toolCancel.HasSelection());
        if (result == workspace::BackResult::DeferredToTool) toolCancel.CancelOperation();
        if (result == workspace::BackResult::DeferredToSelection) toolCancel.ClearSelection();
        if (result == workspace::BackResult::LeaveCabinView) {
            FormationAction({services.pluginSelector, services.sceneRegistry, services.sceneRenderer,
                             services.trainPlacementUi, services.layoutDocument, services.cabinCamera, services.camera, services.localization})
                .LeaveCabinView();
            view->SetCabinView(false);
        }
        return true;
    };
    input::DispatchEscape(handlers);
}

// 画面状態の写しから、ルート増加時の新規レイアウト・ViewMode・編集モード・敷設エディタの表示を反映する。
void ApplySnapshotToEditor(rmlui::RmlUiWorkspaceView* const view, const workspace::WorkspaceSnapshot& snapshot,
                           rs::editor::Editor& editor, const rs::editor::PlacePreview& lastArcPreview,
                           ViewMode& viewMode, const WorkspaceBridgeServices& services,
                           std::vector<std::string>& lastPluginRoots) {
    // ルートが増えたとき(追加の経路は問わない)、何も編集していない新規のレイアウトなら作り直して、
    // 既定プラグインと敷設プラグインを入れる。異常終了の復元を選ぶ前は何も開かないので触らない。
    const std::vector<std::string>& currentRoots = services.userSettings.pluginRoots;
    if (currentRoots.size() > lastPluginRoots.size() && !snapshot.Overlay(workspace::OverlayKind::Recovery).open) {
        services.layoutAction.NewLayoutIfPristine();
    }
    lastPluginRoots = currentRoots;

    const ViewMode previousViewMode = viewMode;
    viewMode = workspace::ToViewMode(snapshot);
    // モードを切り替えたら、情景の配置プレビュー(ブラウザで選んだ情景)を解除する。
    if (viewMode != previousViewMode) SceneryPlacementAction(editor).End();
    const bool sectionEditVisible = snapshot.LayingEditorPresent() &&
                                    snapshot.railTab == workspace::RailTab::Edit;
    editor.sectionEditMode = sectionEditVisible;
    if (!sectionEditVisible) {
        editor.sectionSplitMode = false;
        editor.CancelSectionBoundaryDrag();
    }
    if (snapshot.LayingEditorPresent()) {
        TrackLayingAction(editor, lastArcPreview).SelectTool(snapshot.railTab == workspace::RailTab::Lay);
        // 画面に出ているフレームだけ、敷設エディタの値を更新する(変わった変数だけ反映される)。
        view->LayingEditor().Refresh();
        view->LayingSet().Refresh();
        if (snapshot.railTab == workspace::RailTab::Edit) view->EdgeEdit().Refresh();
    } else {
        view->LayingEditor().ResetInputFocus();
    }
}

// 信号・編成・列車・ダイヤ・閉塞ラベル・ダイヤカードの表示値を更新し、編成画像の1フレームの囲みを閉じる。
void RefreshTrainSideViews(rmlui::RmlUiWorkspaceView* const view, rs::editor::Editor& editor, ViewMode viewMode,
                           const WorkspaceBridgeServices& services, plugin_browser::BrowserProfile profile,
                           bool browserVisible, Rml::ElementDocument* document, double deltaSeconds) {
    const bool trainProfile = profile == plugin_browser::BrowserProfile::Train;
    // 編成リストと編成情報カードは同じ画像を使うので、画像の1フレームの囲みは列車モードの間ここで1回だけ行う。
    rmlui::RmlUiFormationImages& formationImages = view->FormationImages();
    if (trainProfile) formationImages.BeginFrame(services.pluginBrowser);
    { SlowSectionLog slow("Bridge.FormationList"); view->FormationList().Refresh(browserVisible && trainProfile, trainProfile, formationImages); }
    { SlowSectionLog slow("Bridge.TrainTab"); view->TrainTab().Refresh(profile); }
    view->CabinHud().Refresh();
    { SlowSectionLog slow("Bridge.DiaPanel"); view->DiaPanel().Tick(); }
    { SlowSectionLog slow("Bridge.TrainInfoCard"); view->TrainInfoCard().Refresh(trainProfile, services.layoutSession.activeIndex, deltaSeconds, document,
                                  formationImages); }
    SceneSignalSidecarSource signalSidecar(services.sceneRenderer);
    SceneSignalAspectSource signalAspects(services.sceneRenderer);
    const SignalBlockViewModel signalPlacement = editor.speedSignalPending
        ? SignalBlockAction(editor, signalSidecar, signalAspects).ViewModel(services.localization) : SignalBlockViewModel{};
    { SlowSectionLog slow("Bridge.RailLabel"); view->RailLabel().Refresh(GetViewModeTraits(viewMode).signalBlock, editor.graph, signalPlacement,
                              editor.selectedBlock, services.layoutSession.activeIndex, deltaSeconds, document); }
    const bool diaMode = GetViewModeTraits(viewMode).stationDia;
    { SlowSectionLog slow("Bridge.DiaCard"); view->DiaCard().Refresh(diaMode, editor, document, deltaSeconds); }
    {
        SlowSectionLog slow("Bridge.formationImages.End");
        if (trainProfile) formationImages.EndFrame();
        else formationImages.ReleaseAll();
    }
}

} // namespace

void WorkspaceEditorBridge::Tick(rmlui::RmlUiIntegration& rmlUi, const rs::app::input::InputSource& input,
                                 rs::editor::Editor& editor, const rs::editor::PlacePreview& lastArcPreview,
                                 ViewMode& viewMode, const WorkspaceBridgeServices& services,
                                 PluginSettingsViewportLink& pluginSettingsLink, double deltaSeconds,
                                 float framesPerSecond) {
    editor.BindSceneRegistry(services.sceneRegistry);
    rmlui::RmlUiWorkspaceView* const view = rmlUi.WorkspaceView();
    if (view == nullptr) return;

    // UIテーマはユーザー設定の値に合わせる(変わっていなければ何もしない)。
    rmlUi.SetUiTheme(services.userSettings.uiTheme);

    // 敷設エディタの表示は、最初のTickでEditorと敷設プレビューを渡してから始める。
    if (!layingEditorAttached_) {
        AttachLayingEditorViews(view, editor, lastArcPreview, services);
        layingEditorAttached_ = true;
    }
    if (!pluginBrowserAttached_) {
        AttachPluginBrowserView(rmlUi, view, editor, lastArcPreview, services);
        pluginBrowserAttached_ = true;
    }
    if (!pluginRootsAttached_) {
        AttachPluginRootsViews(view, services);
        lastPluginRoots_ = services.userSettings.pluginRoots;
        pluginRootsAttached_ = true;
    }
    if (!loadProblemsAttached_) {
        AttachMissingPluginsView(view, editor, services);
        loadProblemsAttached_ = true;
    }
    if (!gameSettingsAttached_) {
        AttachGameSettingsViews(rmlUi, view, services);
        gameSettingsAttached_ = true;
    }
    if (!sceneryYawStepAttached_) {
        view->SceneryYawStep().Attach(services.sceneryYawStepDeg);
        sceneryYawStepAttached_ = true;
    }
    if (!formationListAttached_) {
        AttachFormationViews(view, services);
        formationListAttached_ = true;
    }
    if (!diaPanelAttached_) {
        view->DiaPanel().Attach(editor, services.layoutSession, services.pluginSelector, services.sceneRenderer,
                                services.camera,
                                [&layoutAction = services.layoutAction](int delta) { layoutAction.SwitchScene(delta); });
        diaPanelAttached_ = true;
    }
    if (!pluginSettingsAttached_) {
        view->PluginSettings().Attach(services.sceneRegistry, services.sceneRenderer, editor);
        pluginSettingsAttached_ = true;
    }

    UpdatePluginSettingsPanelOpen(view, services, pluginSettingsLink);

    // 運転台視点の間は固定UIを消す(Escの判定より前に知らせる)。
    view->SetCabinView(services.cabinCamera.active && !rs::world::GuidIsNil(services.cabinCamera.followedTrainId));
    view->SetSignalPlacing(editor.signalBlockArmedAction == rs::editor::SignalBlockArmedAction::PlaceSpeedSignal);

    if (input.Triggered(rs::app::input::InputAction::WorkspaceBack)) HandleWorkspaceBack(view, editor, viewMode, services);

    for (const workspace::WorkModeLayout& mode : workspace::kWorkModeCatalog) {
        if (mode.shortcutAction.has_value() && input.Triggered(*mode.shortcutAction)) {
            view->SelectMode(mode.mode);
            services.uiSound.Push(UiSound::Click);
        }
    }

    const workspace::WorkspaceSnapshot& snapshot = view->Snapshot();

    ApplySnapshotToEditor(view, snapshot, editor, lastArcPreview, viewMode, services, lastPluginRoots_);

    // プラグインブラウザ: 裏側(走査)は毎フレーム進め、画面の値は左タブがブラウザで開いているフレームだけ更新する。
    const workspace::EdgePanelSnapshot& leftTab = snapshot.Tab(workspace::NotchSide::Left);
    const bool browserVisible = leftTab.open && leftTab.content == workspace::TabContent::PluginBrowser;
    const plugin_browser::BrowserProfile profile =
        snapshot.InWorkMode() ? workspace::GetWorkModeLayout(snapshot.workMode).browserProfile
                              : plugin_browser::BrowserProfile::None;
    // 前のフレームの描画で測ったカード画像の作成時間を渡す(新しく見せる枚数を決めるため)。
    const RenderInterface_DX12::ResolvedTextureLoadStats loadStats = rmlUi.TakeResolvedTextureLoadStats();
    view->PluginBrowser().ObserveTextureLoads(loadStats.totalMs, loadStats.count);
    { SlowSectionLog slow("Bridge.pluginBrowser.Tick"); services.pluginBrowser.Tick(services.userSettings.pluginRoots, profile, browserVisible); }
    if (const std::optional<ErrorDetail> failure = services.pluginBrowser.TakeConfigFailure()) {
        ToastPostOptions options;
        options.key = "plugin_browser.config_failed";
        options.detail = FormatErrorDetail(*failure, services.localization);
        view->Toasts().UpsertKeyed(ToastSeverity::Warning, services.localization.Text("plugin_browser.config_failed"), std::move(options));
    }
    Rml::ElementDocument* const document = rmlUi.Document();
    if (browserVisible && document != nullptr) { SlowSectionLog slow("Bridge.PluginBrowser.Refresh"); view->PluginBrowser().Refresh(*document); }
    if (browserVisible) view->SceneryYawStep().Refresh();
    const bool signalMode = GetViewModeTraits(viewMode).signalBlock;
    std::optional<rs::app::rmlui::RmlUiSignalPanelView::BlockAnchor> blockAnchor;
    std::vector<workspace::SignalPanelSignal> signalCards;
    if (signalMode) {
        SceneSignalSidecarSource sidecar(services.sceneRenderer);
        SceneSignalAspectSource aspects(services.sceneRenderer);
        const SignalBlockAction signalAction(editor, sidecar, aspects);
        rs::app::rmlui::RmlUiSignalPanelView::BlockAnchor anchor;
        if (signalAction.BlockCreateAnchor(anchor.edge, anchor.s)) blockAnchor = anchor;
        signalCards = BuildSignalPanelSignals(editor.graph, signalAction, services.localization);
    }
    SlowSectionLog slowPanels("Bridge.panels");
    { SlowSectionLog slow("Bridge.SignalPanel"); view->SignalPanel().Refresh(signalMode, editor.graph, blockAnchor, document, std::move(signalCards)); }
    RefreshTrainSideViews(view, editor, viewMode, services, profile, browserVisible, document, deltaSeconds);

    // ルート管理ウィンドウ: 見えているフレームと、ダイアログが開いているフレーム(ウィンドウを閉じたあとも
    // 結果を受け取る)だけ更新する。
    if (snapshot.Overlay(workspace::OverlayKind::PluginRoots).visible || view->PluginRoots().DialogOpen()) {
        SlowSectionLog slow("Bridge.PluginRoots");
        view->PluginRoots().Refresh();
    }

    // 見つからないプラグイン: 警告バッジはウィンドウの開閉に関係なく出すので、毎フレーム呼ぶ。一覧を作り直すのは
    // 状態の写しが変わったときだけ(MissingPluginRefreshGate)。差し替えのダイアログが開いているフレームも呼ぶ。
    const bool missingWindowVisible = snapshot.Overlay(workspace::OverlayKind::LoadProblems).visible;
    SlowSectionLog slowView("Bridge.viewTick+missing");
    { SlowSectionLog slow("Bridge.view.Tick"); view->Tick(deltaSeconds); }
    { SlowSectionLog slow("Bridge.MissingPlugins"); view->LoadProblems().Tick(
        MakeMissingPluginSignature(editor, services.sceneRegistry, services.layoutSession, services.pluginSelector,
                                   services.userSettings.pluginRoots),
        deltaSeconds, missingWindowVisible); }
    // 不足プラグインも警告も無くなったら閉じる。
    if (missingWindowVisible && view->LoadProblems().NothingToShow()) {
        SlowSectionLog slow("Bridge.CloseMissing");
        view->CloseOverlay(workspace::OverlayKind::LoadProblems);
    }

    // ダイアログの結果と保存先の行は毎フレーム同期する。ほかのゲーム設定の値は窓が見えている間だけ更新する。
    const bool gameSettingsVisible = snapshot.Overlay(workspace::OverlayKind::GameSettings).visible;
    { SlowSectionLog slow("Bridge.GameSettings"); view->GameSettings().Tick(gameSettingsVisible, framesPerSecond); }
    { SlowSectionLog slow("Bridge.RenderSettings"); view->RenderSettings().Tick(); } // 言語の切り替えは、窓が閉じていても文言へ反映する

    // プラグイン設定パネル: 見えているフレームだけスイッチ一覧を更新する(対象が消えて閉じた場合は見えない)。
    if (snapshot.Overlay(workspace::OverlayKind::PluginSettingsPanel).visible) {
        SlowSectionLog slow("Bridge.PluginSettings");
        view->PluginSettings().Refresh(view->PluginSettingsTarget());
    }

    // ビューポートへ渡す値。状態を変える処理(Escなど)のあとで入れる。
    pluginSettingsLink.clickEnabled = workspace::ClickOpensPluginSettings(snapshot);
    pluginSettingsLink.targetEntityId = view->PluginSettingsTarget();
}

void WorkspaceEditorBridge::UpdateTrainInfoCards(rmlui::RmlUiIntegration& rmlUi, const rs::core::Mat4& viewProj,
                                                 const rs::core::Vec3& eye, float screenWidth, float screenHeight) {
    rmlui::RmlUiWorkspaceView* const view = rmlUi.WorkspaceView();
    if (view == nullptr) return;
    view->TrainInfoCard().UpdatePositions(viewProj, eye, screenWidth, screenHeight);
    view->RailLabel().UpdatePositions(viewProj, screenWidth, screenHeight);
    view->DiaCard().UpdatePositions(viewProj, screenWidth, screenHeight);
    view->SignalPanel().UpdatePositions(viewProj, screenWidth, screenHeight);
}

} // namespace rs::app
