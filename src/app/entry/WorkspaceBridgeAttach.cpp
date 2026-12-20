//
// WorkspaceBridgeAttach.cpp
//
#include "WorkspaceBridgeAttach.h"

#include <string>
#include <array>
#include <functional>
#include <unordered_set>

#include "WorkspaceEditorBridge.h"
#include "../action/FormationAction.h"
#include "../action/MissingPluginRefreshGate.h"
#include "../action/PluginRootAction.h"
#include "../action/PointRoutineAction.h"
#include "../action/SceneSignalAspectSource.h"
#include "../action/SceneSignalSidecarSource.h"
#include "../action/SignalBlockAction.h"
#include "../action/StationDiaAction.h"
#include "../plugin_browser/PluginBrowserService.h"
#include "../plugin_session/LayoutSession.h"
#include "../plugin_session/MissingPluginCatalog.h"
#include "../rmlui/RmlUiIntegration.h"
#include "../settings/UserSettings.h"
#include "../../editor/tool/Editor.h"
#include "../../world/scene/SceneRegistry.h"

namespace rs::app {

// 敷設エディタ・線路編集・テンプレート保存・各カード・信号パネルへ、操作の対象を渡す。
void AttachLayingEditorViews(rmlui::RmlUiWorkspaceView* const view, rs::editor::Editor& editor,
                             const rs::editor::PlacePreview& lastArcPreview,
                             const WorkspaceBridgeServices& services) {
    view->LayingEditor().Attach(editor, lastArcPreview);
    view->EdgeEdit().Attach(editor, services.layoutSession, services.pluginSelector,
                            services.warpAuthoring);
    view->LayingSet().Attach(editor, services.pluginSelector, services.pluginBrowser);
    view->TemplateSave().Attach(editor, services.pluginSelector, PluginRootAction(services.userSettings).Roots(),
                                services.sceneRegistry);
    view->TemplateSave().AttachBrowser(services.pluginBrowser, view->PluginBrowser(), view->TrainTab());
    SceneRenderer& renderer = services.sceneRenderer;
    view->DiaCard().Attach(
        [view](workspace::DiaCardKind kind, rs::world::Guid id) {
            const std::array<std::function<void(rs::world::Guid)>, 3> open = {
                [view](rs::world::Guid target) { view->DiaPanel().OpenPlatform(target); },
                [view](rs::world::Guid target) { view->DiaPanel().OpenPoint(target); },
                // 駅だけの画面は無いので、駅のカードでは番線を広げるだけにする。
                [](rs::world::Guid) {}};
            open[workspace::EnumIndex(kind)](id);
        },
        [&editor](workspace::DiaCardKind kind, rs::world::Guid id, const std::string& name) {
            const std::array<std::function<void()>, 3> rename = {
                [&] { StationDiaAction(editor).RenamePlatform(id, name); },
                [&] { PointRoutineAction(editor, id).SetName(name); },
                [] {}};
            rename[workspace::EnumIndex(kind)]();
        },
        [&editor, &localization = services.localization](std::vector<rs::world::Guid>& platforms) {
            StationDiaAction(editor).GroupPlatformsIntoStation(platforms, localization);
        });
    view->RailLabel().Attach(
        [&editor, &renderer](rs::world::Guid guid, bool ensureSelected) {
            if (ensureSelected && editor.selectedBlock == guid) return;
            SceneSignalSidecarSource sidecar(renderer);
            SceneSignalAspectSource aspects(renderer);
            SignalBlockAction(editor, sidecar, aspects).SelectBlock(guid);
        },
        [&editor, &renderer](rs::world::Guid guid, const std::string& name) {
            SceneSignalSidecarSource sidecar(renderer);
            SceneSignalAspectSource aspects(renderer);
            SignalBlockAction(editor, sidecar, aspects).RenameBlock(guid, name);
        },
        [&editor, &renderer, &session = services.layoutSession](rs::world::Guid guid) {
            SceneSignalSidecarSource sidecar(renderer);
            SceneSignalAspectSource aspects(renderer);
            SignalBlockAction(editor, sidecar, aspects).ChooseSpeedSignalOwner(
                guid, &session.warpLinks, session.activeIndex);
        },
        [&editor] { return editor.CancelSpeedSignalPending(); });
    view->SignalPanel().Attach(
        [&editor, &renderer, &localization = services.localization]() {
            SceneSignalSidecarSource sidecar(renderer);
            SceneSignalAspectSource aspects(renderer);
            SignalBlockAction(editor, sidecar, aspects).CreateBlockFromSelection(localization);
        },
        [&editor, &renderer, &session = services.layoutSession](
            const rmlui::RmlUiSignalPanelView::SignalActionFn& run) {
            SceneSignalSidecarSource sidecar(renderer);
            SceneSignalAspectSource aspects(renderer);
            SignalBlockAction action(editor, sidecar, aspects);
            run(action, &session.warpLinks, session.activeIndex);
        });
}

// プラグインブラウザへ操作の対象を渡し、カード画像の引き先を登録する。
void AttachPluginBrowserView(rmlui::RmlUiIntegration& rmlUi, rmlui::RmlUiWorkspaceView* const view,
                             rs::editor::Editor& editor, const rs::editor::PlacePreview& lastArcPreview,
                             const WorkspaceBridgeServices& services) {
    view->PluginBrowser().Attach(services.pluginBrowser, editor, services.pluginSelector, services.userSettings,
                               services.sceneRenderer, services.sceneRegistry, services.sceneryContinuous,
                               services.scenerySnapToRail, lastArcPreview, view->Toasts(), services.localization);
    view->PluginBrowser().SetUsageSource(
        [&editor, &registry = services.sceneRegistry, &session = services.layoutSession,
         &selector = services.pluginSelector, &wires = services.importedWireSpans,
         signature = std::optional<MissingPluginSignature>(), folders = std::unordered_set<std::string>(),
         revision = std::uint64_t{0}]() mutable {
            const MissingPluginSignature current = MakeMissingPluginSignature(editor, registry, session, selector, {});
            if (!signature.has_value() || *signature != current) {
                signature = current;
                folders.clear();
                for (const PluginReference& reference : CollectPluginReferences(editor, registry, session, selector, &wires))
                    folders.insert(PluginFolderKey(reference.folderUtf8));
                ++revision;
            }
            plugin_browser::BrowserFilterContext context;
            context.usageRevision = revision;
            context.inUse = [&folders](const plugin_browser::PluginCatalogEntry& entry) {
                return folders.contains(PluginFolderKey(entry.folderUtf8));
            };
            return context;
        });
    // カードの画像(pbimg:...)は、ブラウザの画像の置き場から直接レンダラへ渡す。
    plugin_browser::PluginBrowserService& browser = services.pluginBrowser;
    // レンダラの引き先は1つなので、レイアウトの一覧のサムネイル(ltimg:...)もここで引く。
    rmlUi.SetTextureSourceResolver([&browser, view](const Rml::String& source, rs::render::ImageData& out) {
        return view->LayoutFiles().ResolveImageSource(source, out) || browser.ResolveImageSource(source, out);
    });
}

// ルート管理ウィンドウとカメラ画面へ操作の対象を渡す。
void AttachPluginRootsViews(rmlui::RmlUiWorkspaceView* const view, const WorkspaceBridgeServices& services) {
    view->PluginRoots().Attach(services.pluginBrowser, services.userSettings, services.windowHandle);
    view->CameraScreen().AttachSettings(services.userSettings);
    view->CameraScreen().AttachCamera(services.gameSettings.camera);
    // ルートが空のまま起動したら、登録を促すためにルート管理ウィンドウを開く(起動ごとに1回)。
    if (services.userSettings.pluginRoots.empty()) {
        view->PluginRoots().SetFirstRun();
        view->OpenOverlay(workspace::OverlayKind::PluginRoots);
    }
}

// 見つからないプラグインの画面へ操作の対象を渡す。
void AttachMissingPluginsView(rmlui::RmlUiWorkspaceView* const view, rs::editor::Editor& editor,
                              const WorkspaceBridgeServices& services) {
    UserSettingsData& userSettings = services.userSettings;
    const MissingPluginRefs refs{editor,
                                 services.sceneRegistry,
                                 services.pluginSelector,
                                 services.layoutSession,
                                 services.importedWireSpans,
                                 [&userSettings]() { return userSettings.pluginRoots; },
                                 {},
                                 {}};
    view->LoadProblems().Attach(refs, userSettings, view->Toasts(), services.pluginBrowser, services.localization,
                                  services.windowHandle);
}

// ゲーム設定・描画設定・時間操作・シーン画面へ操作の対象を渡す。
void AttachGameSettingsViews(rmlui::RmlUiIntegration& rmlUi, rmlui::RmlUiWorkspaceView* const view,
                             const WorkspaceBridgeServices& services) {
    view->GameSettings().Attach(services.gameSettings, services.windowHandle, rmlUi.ThemeSet());
    view->AttachInput(services.gameSettings.inputSource);
    view->RenderSettings().Attach(services.renderSettings, services.localization);
    view->TimeControl().Attach(services.gameSettings);
    view->ScenePanel().Attach(services.layoutAction, services.localization);
    view->ScenePanel().SetOpenSurfaceSettings(
        [view](const rs::world::Guid& surface) { view->OpenPluginSettings(surface); });
}

// 編成一覧・列車タブ・編成情報カード・運転台HUDへ操作の対象を渡す。
void AttachFormationViews(rmlui::RmlUiWorkspaceView* const view,
                          const WorkspaceBridgeServices& services) {
    view->FormationList().Attach({services.pluginSelector, services.sceneRegistry, services.sceneRenderer,
                                  services.trainPlacementUi, services.layoutDocument, services.cabinCamera, services.camera, services.localization},
                                 services.pluginBrowser, view->Toasts());
    view->TrainTab().Attach({services.pluginSelector, services.sceneRegistry, services.sceneRenderer,
                             services.trainPlacementUi, services.layoutDocument, services.cabinCamera, services.camera, services.localization});
    view->TrainTab().AttachBrowser(services.pluginBrowser);
    view->TrainInfoCard().Attach({services.pluginSelector, services.sceneRegistry, services.sceneRenderer,
                                  services.trainPlacementUi, services.layoutDocument, services.cabinCamera, services.camera, services.localization}, view->Toasts());
    view->CabinHud().Attach({services.pluginSelector, services.sceneRegistry, services.sceneRenderer,
                             services.trainPlacementUi, services.layoutDocument, services.cabinCamera, services.camera, services.localization});
}

} // namespace rs::app
